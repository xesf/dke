/*
 * combat_damage.c -- combat resolution shared by the player and the AI:
 * damage (calculate_entity_damage), weapon clashes (process_combat_block),
 * blade wear, ranged shots and projectiles, the enemy energy bars and the
 * corruption meter (update_game_progression). The player's controller is
 * combat_player.c, the enemies' brain combat_ai.c; they reach the helpers
 * here through the combat_hook_* functions. Every function cites its
 * dkev.exe original.
 */

#include <math.h>
#include <string.h>
#include "entity.h"
#include "view.h"
#include "actor.h"
#include "obc.h"
#include "can.h"
#include "world.h"
#include "game_init.h"
#include "state.h"
#include "scene.h"
#include "libsys/graphics/graphic.h"
#include "libsys/graphics/shading.h"   /* cosine_table */
#include "object.h"
#include "effect.h"
#include "fx.h"
#include "combat.h"
#include "lieu_cb.h"
#include "inventory.h"

void combat_enemy_bar(entity_t *e);

extern void sfx_entity_named(const entity_t *e, const c8 *name);
extern void lieu_set_death_state(i32 v);
extern void lieu_set_persona_vie(i32 id, i32 vie);   /* exists (lieu_cb.c) */

static i32 now_ms(void) { return state ? (i32)state->current_game_time : 0; }

/* debug_flags (the COMBAT script mode, lieu_cb.c): bit 2 = no damage.
 * game_state (dword_4ED9B0) is the hero persona being played (sub_46493B,
 * sub_465278); weapons wear only from persona 2 on. */
#define g_debug_flags g_combat_flags
#define g_game_state  actor_hero_id()

/* ---- anim record fields used by combat (CAN header, flag 0x40 clips) ----
 * +0xFA flags: 0x40 = strike clip (has a striker bone and an active window),
 *              0x80 = clip may not be interrupted (end_entity_invulnerability),
 *              0x200 = hold last frame.
 * +0xFC = striker bone slot when flags & 0x40 ("Frappeur", sub_429695 @ 0x42970B).
 *         The same dword is the root yaw for flag-1 clips (CAN_ROOT_YAW).
 * +0x100 = active window: lo16 first tick, hi16 last tick (sub_4295E0 @ 0x429613).
 * +0x104 = strike power byte (calculate_entity_damage @ 0x4010F5). */
#define CAN_STRIKER(r)   (*(const i32 *)&(r)->hdr[0xFC])
#define CAN_WINDOW(r)    (*(const i32 *)&(r)->hdr[0x100])
#define CAN_POWER(r)     ((r)->hdr[0x104])
#define ANIM(e)          ((can_rec_t *)EPTR(e, 0xD50))
#define HP(e)            (*(i32 *)(EDESC(e) + 0x84))
#define PERSONA(e)       E32(e, 0xB0)

/* =========================================================================
 * State classes (animation state = entity+0xD04)
 *   1..6 locomotion, 7..12 melee attacks (7/10 = A, 8/11 = B, 9/12 = C),
 *   14 shooting, 15 victory/taunt, 0x10..0x15 + 0x1E..0x35 guard/parry,
 *   0x16 light hit, 0x18 knock-down, 0x1A death, 0x1B/0x1C heavy hits,
 *   0x1D special charge -> 0x3C special strike, 6 = get up.
 * ========================================================================= */
static i32 st_attacking(const entity_t *e) {          /* is_creature_special_level_type @ 0x4011FB */
    if (!e) return 0;
    i32 s = E32(e, 0xD04);
    return (s >= 7 && s <= 12) || s == 0x1D || s == 0x3C || s == 0x0E;
}
static i32 st_guarding(const entity_t *e) {           /* is_creature_in_special_level_range @ 0x401194 */
    if (!e) return 0;
    i32 s = E32(e, 0xD04);
    return (s >= 0x10 && s <= 0x15) || (s >= 0x1E && s <= 0x35);
}
/* combat_ability_table (OBJETS.TXT, creature_entry_t.flags) by desc+0x97
 * (held weapon class): 4 sabre, 8 hache, 0x10 foudre, 0x20 lance-feu,
 * 0x40 cracker, 0x80 pistolet. */
static u8 weapon_flags(const entity_t *e) {
    const creature_entry_t *c = e && EDESC(e) ? game_init_get_creature(EDESC(e)[0x97]) : NULL;
    return c ? c->flags : 0;
}
/* combat_ability_table[id*20] (0x4DB860) = the OBJETS.CTX record flags. */
static u8 class_flags(i32 cls) { return (cls > 0 && cls < 100) ? objets_flags(cls) : 0; }
static i32 has_ranged_weapon(const entity_t *e) {     /* check_entity_special_abilities @ 0x401129 */
    return e && (weapon_flags(e) & 0xF0) != 0;
}

/* =========================================================================
 * Blood burst / impact position. The original keeps it in four globals
 * misnamed sound_enabled / sound_param1..3: the hit test writes the victim
 * bone (or 9 for a bullet) and the contact midpoint, the damage routine
 * then calls play_sound_at_position @ 0x42CDA6 (really a 32-particle blood
 * spray, not a sound) at that point, heading = victim yaw + 0x4000.
 * ========================================================================= */
static i32 g_blood = 0;            /* sound_enabled  */
static i32 g_blood_pos[3];         /* sound_param1 (x), sound_param3 (y), sound_param2 (z) */
static i32 g_spark_pos[3];         /* effect_position_reference (parry spark)            */
static i32 g_last_block_time = 0;  /* last_block_time */

static void blood_burst(const entity_t *victim) {
    /* process_entity_damage @ 0x401590 / sub_470507 @ 0x470564: x = param1,
     * y = param3, z = param2, heading = victim root rot[2] + 0x4000. */
    const obc_node_t *r = EROOT(victim);
    fx_blood_start(g_blood_pos[0], g_blood_pos[1], g_blood_pos[2], (r ? r->rot[2] : 0) + 0x4000);
}

/* =========================================================================
 * Collision spheres ("Clefs"). obc_build_control_points gives limb nodes
 * 1..4 spheres (obc_clefs_t: radius, centre = node-local). The original
 * refreshes the world centre (+0x10..+0x18, obc_clefs_t.reserved[]) once per
 * frame in the actor renderer: sub_420D80 @ 0x4211F8 -> sub_493850 @ 0x493850
 * = transform_vector(node world matrix, centre). Here we compute it on demand
 * with the same matrix chain as node_world (actor_move.c sub_41FDC2).
 * ========================================================================= */
static void node_matrix(obc_node_t *root, obc_node_t *n, fmat_t *acc) {
    obc_node_t *chain[64];
    i32 i = 0;
    chain[0] = n;
    while (chain[i] != root && chain[i]->parent && i < 63) { chain[i + 1] = chain[i]->parent; i++; }
    memset(acc, 0, sizeof(*acc));
    acc->m[0] = acc->m[4] = acc->m[8] = 0x4000;
    for (; i >= 0; i--) {
        obc_node_t *k = chain[i];
        fmat_t r, p;
        fmat_rotation(&r, k->rot[0], k->rot[1], k->rot[2]);
        fmat_position(&p, k->pos[0], k->pos[1], k->pos[2]);
        fmat_rotate_translation(acc, &p);
        fmat_premul_rotation(&r, acc);
        acc->t[0] += p.t[0]; acc->t[1] += p.t[1]; acc->t[2] += p.t[2];
    }
}
/* Refresh every clef world centre of `n` (sub_493850). Also used by the
 * player's strike test in combat_ai.c (combat_clefs_world). */
void combat_clefs_world(entity_t *e, obc_node_t *n);
static void clefs_world(entity_t *e, obc_node_t *n) { combat_clefs_world(e, n); }
void combat_clefs_world(entity_t *e, obc_node_t *n) {
    if (!n || n->has_clefs <= 0 || !n->clefs) return;
    fmat_t m;
    node_matrix(EROOT(e), n, &m);
    for (i32 i = 0; i < n->has_clefs; i++) {
        i32 v[3] = { n->clefs[i].centre[0], n->clefs[i].centre[1], n->clefs[i].centre[2] };
        fmat_transform_point(&m, v);
        n->clefs[i].reserved[0] = v[0];
        n->clefs[i].reserved[1] = v[1];
        n->clefs[i].reserved[2] = v[2];
    }
}

/* AABB pre-test then (r1+r2)^2 > d^2, exactly as sub_429695 @ 0x429A79..0x429CE0.
 * On contact writes the midpoint to *mid (when non-NULL). */
static i32 spheres_touch(const obc_clefs_t *a, const obc_clefs_t *b, i32 *mid) {
    f64 ra = (f64)(u32)a->radius, rb = (f64)(u32)b->radius;   /* fild of a zero-extended qword */
    const i32 *pa = a->reserved, *pb = b->reserved;
    for (i32 k = 0; k < 3; k++) {
        if (!((f64)pb[k] - rb <= (f64)pa[k] + ra)) return 0;
        if (!((f64)pb[k] + rb >= (f64)pa[k] - ra)) return 0;
    }
    f64 dx = pa[0] - pb[0], dy = pa[1] - pb[1], dz = pa[2] - pb[2];
    f64 rr = (ra + rb) * (ra + rb);
    if (!(dz * dz + dx * dx + dy * dy < rr)) return 0;
    if (mid) {
        mid[0] = (pa[0] + pb[0]) / 2;
        mid[1] = (pa[1] + pb[1]) / 2;
        mid[2] = (pa[2] + pb[2]) / 2;
    }
    return 1;
}

/* dword_4B44B0: the 15 victim bone slots that can be hit, in test order. */
static const i32 k_body[15] = { 0x0E, 0x10, 0x0D, 0x0F, 0x09, 0x01, 0x03, 0x02,
                                0x04, 0x06, 0x05, 0x07, 0x11, 0x0B, 0x0C };

/* sub_429695 @ 0x429695 — striker bone(s) of `a` against the body of `v`.
 * Striker list: bone[anim+0xFC]; +its first child when it is "arme" (0x1F),
 * +its parent when it is "armeb" (0x22); for arme/poidro/poigau/piegau/piedro
 * (0x1F, 0x0E, 0x10, 0x07, 0x05) also walk up the parents while the list has
 * < 4 entries, keeping ancestors that are one of the 15 body slots. */
static i32 strike_hits(entity_t *a, entity_t *v) {
    if (!a || !v || !ANIM(a) || !(CAN_FLAGS(ANIM(a)) & 0x40)) return 0;
    i32 sb = CAN_STRIKER(ANIM(a));
    if (sb < 0 || sb >= ENTITY_BONE_SLOTS) return 0;
    obc_node_t *list[4]; u32 n = 0;
    obc_node_t *s = EBONE(a, sb);
    if (!s) return 0;                              /* log "Frappeur message in %s %d" */
    list[n++] = s;
    if (sb == 0x1F)      list[n++] = s->child;     /* node+0x7C */
    else if (sb == 0x22) list[n++] = s->parent;    /* node+0x78 */
    if (sb == 0x1F || sb == 0x0E || sb == 0x10 || sb == 7 || sb == 5) {
        obc_node_t *p = s;
        while (n < 4 && p->parent) {
            p = p->parent;
            for (i32 k = 0; k < 15; k++)
                if (EBONE(a, k_body[k]) == p) { list[n++] = p; break; }
        }
    }
    for (u32 i = 0; i < n; i++) {
        obc_node_t *an = list[i];
        if (!an) return 0;                         /* original stops at the first NULL */
        clefs_world(a, an);
        for (i32 k = 0; k < 15; k++) {
            obc_node_t *vn = EBONE(v, k_body[k]);
            if (!vn) continue;
            clefs_world(v, vn);
            for (i32 x = 0; x < an->has_clefs; x++)
                for (i32 y = 0; y < vn->has_clefs; y++)
                    if (spheres_touch(&an->clefs[x], &vn->clefs[y], g_blood_pos)) {
                        g_blood = k_body[k];       /* sound_enabled = hit bone */
                        return 1;
                    }
        }
    }
    return 0;
}

/* check_entities_collision @ 0x429D4E — weapon vs weapon. Both clips must be
 * strike clips (flag 0x40). Each side tests two nodes: its striker bone when
 * attacking, else the weapon bone 0x1F; then that node's child (0x1F) or
 * parent (0x22). Contact point (attacker-side sphere) -> g_spark_pos. */
static obc_node_t *clash_node(entity_t *e, i32 pass) {
    i32 b = st_attacking(e) ? CAN_STRIKER(ANIM(e)) : 0x1F;
    if (b < 0 || b >= ENTITY_BONE_SLOTS) return NULL;
    obc_node_t *n = EBONE(e, b);
    if (!n || pass == 0) return n;
    if (b == 0x1F) return n->child;
    if (b == 0x22) return n->parent;
    return NULL;
}
static i32 weapons_clash(entity_t *a, entity_t *b) {
    if (!a || !b || !ANIM(a) || !ANIM(b)) return 0;
    if (!(CAN_FLAGS(ANIM(a)) & 0x40) || !(CAN_FLAGS(ANIM(b)) & 0x40)) return 0;
    for (i32 i = 0; i < 2; i++) {
        obc_node_t *na = clash_node(a, i);
        if (!na) return 0;
        for (i32 j = 0; j < 2; j++) {
            obc_node_t *nb = clash_node(b, j);
            if (!nb) break;
            clefs_world(a, na); clefs_world(b, nb);
            for (i32 x = 0; x < na->has_clefs; x++)
                for (i32 y = 0; y < nb->has_clefs; y++)
                    if (spheres_touch(&na->clefs[x], &nb->clefs[y], NULL)) {
                        memcpy(g_spark_pos, na->clefs[x].reserved, sizeof(g_spark_pos));
                        return 1;
                    }
        }
    }
    return 0;
}

/* Parry sparks at g_spark_pos — process_parry_effects @ 0x402EFC (fx.c). */
static void parry_sparks(void) { fx_parry_spark(g_spark_pos); }

/* =========================================================================
 * Weapon wear — consume_action_resource @ 0x4012D6 + execute_counter_attack
 * @ 0x411A00 (misnamed: it is "weapon breaks"). Only weapons whose name
 * starts with 'O' wear. resource_table[action_index*10 + (obj[0xAC]-'A')]
 * -= cost; at <= 0 the object is renamed 'Q...' (broken), player+0xD2[0] =
 * 'Q', the "break" sample plays and a shard is thrown (process_counter_attack).
 * Callers: cost 1 per landed player hit (calculate_entity_damage, needs the
 * striker bone >= 0x1F = weapon) and per anim message 0x24; cost 2 per clash.
 * ========================================================================= */
static void blade_launch(entity_t *p, obc_node_t *blade, const ome_matr_t *matr);

static void weapon_wear(i32 cost) {
    entity_t *p = g_player_entity;
    if (!p || ESTR(p, 0xD2)[0] != 'O' || (g_debug_flags & 2) || g_cinematic_mode || g_game_state < 2)
        return;
    game_object_t *o = (game_object_t *)EPTR(p, 0xD64);    /* get_entity_character(p+0xD2) */
    if (!o || !inv_wear(o->name, cost)) return;
    /* execute_counter_attack @ 0x411A00: sabres and axes break, except 5, 61, 62. */
    i32 id = 0;
    if (sscanf(o->name + 2, "%2d", &id) != 1 || id == 5 || id == 61 || id == 62) return;
    if (!(class_flags(id) & 0x0C)) return;
    /* process_counter_attack(.., 0) @ 0x410F76: the blade ("armeb", the
     * last node of the weapon chain) comes off and flies as the projectile. */
    obc_node_t *n = o->root;
    while (n && n->child) n = n->child;
    if (n && n->parent && strcmp(n->name, "armeb") == 0) {
        blade_launch(p, n, &o->matr);
        n->parent->child = NULL;
        n->parent = NULL;
    }
    c8 old[8];
    memcpy(old, o->name, sizeof(old));
    inv_weapon_break(o->name);                             /* also renames o->name to 'Q' */
    for (i32 i = 0; i < OBJ_SLOTS; i++) {                  /* other slots with this item */
        game_object_t *s2 = object_slot(i);
        if (s2 && s2 != o && s2->used && strncmp(s2->name, old, 4) == 0) s2->name[0] = 'Q';
    }
    ESTR(p, 0xD2)[0] = 'Q';
    sfx_entity_named(p, "break");
}

/* Headless test hook (DKE_WEARTEST). */
void combat_debug_wear(i32 cost);
void combat_debug_wear(i32 cost) { weapon_wear(cost); }

/* =========================================================================
 * Damage — calculate_entity_damage @ 0x401000.
 * dmg = anim[0x104] * base * 8 / 100, base 100. With a broken weapon
 * (player+0xD2 == 'Q') the player's base drops to 89 (sabre) or 64 (axe,
 * wins if both). No randomness, no armour: the victim never enters it.
 * ========================================================================= */
static i32 calc_damage(entity_t *a) {
    i32 base = 100;
    entity_t *p = g_player_entity;
    if (a == p && !g_cinematic_mode) {
        if (ESTR(p, 0xD2)[0] == 'O' && ANIM(a) && CAN_STRIKER(ANIM(a)) >= 0x1F)
            weapon_wear(1);
        if (ESTR(p, 0xD2)[0] == 'Q') {
            if (class_flags(EDESC(p)[0x97]) & 0x04) base = 0x59;
            if (class_flags(EDESC(p)[0x97]) & 0x08) base = 0x40;
        }
    }
    i32 power = ANIM(a) ? CAN_POWER(ANIM(a)) : 0;
    return (power * base * 8) / 100;
}

/* check_entity_revival @ 0x402414 — the floor zone the actor stands in is
 * small (area <= 3.6e9): no room to fall, so no knock-down. */
static i32 cramped(const entity_t *e) {
    const u8 *z = (const u8 *)EPTR(e, 0xA8);
    if (!z) return 0;
    f64 w = (f64)(*(const i32 *)(z + 0x1E8) - *(const i32 *)(z + 0x1DC));
    f64 h = (f64)(*(const i32 *)(z + 0x1F0) - *(const i32 *)(z + 0x1E4));
    return h * w <= 3.6e9;
}

/* Death clip, played at once: D04 = D08 = 0x1A. */
static void play_death(entity_t *v) {
    c8 clip[16] = {0};
    E32(v, 0xD04) = 0x1A;
    E32(v, 0xD08) = 0x1A;
    actor_bake_root_yaw(v);                        /* process_entity_state_change */
    if (actor_prepare_anim(v, 0x1A, clip))         /* desc+0x117+0x1A*8 = desc+0x1E7 */
        actor_play_anim(v, can_get_anim(clip), 0);
}

/* process_combat_block @ 0x40199A — player `d` vs enemy `a` weapons meet. */
static void combat_block(entity_t *d, entity_t *a) {
    if (!d || !a || E32(d, 0xD18) || E32(a, 0xD18)) return;
    if (has_ranged_weapon(d) || has_ranged_weapon(a)) return;
    if (now_ms() - g_last_block_time <= 2000) return;
    if (!weapons_clash(d, a)) return;
    g_last_block_time = now_ms();                  /* armed even when no case below matches */
    i32 db = CAN_STRIKER(ANIM(d)), ab = CAN_STRIKER(ANIM(a));
    i32 clash = (db >= 0x1F && ab >= 0x1F && st_attacking(d) && st_attacking(a)) ||
                (ab >= 0x1F && st_guarding(d) && st_attacking(a)) ||
                (db >= 0x1F && st_guarding(a) && st_attacking(d));
    if (!clash) return;
    sfx_entity_named(d, "block1");
    parry_sparks();
    weapon_wear(2);
}

static i32 dist_xz(entity_t *a, entity_t *b) {     /* get_entity_distance @ 0x450D4A */
    if (!a || !b) return -1;
    f64 dx = EROOT(a)->pos[0] - EROOT(b)->pos[0], dz = EROOT(a)->pos[2] - EROOT(b)->pos[2];
    return (i32)sqrt(dz * dz + dx * dx);
}

/* =========================================================================
 * Shots — calculate_attack_trajectory @ 0x4020ED + is_point_in_view_cone
 * @ 0x401F75. Called from message 0x11 (enemy fires at the player) and 0x15
 * (player fires at the two enemy slots).
 * ========================================================================= */
static i32 in_cone(const i32 *from, const i32 *to, const i32 *dir, f64 range) {
    f64 dx = to[0] - from[0], dz = to[2] - from[2];
    f64 dot = ((f64)dir[2] * dz + (f64)dir[0] * dx) / 268435456.0;
    f64 off = (state && state->current_level_id == 0x18) ? 6.0 : 15.0;   /* world_state == 0x18 */
    if (dot <= 0.0) return 0;
    if (range + off < dot * 1.706666666666667) return 0;
    f64 nd = sqrt(dz * dz + dx * dx) / 600.0;
    f64 ratio = 37.8 / nd + 0.3;
    f64 cross = fabs((f64)dir[2] * dx - (f64)dir[0] * dz) / 268435456.0;
    return cross / dot < ratio;
}
/* get_distance_between_points @ 0x410490: length of the shot ray from the
 * gravit along the body heading until the first wall: an edge of the
 * walkable boundary (world_controller) or of a solid "col" obstacle
 * (dword_4F5FB0, flag 1 set and 2 clear). 0 when no wall is ahead. */
static void ray_poly(const sol_limit_t *s, const i32 *o, f64 sv, f64 cv, f64 *best, i32 *found) {
    const u8 *b = (const u8 *)s;
    i32 n = *(const i32 *)(b + 0x1D8);
    for (i32 i = 0; i < n; i++) {
        const i32 *p = (const i32 *)(b + 0x14 + i * 12);
        const i32 *q = (const i32 *)(b + 0x14 + (i == n - 1 ? 0 : i + 1) * 12);
        f64 c1 = cv * (f64)(p[0] - o[0]) - sv * (f64)(p[2] - o[2]);
        f64 c2 = cv * (f64)(q[0] - o[0]) - sv * (f64)(q[2] - o[2]);
        if (!((c1 <= 0.0 && c2 >= 0.0) || (c1 >= 0.0 && c2 <= 0.0))) continue;
        f64 ex = (f64)(q[0] - p[0]), ez = (f64)(p[2] - q[2]);
        f64 t = ((f64)(p[2] - o[2]) * ex + (f64)(p[0] - o[0]) * ez) / (cv * ex + sv * ez);
        if (!(t > 0.0)) continue;                      /* 0x410707 */
        if (!*found || t < *best) { *best = t; *found = 1; }
    }
}
static i32 shot_ray(entity_t *a, const i32 *dir, f64 *len) {
    (void)dir;
    obc_node_t *g = EROOT(a);
    if (!g) return 0;
    i32 ang;
    if (ANIM(a) && (CAN_FLAGS(ANIM(a)) & 1) && g->child)
        ang = (g->rot[2] - (g->child->rot[0] - CAN_ROOT_YAW(ANIM(a)))) & 0xFFFF;
    else
        ang = g->rot[2] & 0xFFFF;
    ang += 0x4000;
    f64 sv = cosine_table[(((u32)ang + 8u) >> 4) & 0xFFF];
    f64 cv = cosine_table[(((u32)ang - 0x3FF8u) >> 4) & 0xFFF];
    f64 best = 0.0;
    i32 found = 0;
    if (g_world.world_controller) ray_poly(g_world.world_controller, g->pos, sv, cv, &best, &found);
    for (i32 i = 0; i < g_world.num_collisions; i++) {
        const sol_limit_t *c = g_world.collision_zones[i];
        if (!c) continue;
        u8 f = *(const u8 *)c;
        if ((f & 1) && !(f & 2)) ray_poly(c, g->pos, sv, cv, &best, &found);
    }
    if (!found) return 0;
    *len = best;
    return 1;
}
/* sub_475990 @ 0x475990: ammo "OB%02d" (byte_4DB863[weapon]) qty > 0 ->
 * consume one; weapon 55 also needs OB08 (inventory.c). */
static i32 shot_ammo(entity_t *a) { return inv_take_ammo(ESTR(a, 0xD2)); }

static i32 shoot(entity_t *a, entity_t *t1, entity_t *t2) {
    if (a == g_player_entity && !shot_ammo(a)) return 0;   /* (key 0x12 bypasses the check) */
    E32(a, 0xD04) = 0x0E;
    obc_node_t *g = EROOT(a);
    i32 ang;
    if (ANIM(a) && (CAN_FLAGS(ANIM(a)) & 1) && g->child)
        ang = (g->rot[2] - (g->child->rot[0] - CAN_ROOT_YAW(ANIM(a)))) & 0xFFFF;
    else
        ang = g->rot[2] & 0xFFFF;
    ang += 0x4000;
    /* asm "sine_table" holds cos (obc.c trig_cos/trig_sin). */
    f64 sv = cosine_table[(((u32)ang + 8u) >> 4) & 0xFFF];
    f64 cv = cosine_table[(((u32)ang - 0x3FF8u) >> 4) & 0xFFF];
    i32 dir[3] = { (i32)sv, 0, (i32)cv };
    f64 len;
    if (!shot_ray(a, dir, &len)) return 0;
    i32 tx = (i32)(sv * len + g->pos[0]), ty = g->pos[1], tz = (i32)(cv * len + g->pos[2]);
    entity_t *t[2] = { t1, t2 };
    for (i32 i = 0; i < 2; i++) {
        entity_t *v = t[i];
        if (!v || E32(v, 0xD1C)) continue;
        if (!in_cone(g->pos, EROOT(v)->pos, dir, len)) continue;
        if (v == g_player_entity) {
            E32(v, 0xD1C) = 1;                     /* damage applied by attempt_on_player */
            g_blood = 9;
            g_blood_pos[0] = EROOT(v)->raw_88[2];  /* gravit +0x90/+0x94/+0x98 */
            g_blood_pos[1] = EROOT(v)->raw_88[3];
            g_blood_pos[2] = EROOT(v)->raw_88[4];
        }
        E32(v, 0xC74) = 1;                         /* enemies: scripts read it (DIVERS 18) */
        return 1;
    }
    E32(a, 0xD20) = tx; E32(a, 0xD24) = ty; E32(a, 0xD28) = tz;   /* miss point */
    return 0;
}

/* Muzzle flash (sub_41AED1 @ 0x41BB2D) and miss spark (@ 0x41BBD6). */
static void muzzle_flash(entity_t *e) {
    obc_node_t *w = (obc_node_t *)EPTR(e, 0x178);
    if (w && w->child) {
        E32(e, 0xE5C) = 1; E32(e, 0xE58) = now_ms();
        w->child->child = object_flash(NULL);      /* dword_5099C0 under the muzzle */
        effect_shell_casing(&w->raw_88[2], &w->child->raw_88[2],
                            EROOT(e) ? EROOT(e)->rot[2] : 0, EDESC(e)[0x97]);   /* @ 0x41BB2D */
    }
}
/* update_game_hud @ 0x467E8B, before an actor is drawn: the flash shrinks
 * from full size (+0x6C = 0x100) to nothing over 100 ms, then is unhooked.
 * Returns what is added to the actor's light (+0x64) for this draw. */
i32 combat_flash_tick(entity_t *e) {
    if (!e || !E32(e, 0xE5C)) return 0;
    obc_node_t *w = (obc_node_t *)EPTR(e, 0x178);
    i32 now = now_ms(), t = now - E32(e, 0xE58);
    if (E32(e, 0xE58) + 100 < now) {
        E32(e, 0xE5C) = 0;
        if (w && w->child) w->child->child = NULL;
        return 0;
    }
    if (w && w->child && w->child->child) w->child->child->raw_60[3] = 0x100 - (t << 8) / 100;
    return 70 - t * 70 / 100;
}

static void miss_spark(entity_t *e) {
    if (E32(e, 0xD20) || E32(e, 0xD24) || E32(e, 0xD28)) {
        i32 p[3] = { E32(e, 0xD20), E32(e, 0xD24) + 0x8CA0, E32(e, 0xD28) };
        fx_puff_spark(p);                          /* sub_42F476 @ 0x41BC2E / 0x41BE4E */
        E32(e, 0xD20) = 0; E32(e, 0xD24) = 0; E32(e, 0xD28) = 0;
    }
}

/* =========================================================================
 * Enemy flame projectile ("lance-feu", weapon class flag 0x20).
 *   process_counter_attack(.., 1) @ 0x410F76   launch from the weapon tip
 *   process_entity_direction_and_state @ 0x411333   flight, hit, impact
 *   get_distance_between_points @ 0x410490   range = distance to the wall
 * The original keeps the shot in a global pseudo-entity (current_entity) with
 * the weapon's OB54 tree in +0x50; +0xA0 = in flight, +0x70 = 2 once spent.
 * Here it is the file-static g_fl, drawn by the scene like an actor.
 * ========================================================================= */
static struct {
    i32           active;          /* current_entity +0xA0 */
    obc_node_t   *root;            /* +0x50 */
    const ome_matr_t *matr;        /* +0x88 */
    i32           start[3];        /* global_dword_543C20.. */
    i32           trail[3];        /* dword_543BF0: where the last puff went */
    f64           speed, grav;     /* global_dbl_543C30 / 543C38 */
    f64           hcos, vsin;      /* dbl_543B28 / dbl_543C10 */
    f64           range;           /* dbl_543C00 */
    i32           mode;            /* global_dword_543C08: 3072 flame */
    i32           heading;         /* global_dword_543BEC */
    i32           t0;              /* level_timer */
} g_fl;

void combat_projectile_reset(void) { memset(&g_fl, 0, sizeof(g_fl)); }

/* sub_47398A @ 0x473AE8: a broken ('Q') weapon in hand loses its blade. The
 * deepest node of the weapon, when it is "armeb", is cut off and parked in
 * the projectile slot, not drawn (+0x70 = 0, +0x74 = 2). */
void combat_blade_park(obc_node_t *weapon_root) {
    obc_node_t *n = weapon_root;
    if (!n) return;
    while (n->child) n = n->child;
    if (strcmp(n->name, "armeb") == 0) {
        if (n->parent) n->parent->child = NULL;
        g_fl.root = n;
    }
    g_fl.active = 0;
}

/* update_weapon_state @ 0x411BA9: whatever the projectile slot holds goes
 * back under its "arme" parent, and the slot is emptied. */
void combat_weapon_restore(void) {
    obc_node_t *r = g_fl.root;
    if (!r) return;
    if (r->parent && strcmp(r->parent->name, "arme") == 0) r->parent->child = r;
    g_fl.root = NULL;
}

/* get_distance_between_points @ 0x410490: from `from`, along the player's
 * facing (+0x4000), the nearest forward crossing of any wall edge: the world
 * boundary and every live "col" polygon. Result in units of 16384 world. */
static i32 ray_to_wall(const entity_t *p, const i32 *from, f64 *out) {
    const obc_node_t *r = EROOT(p);
    i32 yaw;
    if (ANIM(p) && (CAN_FLAGS(ANIM(p)) & 1) && r->child)
        yaw = (r->rot[2] - (r->child->rot[0] - CAN_ROOT_YAW(ANIM(p)))) & 0xFFFF;
    else
        yaw = r->rot[2] & 0xFFFF;
    i32 a = yaw + 0x4000;
    f64 c = cosine_table[(((u32)a + 8u) >> 4) & 0xFFF];
    f64 s = cosine_table[(((u32)a - 16376u) >> 4) & 0xFFF];
    f64 best = 0.0;
    i32 have = 0;
    const sol_limit_t *polys[1 + WORLD_MAX_COLLISIONS];
    i32 np = 0;
    if (g_world.world_controller) polys[np++] = g_world.world_controller;
    for (i32 i = 0; i < g_world.num_collisions && i < WORLD_MAX_COLLISIONS; i++) {
        const sol_limit_t *z = g_world.collision_zones[i];
        if (z && (z->flags & 1) && !(z->flags & 2)) polys[np++] = z;
    }
    for (i32 k = 0; k < np; k++) {
        const sol_limit_t *z = polys[k];
        for (i32 i = 0; i < z->vertex_count; i++) {
            const i32 *v0 = z->vertices[i];
            const i32 *v1 = z->vertices[i == z->vertex_count - 1 ? 0 : i + 1];
            f64 e0 = s * (f64)(v0[0] - from[0]) - c * (f64)(v0[2] - from[2]);
            f64 e1 = s * (f64)(v1[0] - from[0]) - c * (f64)(v1[2] - from[2]);
            if (!((e0 <= 0.0 && e1 >= 0.0) || (e0 >= 0.0 && e1 <= 0.0))) continue;
            f64 dx = (f64)(v1[0] - v0[0]), dz = (f64)(v0[2] - v1[2]);
            f64 t = ((f64)(v0[2] - from[2]) * dx + (f64)(v0[0] - from[0]) * dz) / (s * dx + c * dz);
            if (t <= 0.0) continue;
            if (!have || t < best) { best = t; have = 1; }
        }
    }
    if (!have) return 0;
    *out = best;
    return 1;
}

/* process_counter_attack @ 0x410F76, a3 = 1. */
static void flame_launch(entity_t *e) {
    game_object_t *w = (game_object_t *)EPTR(e, 0xD64);
    entity_t *pl = g_player_entity;
    if (!w || !w->proj || !pl || !EROOT(e) || !EROOT(pl)) return;
    obc_node_t *tip = EBONE(e, 31);                    /* run_entity_callback(e, 31, ..) */
    if (!tip) return;
    while (tip->child) tip = tip->child;
    obc_node_t *t = w->proj;
    const obc_node_t *sr = EROOT(e);
    g_fl.speed = 12.0 * 3.662109375;
    g_fl.grav  = 5.0;
    g_fl.mode  = 3072;
    g_fl.root  = t;
    g_fl.matr  = &w->proj_matr;
    t->rot[0] = sr->rot[0]; t->rot[2] = sr->rot[2]; t->rot[1] = sr->rot[1];
    fmat_t tm;                                          /* sub_492310: the tip's world position */
    node_matrix(EROOT(e), tip, &tm);
    t->pos[0] = tm.t[0]; t->pos[1] = tm.t[1]; t->pos[2] = tm.t[2];
    t->raw_88[2] = t->pos[0]; t->raw_88[3] = t->pos[1]; t->raw_88[4] = t->pos[2];
    g_fl.hcos = (f64)cosine_table[(((u32)g_fl.mode + 8u) >> 4) & 0xFFF] * 0.00006103515625;
    g_fl.vsin = (f64)cosine_table[(((u32)g_fl.mode - 16376u) >> 4) & 0xFFF] * 0.00006103515625;
    memcpy(g_fl.start, t->pos, sizeof(g_fl.start));
    memcpy(g_fl.trail, t->pos, sizeof(g_fl.trail));
    if (ANIM(e) && (CAN_FLAGS(ANIM(e)) & 1) && sr->child)
        g_fl.heading = (sr->rot[2] - (sr->child->rot[0] - CAN_ROOT_YAW(ANIM(e)))) & 0xFFFF;
    else
        g_fl.heading = (sr->rot[2] & 0xFFFF) + 0x4000;
    if (!ray_to_wall(pl, g_fl.start, &g_fl.range)) g_fl.range = 0.0;
    g_fl.t0 = now_ms();
    g_fl.active = 1;
}

/* process_counter_attack @ 0x410F76, a3 = 0: the broken blade becomes the
 * projectile, thrown backward (mode -16384: no rise, the ground distance
 * runs against the heading) at speed 1.0 and falls under gravity 5 until it
 * is 12000 above the floor. No flame trail, no impact. Its world position is
 * taken before it is cut from the weapon. */
static void blade_launch(entity_t *p, obc_node_t *blade, const ome_matr_t *matr) {
    entity_t *pl = g_player_entity;
    if (!p || !EROOT(p) || !blade || !pl) return;
    const obc_node_t *sr = EROOT(p);
    fmat_t tm;
    node_matrix(EROOT(p), blade, &tm);                  /* run_entity_callback(p, 31, ..) */
    g_fl.speed = 1.0 * 3.662109375;
    g_fl.grav  = 5.0;
    g_fl.mode  = -16384;
    g_fl.root  = blade;
    g_fl.matr  = matr;
    blade->rot[0] = sr->rot[0]; blade->rot[1] = sr->rot[1]; blade->rot[2] = sr->rot[2];
    blade->pos[0] = tm.t[0]; blade->pos[1] = tm.t[1]; blade->pos[2] = tm.t[2];
    blade->raw_88[2] = tm.t[0]; blade->raw_88[3] = tm.t[1]; blade->raw_88[4] = tm.t[2];
    g_fl.hcos = (f64)cosine_table[(((u32)g_fl.mode + 8u) >> 4) & 0xFFF] * 0.00006103515625;
    g_fl.vsin = (f64)cosine_table[(((u32)g_fl.mode - 16376u) >> 4) & 0xFFF] * 0.00006103515625;
    memcpy(g_fl.start, blade->pos, sizeof(g_fl.start));
    memcpy(g_fl.trail, blade->pos, sizeof(g_fl.trail));
    if (ANIM(p) && (CAN_FLAGS(ANIM(p)) & 1) && sr->child)
        g_fl.heading = (sr->rot[2] - (sr->child->rot[0] - CAN_ROOT_YAW(ANIM(p)))) & 0xFFFF;
    else
        g_fl.heading = (sr->rot[2] & 0xFFFF) + 0x4000;
    if (!ray_to_wall(pl, g_fl.start, &g_fl.range)) g_fl.range = 0.0;
    g_fl.t0 = now_ms();
    g_fl.active = 1;
}

static f64 dist2_xz(const obc_node_t *a, const obc_node_t *b) {
    f64 dx = (f64)(a->raw_88[2] - b->raw_88[2]), dz = (f64)(a->raw_88[4] - b->raw_88[4]);
    return dx * dx + dz * dz;
}

/* The flame is spent at world (x, y, z): burst, sound, damage within 120000 units. */
static void flame_impact(const i32 *at) {
    entity_t *pl = g_player_entity;
    fx_flame_burst(at[0], at[1], at[2]);                 /* process_entity_random_transformations */
    if (pl) sfx_entity_named(pl, "impactf");
    obc_node_t pt;
    memset(&pt, 0, sizeof(pt));                          /* only raw_88 is read by dist2_xz */
    pt.raw_88[2] = at[0]; pt.raw_88[4] = at[2];
    if (pl && EROOT(pl) && dist2_xz(EROOT(pl), &pt) < 1.44e10) {
        HP(pl) -= 100;
        if (HP(pl) <= 0) {
            play_death(pl);                              /* D04 = 0x1A */
            lieu_set_death_state(4);                     /* game_death_state = 4 */
        } else {
            E32(pl, 0xD04) = 0x18;
        }
        scene_hud_refresh();                             /* update_player_interface(.., 1) */
    }
    entity_t *c[2] = { g_companion_entity, g_secondary_companion_entity };
    for (i32 i = 0; i < 2; i++)
        if (c[i] && EROOT(c[i]) && !EDESC(c[i])[0x96] && dist2_xz(EROOT(c[i]), &pt) < 1.44e10)
            E32(c[i], 0xC74) = 1;                        /* hit flag the scripts read */
}

// 00411333
void combat_projectile_tick(void) {
    if (!g_fl.active || !g_fl.root) return;
    entity_t *pl = g_player_entity;
    obc_node_t *r = g_fl.root;
    f64 t = (f64)(now_ms() - g_fl.t0) * 0.001;
    f64 s = t * g_fl.speed;
    f64 vc = (f64)cosine_table[(((u32)g_fl.heading + 8u) >> 4) & 0xFFF];
    f64 vs = (f64)cosine_table[(((u32)g_fl.heading - 16376u) >> 4) & 0xFFF];
    i32 dir[3] = { (i32)vc, 0, (i32)vs };
    f64 a = g_fl.hcos * s;                               /* angle_threshold: ground travelled */
    f64 dy = g_fl.vsin * s - g_fl.grav * 4.905 * t * t;
    i32 flying = !((f64)r->pos[1] - 12000.0 <= (f64)scene_fx_floor(r->pos[0], r->pos[2])) &&
                 a < g_fl.range;
    i32 hit = !flying;
    if (flying) {
        r->pos[0] = (i32)((f64)g_fl.start[0] + a * vc);
        r->pos[1] = (i32)(dy * 16384.0 + (f64)g_fl.start[1]);
        r->pos[2] = (i32)((f64)g_fl.start[2] + vs * a);
        r->raw_88[2] = r->pos[0]; r->raw_88[3] = r->pos[1]; r->raw_88[4] = r->pos[2];
        if (g_fl.mode != -16384) {
            r->rot[0] += 0x2000;
            r->rot[2] += 0x2000;
            fx_puff_flame(g_fl.trail, 180);              /* initialize_entity_positions x2 */
            fx_puff_flame(g_fl.trail, 180);
            memcpy(g_fl.trail, r->pos, sizeof(g_fl.trail));
            entity_t *c[2] = { g_companion_entity, g_secondary_companion_entity };
            for (i32 i = 0; i < 2 && !hit; i++) {
                if (!c[i] || !EROOT(c[i]) || EDESC(c[i])[0x96]) continue;
                if (pl && in_cone(EROOT(pl)->pos, EROOT(c[i])->pos, dir, a) &&
                    dist2_xz(EROOT(c[i]), r) < 900000000.0)
                    hit = 1;
            }
        }
    }
    if (!hit) return;
    if (g_fl.mode != -16384) {
        i32 at[3] = { r->raw_88[2], r->raw_88[3], r->raw_88[4] };
        flame_impact(at);
    }
    g_fl.active = 0;                                     /* current_entity +0xA0 = 0 */
}

i32 combat_projectile_draw(effect_draw_t *out) {
    if (!g_fl.active || !g_fl.root || !out) return 0;
    out->root = g_fl.root;
    out->matr = g_fl.matr;
    out->ground_y = scene_fx_floor(g_fl.root->pos[0], g_fl.root->pos[2]);
    return 1;
}

/* =========================================================================
 * Animation messages — sub_41AED1 types 0x11 / 0x15 / 0x19 / 0x24.
 * ========================================================================= */
void combat_anim_message(entity_t *e, i32 type, i32 p) {
    if (type == 0x11) {                            /* 0x41BA96: enemy shot / thrown */
        if (e != g_player_entity) shoot(e, g_player_entity, NULL);
        u8 wf = weapon_flags(e);
        if (wf & (0x10 | 0x40 | 0x80)) {
            if (!(wf & 0x40)) muzzle_flash(e);     /* no flash for the cracker */
            miss_spark(e);
        }
        if (wf & 0x20)
            flame_launch(e);       /* process_entity_action @ 0x411C06 -> process_counter_attack(.., 1) */
    }
    if (type == 0x15 && e == g_player_entity) {    /* 0x41BC8F: player fires */
        muzzle_flash(e);
        entity_t *c = g_companion_entity, *s = g_secondary_companion_entity;
        if (c && (EDESC(c)[0x96] || PERSONA(c) == g_cinematic_mode)) c = NULL;
        if (s && (EDESC(s)[0x96] || PERSONA(s) == g_cinematic_mode)) s = NULL;
        shoot(e, c, s);
        miss_spark(e);
    }
    if (type == 0x19 && PERSONA(e) != 0x40) {      /* 0x41C717: sparks at bone p */
        obc_node_t *b = (p >= 0 && p < ENTITY_BONE_SLOTS) ? EBONE(e, p) : NULL;
        if (b) {
            g_spark_pos[0] = b->raw_88[2]; g_spark_pos[1] = b->raw_88[3]; g_spark_pos[2] = b->raw_88[4];
            parry_sparks();
        }
    }
    if (type == 0x24 && e == g_player_entity)      /* 0x41CB5F: weapon wear 1 */
        weapon_wear(1);
}

/* =========================================================================
 * Enemy HP bar — sub_45C700 @ 0x45C700 (+ update_companion_status @ 0x45C9C5
 * without the timer). Slot 0 = companion_entity, 1 = secondary. Copies
 * GINETTE.GIF (dword_4DDE1C, 20x75 fallback) into dword_4DE648[slot]
 * (game_init.c g_health_bmap_a/_b), blanks the empty part with colour 0x7F:
 * fill (7, 9)-(12, 68 - v), v = hp*59 >> 10 clamped 0..59, 1 if alive.
 * Overlay record type 13 at (10 + 30*slot, 10), shown 2000 ms after the last
 * hit (entity+0xCE4), drawn by update_game_hud case 13 @ 0x467C23.
 * ========================================================================= */

void combat_enemy_bar(entity_t *e) {
    if (g_debug_flags & 2) return;
    i32 slot = (e == g_companion_entity) ? 0 : (e == g_secondary_companion_entity) ? 1 : -1;
    if (slot < 0) return;
    E32(e, 0xCE4) = now_ms();
    i32 hp = HP(e);
    i32 v = (hp * 59) / 1024;                      /* cdq/and 3FF/sar 10 = truncation */
    if (v < 0) v = 0;
    if (v > 59) v = 59;
    if (hp > 0 && v < 1) v = 1;
    bmap_t *src = game_init_get_ginette(), *dst = game_init_get_health_bmap(slot);
    if (!src || !dst) return;
    ls_bit_move(dst, src, 0, 0, src->width, src->height, 0, 0, 0);
    ls_fill_rect(dst, 7, 9, 0x0C, 59 - v + 9, 0x7F);
}
/* =========================================================================
 * create_model_render_data @ 0x402877: a corpse (any persona but 64)
 * becomes floor. Over the body parts in bone slots 1, 9, 17, 2 and 3 the
 * vertices of their first atom are put in world space; for each part one
 * square floor zone (flag 1, 4 corners) at the part's top (largest y)
 * spans its x/z bounds and joins the level's floor list
 * (render_buffer_pool, 110 slots), so whoever walks over the body steps
 * onto it. finalize_render_data @ 0x458A57 fills the edge normals
 * (x, z * 1024 / length) and lengths.
 * ========================================================================= */
static void sol_finalize(u8 *z) {
    i32 n = *(i32 *)(z + 0x1D8);
    i32 *pt = (i32 *)(z + 0x14), *nrm = (i32 *)(z + 0xD4), *len = (i32 *)(z + 0x194);
    for (i32 i = 0; i < n; i++) {
        i32 j = (i + 1 < n) ? i + 1 : 0;              /* the last edge closes the loop */
        f64 dx = (f64)(pt[3 * j] - pt[3 * i]), dz = (f64)(pt[3 * j + 2] - pt[3 * i + 2]);
        f64 l = dz * dz + dx * dx;
        if (l == 0.0) continue;
        l = sqrt(l);
        nrm[3 * i] = (i32)(dx * 1024.0 / l);
        nrm[3 * i + 2] = (i32)(dz * 1024.0 / l);
        len[i] = (i32)l;
    }
}

void combat_corpse_floor(entity_t *e) {
    static const i32 k_slots[5] = { 1, 9, 17, 2, 3 };
    if (!e || !EROOT(e) || PERSONA(e) == 64) return;
    for (i32 k = 0; k < 5; k++) {
        obc_node_t *n = EBONE(e, k_slots[k]);
        const atm_atom_t *a = n ? n->atom[0] : NULL;
        if (!a || !a->verts || !a->faces) continue;
        fmat_t m;
        node_matrix(EROOT(e), n, &m);
        i32 x0 = 0x7F7F7F7F, z0 = 0x7F7F7F7F, x1 = (i32)0x80808081, z1 = (i32)0x80808081, y1 = (i32)0x80808081;
        for (i32 f = 0; f < a->face_count; f++) {
            const i32 *fc = a->faces + (size_t)f * ATM_FACE_STRIDE;
            for (i32 j = 0; j < fc[ATM_FACE_VCNT] && j < 4; j++) {
                const i32 *v = a->verts + (size_t)fc[ATM_FACE_IDX + j] * ATM_VERT_STRIDE;
                i32 w[3] = { v[0], v[1], v[2] };
                fmat_transform_point(&m, w);
                if (w[0] < x0) x0 = w[0];
                if (w[0] > x1) x1 = w[0];
                if (w[2] < z0) z0 = w[2];
                if (w[2] > z1) z1 = w[2];
                if (w[1] > y1) y1 = w[1];
            }
        }
        if (g_world.num_stairs >= WORLD_MAX_STAIRS) return;
        u8 *z = (u8 *)calloc(1, sizeof(sol_limit_t) > SOL_LIMIT_SIZE ? sizeof(sol_limit_t) : SOL_LIMIT_SIZE);
        if (!z) return;
        *(u32 *)z |= 1;
        i32 *pt = (i32 *)(z + 0x14);
        const i32 c[4][2] = { { x0, z0 }, { x1, z0 }, { x1, z1 }, { x0, z1 } };
        for (i32 i = 0; i < 4; i++) { pt[3 * i] = c[i][0]; pt[3 * i + 1] = y1; pt[3 * i + 2] = c[i][1]; }
        i32 *h = (i32 *)(z + 0x1D4);
        h[0] = 1; h[1] = 4;                                /* +0x1D4, vertex count */
        h[2] = x0; h[3] = y1; h[4] = z0;                   /* +0x1DC bounds */
        h[5] = x1; h[6] = y1; h[7] = z1;
        h[8] = (x1 + x0) / 2; h[9] = y1; h[10] = (z1 + z0) / 2;
        h[11] = (i32)0x88001C9C; h[12] = 0x7E38E38C;       /* -2013235812, 2117592124 */
        sol_finalize(z);
        g_world.stair_zones[g_world.num_stairs++] = (sol_limit_t *)z;
    }
}

/* =========================================================================
 * update_game_progression @ 0x405003: the infected hero (persona 2 or 3)
 * regains energy, and score_counter (the corruption meter, 0..0x3FF)
 * creeps up: 1 per 20 s (2 for persona 3), 1 per 40 s at full energy. Half
 * a second after each room change the level script gets event 6 with:
 *   0  the meter reached 450        2  it reached 950
 *   1  persona 2 above 500, alone   3  persona 3 under 450, alone
 *   4  persona 3 at 0x3FF
 * "Alone" = no live companion within 300000 and no +0xC78 in progress.
 * ========================================================================= */
static i32 s_last_energy, s_last_score, s_last_event_check, s_score_level;

/* last_event_check_time = now (sub_46E883 camera change, 0x46DFEC level). */
void combat_progress_room(void) { s_last_event_check = now_ms(); }

static b8 companion_near(entity_t *c) {
    return c && EDESC(c) && !EDESC(c)[0x96] && dist_xz(g_player_entity, c) < 300000;
}

void combat_regen_tick(void) {
    entity_t *p = g_player_entity;
    if (!p || !EDESC(p) || HP(p) <= 0) return;
    i32 pv = PERSONA(p), t = now_ms();
    if (pv == 0 || pv == 1) return;
    i32 ws = state ? (i32)state->current_level_id : 0;         /* world_state */
    i32 sc = scene_score_get();
    if (pv == 2) {
        if (t - s_last_energy >= 2000 && HP(p) < 1023) { s_last_energy = t; HP(p)++; scene_hud_refresh(); }
        if (HP(p) == 1023) {
            if (t - s_last_score >= 40000 && sc < 1023) { s_last_score = t; scene_score_set(++sc); scene_hud_refresh(); }
        } else if (t - s_last_score >= 20000 && sc < 1023) {
            s_last_score = t; scene_score_set(++sc); scene_hud_refresh();
        }
    }
    if (pv == 3) {
        entity_t *c = g_companion_entity;
        if (c && EDESC(c) && PERSONA(c) == 40 && HP(c) < 1023) HP(c) = 1023;
        if (t - s_last_energy >= 1000) {
            s_last_energy = t;
            if (HP(p) < 1023) { HP(p)++; scene_hud_refresh(); }
            if (ws == 43 && c && EDESC(c) && HP(c) < 1023) { HP(c) += 50; combat_enemy_bar(c); }
        }
        if (HP(p) == 1023) {
            if (t - s_last_score >= 40000 && sc < 1023) { s_last_score = t; scene_score_set(++sc); scene_hud_refresh(); }
        } else if (t - s_last_score >= 20000 && sc < 1023) {
            s_last_score = t; sc += 2; scene_score_set(sc); scene_hud_refresh();
        }
    }
    if (t - s_last_event_check < 500) return;
    if (sc >= 450 && s_score_level < 450) {
        lieu_event6_fire(0);
        s_score_level = sc;
        return;
    }
    if (sc >= 950 && s_score_level < 950) {
        lieu_event6_fire(2);
        s_score_level = sc;
        return;
    }
    s_score_level = sc;
    b8 alone = !companion_near(g_companion_entity) && !companion_near(g_secondary_companion_entity) &&
               !E32(p, 0xC78);
    if (sc > 500 && pv == 2 && !g_player_movement_locked) {
        if (!alone) return;
        lieu_event6_fire(1);
    }
    if (sc < 450 && pv == 3 && !g_player_movement_locked && (ws < 40 || ws > 44)) {
        if (!alone) return;
        lieu_event6_fire(3);
    }
    if (sc >= 1023 && pv == 3) lieu_event6_fire(4);
}

/* =========================================================================
 * Hooks used by combat_player.c (sub_451BF9 path)
 * ========================================================================= */
extern i32 actor_head_track(entity_t *self, entity_t *tgt);

i32  combat_hook_score_get(void)           { return scene_score_get(); }
void combat_hook_score_add(i32 v)          { scene_score_set(scene_score_get() + v); scene_hud_refresh(); }
void combat_hook_hud_refresh(void)         { scene_hud_refresh(); }
i32  combat_hook_block(entity_t *p, entity_t *en) { combat_block(p, en); return 0; }   /* process_combat_block */
i32  combat_hook_entity_damage(entity_t *atk, entity_t *vic) { (void)vic; return calc_damage(atk); }
void combat_hook_blood(entity_t *vic) { if (g_blood && !(g_debug_flags & 2)) blood_burst(vic); }
i32  combat_hook_check_revival(entity_t *vic) { return cramped(vic); }               /* check_entity_revival */
i32  combat_hook_contact(entity_t *atk, entity_t *vic) { return strike_hits(atk, vic); } /* sub_429695 */
i32  combat_hook_has_ammo(const c8 *w)     { return inv_take_ammo(w); }               /* sub_475990 */
i32  combat_hook_ray_dist(entity_t *a, f64 *out) { return shot_ray(a, NULL, out); }  /* get_distance_between_points */
i32  combat_hook_in_cone(const i32 *t, const i32 *f, const i32 *d, f64 r) { return in_cone(f, t, d, r); }
i32  combat_hook_head_track(entity_t *s, entity_t *t) { return actor_head_track(s, t); }
void combat_hook_objects_flagbits(game_object_t *o) { (void)o; }                      /* sub_4728DF */

/* update_game_hud case 13 (0x467C23): the enemy bars, straight onto the
 * port's 32-bit frame (palette of GINETTE). */
void combat_enemy_bar_fb(u32 *fb, i32 fw, i32 fh) {
    bmap_t *gin = game_init_get_ginette();
    if (!fb || !gin || !gin->palette) return;
    entity_t *e[2] = { g_companion_entity, g_secondary_companion_entity };
    for (i32 i = 0; i < 2; i++) {
        if (!e[i] || !E32(e[i], 0xCE4) || now_ms() - E32(e[i], 0xCE4) > 2000) continue;
        bmap_t *b = game_init_get_health_bmap(i);
        if (b && b->pixels) blit_bmap_to_framebuffer(fb, fw, fh, b, gin->palette, view_ox() + 10 + 30 * i, 10);
    }
}
