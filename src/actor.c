/*
 * actor.c — character runtime: creation, placement, animation playback.
 *
 * Ported from dkev.exe:
 *   sub_46493B @ 0x46493B  actor allocation + persona load
 *   sub_462C9E @ 0x462C9E  persona descriptor from the .OME header (HDD)
 *   sub_4640BC @ 0x4640BC  POSPERSO
 *   sub_463FB5 @ 0x463FB5  placement + zone attachment
 *   sub_463C2E @ 0x463C2E  placement, first animation, floor standing
 *   sub_44411D @ 0x44411D  actor lookup by persona id
 *   sub_41918C, prepare_entity_animation, play_entity_animation,
 *   is_entity_in_animation, process_entity_state_change
 *   sub_414B8C / sub_414C8A / sub_414E66  keyframe sampling
 *   sub_414DDE / sub_415021               pose -> bone nodes
 *   sub_463A24 @ 0x463A24  node world positions
 *   sub_457345 @ 0x457345  floor height ("generate_effect")
 *   update_entity_animation_timings @ 0x405A6C
 *
 * See actor.h for the model; entity.h for the record layout.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>
#include <strings.h>

#include "libsys/common.h"
#include "libsys/graphics/shading.h"
#include "libsys/file_system.h"
#include "material.h"
#include "state.h"
#include "actor.h"
#include "scene.h"
#include "game_init.h"
#include "inventory.h"
#include "world.h"
#include "lieu_cb.h"
#include "combat.h"

persona_desc_t g_persona_desc[PERSONA_COUNT];
u8             g_hero_desc[HERO_COUNT][HERO_DESC_SIZE];

entity_t *g_player_entity              = NULL;
entity_t *g_companion_entity           = NULL;
entity_t *g_secondary_companion_entity = NULL;

f64 g_anim_divisor = 0.48;          /* animation_timing_divisor, dbl_4B72A0 */

/* game_state @ 0x4B70E8 side: the hero currently controlled (sub_46493B
 * stores it when the player slot is created). */
static i32 g_hero_id = 0;

i32 actor_hero_id(void) { return g_hero_id; }

/* dword_4EC6A0 / dword_4ECD3C — list of live actors, appended by
 * sub_46493B and shortened by sub_4658D4. */
static entity_t *g_actor_list[0x62];
static i32       g_actor_count = 0;

/* byte_4F60E0 — 0x1000-byte nav workspace per actor slot (entity+0xCD8). */
static u8 g_nav_workspace[0x3000];
u8 *actor_nav_workspace(i32 slot) { return &g_nav_workspace[(slot & 3) % 3 * 0x1000]; }


static u32 now_ms(void) { return state ? state->current_game_time : 0; }

/* =========================================================================
 * Tables
 * ========================================================================= */

/* The hero and persona records (0x46C10C..0x46C219); game_init_46BEEB
 * rebuilds them for every new game (sub_43A63D). */
void actor_desc_reset(void) {
    /* 0x46C10C: four hero records, stride 0x318 */
    memset(g_hero_desc, 0, sizeof(g_hero_desc));
    for (i32 i = 0; i < HERO_COUNT; i++) {
        *(i32 *)&g_hero_desc[i][0x84] = 0x3FF;
        for (i32 j = 0; j < 0x1F; j++) *(i32 *)&g_hero_desc[i][4 + j * 4] = -1;
    }
    /* 0x46C199: 98 persona records, stride 0x220 */
    memset(g_persona_desc, 0, sizeof(g_persona_desc));
    for (i32 i = 0; i < PERSONA_COUNT; i++)
        for (i32 j = 0; j < 0x1F; j++) *(i32 *)&g_persona_desc[i].raw[4 + j * 4] = -1;
}

void actor_tables_reset(void) {
    actor_desc_reset();
    /* 0x46C23C: memset(companion_entity, 0, 8) */
    g_companion_entity = NULL;
    g_secondary_companion_entity = NULL;
    g_actor_count = 0;
}

entity_t *actor_find(i32 id) {                        /* sub_44411D */
    if (id < 0) return NULL;
    if (id < HERO_COUNT) return g_player_entity;
    if (id >= PERSONA_COUNT) return NULL;
    return g_persona_desc[id].entity;
}

/* =========================================================================
 * Persona descriptor — sub_462C9E @ 0x462C9E, HDD install path.
 *
 * The descriptor lives in the header of the persona's .OME:
 *   "CTX3", file date, header size, block size
 *   heroes:  7 blocks of 0x280 bytes -> hero record +0x98, one per weapon
 *            family; only the matching block is kept, the rest are skipped
 *   others:  one 0x189-byte block    -> persona record +0x97
 *   i32 n, n bytes                   -> entity+0xD2 (default weapon name)
 *   i32 lip-sync flag (dword_4ECA28); when set six dwords follow
 *   five dwords                      -> entity+0xC50, C54, C5C, C60, C58
 *   i32 energy                       -> record+0x84 (persona, if unset)
 * ========================================================================= */

static i32 read_i32(FILE *f, i32 *out) { return fread(out, 4, 1, f) == 1; }

static i32 g_ai_flag, g_ai_param[6];   /* dword_4ECA28 ("bouche" key present) + lip-sync keys (coefbouche, gauche, droite, haut gauche, haut droite, bas) */

static i32 actor_desc_load(const c8 *dir_name, i32 id, i32 weapon, entity_t *e) {
    c8 vpath[64], host[512];
    snprintf(vpath, sizeof(vpath), "PERSOS>%s.OME", dir_name);
    const c8 *base = (state && state->game_path) ? state->game_path : ".";
    if (!ls_resolve_path(base, vpath, host, (i32)sizeof(host))) {
        print("actor: %s not found\n", vpath);
        return 0;
    }
    FILE *f = ls_open(host, "rb");
    if (!f) return 0;

    i32 ok = 0, magic = 0, v = 0, size = 0;
    if (!read_i32(f, &magic) || magic != 0x33585443) goto done;   /* "CTX3" */
    if (!read_i32(f, &v) || !read_i32(f, &v) || !read_i32(f, &size)) goto done;

    if (size == HERO_DESC_SIZE - 0x98) {
        /* Heroes: block 0 is the bare-handed set; blocks 1..6 belong to the
         * weapon families tested by is_character_type_a/b/c, sub_47271C,
         * sub_472746, sub_472770 against combat_ability_table. Weapons are
         * not wired yet, so only block 0 can match. */
        u8 fl = (weapon > 0 && weapon < 100) ? objets_flags(weapon) : 0;
        const i32 want[7] = { weapon == 0, fl & 0x04, fl & 0x08, fl & 0x10,
                              fl & 0x20, fl & 0x40, fl & 0x80 };
        for (i32 k = 0; k < 7; k++) {   /* 0x462EFA: the last matching class wins */
            if (want[k]) {
                if (fread(&g_hero_desc[0][0x98], 1, (size_t)size, f) != (size_t)size) goto done;
            } else {
                fseek(f, size, SEEK_CUR);
            }
        }
        ok = 1;
    } else if (id >= 0 && id < PERSONA_COUNT && size == PERSONA_DESC_SIZE - 0x97) {
        persona_desc_t *d = &g_persona_desc[id];
        if (fread(&d->raw[0x97], 1, (size_t)size, f) != (size_t)size) goto done;
        i32 n = 0;
        if (!read_i32(f, &n) || n < 0 || n > 0x20) goto done;
        if (n && fread(ESTR(e, 0xD2), 1, (size_t)n, f) != (size_t)n) goto done;
        d->entity = e;
        ok = 1;
    }
    if (!ok) goto done;

    if (read_i32(f, &g_ai_flag) && g_ai_flag)
        for (i32 k = 0; k < 6; k++) read_i32(f, &g_ai_param[k]);   /* sub_462C9E: six */
    {
        static const i32 offs[5] = { 0xC50, 0xC54, 0xC5C, 0xC60, 0xC58 };
        for (i32 k = 0; k < 5; k++) read_i32(f, &E32(e, offs[k]));
    }
    if (id >= HERO_COUNT && id < PERSONA_COUNT) {
        persona_desc_t *d = &g_persona_desc[id];
        if (*(i32 *)&d->raw[0x84] == 0 && d->raw[0x96] == 0)
            read_i32(f, (i32 *)&d->raw[0x84]);
    }
done:
    ls_close(f);
    return ok;
}

/* =========================================================================
 * Creation — sub_46493B @ 0x46493B
 * ========================================================================= */

entity_t *actor_create(i32 id) {
    i32 num = (id >= 0x62) ? id - 0x60 : id;             /* var_88 */

    entity_t *e = (entity_t *)calloc(1, sizeof(entity_t));
    if (!e) return NULL;

    c8 name[16];
    snprintf(name, sizeof(name), "p%02d", id < 0 ? -id : id);  /* 464A07 */

    /* +0xAC: heroes share dword_4ECD50, others get their own record whose
     * first dword points back at the actor (464AD1..464B2A). */
    if (num < HERO_COUNT) {
        g_hero_id = num;
        EPTR(e, 0xAC) = g_hero_desc[0];
    } else if (id < PERSONA_COUNT) {
        g_persona_desc[id].entity = e;
        EPTR(e, 0xAC) = g_persona_desc[id].raw;
    }
    actor_desc_load(name, id < 0 ? -id : id, 0, e);       /* sub_462BCC */

    /* setup_creature("PERSOS>", name) -> +0x88 material, +0x50 tree. */
    void *mat = NULL, *obc = NULL;
    setup_creature("PERSOS>", name, &mat, &obc, 0);
    EPTR(e, 0x88) = mat;
    EPTR(e, 0x50) = obc;
    E32(e, 0xD64) = 0;  EPTR(e, 0xD64) = NULL;
    E32(e, 0xD68) = 0;  EPTR(e, 0xD68) = NULL;
    E32(e, 0x90) = 2;
    E32(e, 0x94) = 2;

    obc_node_t *skel = (obc_node_t *)obc;
    if (!skel) {
        print("actor: p%02d has no object tree\n", num);
        free(e);
        return NULL;
    }
    skel->pos[0] = skel->pos[1] = skel->pos[2] = 0;

    /* Hang the skeleton under the embedded "gravit" node (464C1F..464C90). */
    memset(&e->gravit, 0, sizeof(e->gravit));
    snprintf(e->gravit.name, sizeof(e->gravit.name), "gravit");
    e->gravit.child = skel;          /* +0x200 = gravit+0x7C */
    skel->parent    = &e->gravit;
    EPTR(e, 0x50)   = &e->gravit;

    E32(e, 0xD34) = (i32)now_ms();
    E32(e, 0x78) = 0;     E32(e, 0x7C) = 0;
    E32(e, 0x80) = 0x27F; E32(e, 0x84) = 0x1DF;
    E32(e, 0x10) = 0;     E32(e, 0x00) = 0;
    E32(e, 0x14) = 0;     E32(e, 0x04) = 0;
    E32(e, 0x18) = 0x27F; E32(e, 0x08) = 0x27F;
    E32(e, 0x1C) = 0x1DF; E32(e, 0x0C) = 0x1DF;
    E32(e, 0x64) = 0x50;
    E32(e, 0x70) = 1;
    E32(e, 0x74) = 1;
    E32(e, 0xE94) = 0xFFFF;
    E32(e, 0x30) = (i32)0xFFFF4000;
    E32(e, 0x38) = (i32)0xFFFFC000;
    e->gravit.rot[0] -= 0xC000;      /* 464DB3 */
    e->gravit.rot[1] -= 0x4000;

    if (g_actor_count < (i32)(sizeof(g_actor_list) / sizeof(g_actor_list[0])))
        g_actor_list[g_actor_count++] = e;

    obc_process_hierarchy(skel);                 /* process_scene_hierarchy_with_memory */
    obc_create_control_point(skel);              /* create_single_control_point */
    E32(e, 0xC04) = -1;

    /* sub_41F6BA: bone slots by node name. */
    {
        obc_node_t *stack[256];
        i32 sp = 0;
        stack[sp++] = skel;
        while (sp > 0) {
            obc_node_t *n = stack[--sp];
            i32 slot = obc_node_type(n->name);
            if (slot >= 0 && slot < ENTITY_BONE_SLOTS)
                e->ptr[(0xFC >> 2) + slot] = n;
            for (obc_node_t *c = n->child; c; c = c->next)
                if (sp < 256) stack[sp++] = c;
        }
    }
    EPTR(e, 0xF0) = EPTR(e, 0x144);              /* 464E2C: slot 18 */

    /* sub_4699D9: parent / previous-sibling links from the child chains. */
    {
        obc_node_t *stack[256];
        i32 sp = 0;
        stack[sp++] = &e->gravit;
        while (sp > 0) {
            obc_node_t *n = stack[--sp], *prev = NULL;
            for (obc_node_t *c = n->child; c; prev = c, c = c->next) {
                c->parent = n;
                c->prev   = prev;
                if (sp < 256) stack[sp++] = c;
            }
        }
    }

    if (g_ai_flag && id < 0x62) {
        memset(&e->raw.b[0xD98], 0xFF, 0x20);
        E32(e, 0xD80) = 1;
        E32(e, 0xD84) = g_ai_param[0];
        /* +0xD98.. mouth vertex slots, filled by sub_42DDED (lip-sync rest
         * positions). Not ported: the per-frame lip sync sub_42D81F only runs
         * while +0xD88 != 0, and nothing in the exe ever sets +0xD88. */
    } else {
        E32(e, 0xD80) = 0;
    }
    E32(e, 0xC64) = 0x10000;
    E32(e, 0xC68) = 0x4000;

    print("actor: created p%02d (%s)\n", num,
          num < HERO_COUNT ? "hero" : "persona");
    return e;
}

void actor_free(entity_t *e) {                        /* sub_4658D4 */
    if (!e) return;
    if (e == g_player_entity) combat_weapon_restore();   /* 0x465A05 */
    for (i32 i = 0; i < g_actor_count; i++)
        if (g_actor_list[i] == e) {
            g_actor_list[i] = g_actor_list[--g_actor_count];
            break;
        }
    for (i32 i = 0; i < PERSONA_COUNT; i++)
        if (g_persona_desc[i].entity == e) g_persona_desc[i].entity = NULL;
    lieu_zone_detach(e);
    /* A held object's nodes hang off the hand bone but belong to the object
     * slots (object_reset frees them): give them back before freeing the
     * actor's tree, or a room change frees them twice. */
    game_object_t *own = (game_object_t *)EPTR(e, 0xD64);
    weapon_detach(e, 0);
    weapon_detach(e, 1);
    object_release_carried(own);                       /* 0x465A0A: sub_476BEE */
    if (e->gravit.child) obc_free(e->gravit.child);
    if (EPTR(e, 0x88)) mat_free((mat_lib_t *)EPTR(e, 0x88));
    if (g_companion_entity == e) g_companion_entity = NULL;
    if (g_secondary_companion_entity == e) g_secondary_companion_entity = NULL;
    if (g_player_entity == e) g_player_entity = NULL;
    free(e);
}

/* =========================================================================
 * Floor height — sub_457345 @ 0x457345
 * ========================================================================= */

/* sub_458F60 @ 0x458F60 — crossing test on the X/Z polygon of a zone. */
static i32 zone_contains(i32 n, i32 x, i32 z, const i32 *v) {
    i32 crossings = 0;
    for (i32 i = 0; i < n; i++) {
        i32 x0 = v[i * 3], z0 = v[i * 3 + 2];
        i32 x1, z1;
        if (i == n - 1) { x1 = v[0];           z1 = v[2]; }
        else            { x1 = v[i * 3 + 3];   z1 = v[i * 3 + 5]; }
        if (!((z0 < z && z <= z1) || (z1 < z && z <= z0))) continue;
        if (x0 < x && x1 < x) continue;
        if (x0 >= x && x1 >= x) { crossings++; continue; }
        i32 xc = x0 + (i32)((f64)(x1 - x0) * (f64)(z - z0) / (f64)(z1 - z0));
        if (xc >= x) crossings++;
    }
    return crossings & 1;
}

i32 actor_floor_height(i32 x, i32 z, const entity_t *e) {
    return actor_floor_zone(x, z, e, NULL);
}

i32 actor_floor_zone(i32 x, i32 z, const entity_t *e, void **zone) {
    if (zone) *zone = g_world.world_controller;
    if (!g_world.world_controller) return 0;
    /* With an actor whose foot node is one of the four leg slots, zones
     * flagged 0x10 are skipped (stairs the feet should not snap onto). */
    i32 skip_10 = 0;
    if (e) {
        void *foot = EPTR(e, 0xF0);
        skip_10 = foot && (foot == EPTR(e, 0x144) || foot == EPTR(e, 0x14C) ||
                           foot == EPTR(e, 0x150) || foot == EPTR(e, 0x148));
    }
    /* render_buffer_pool @ 0x4F9160 is the "sol%02d" list (stair_zones). */
    for (i32 i = 0; i < g_world.num_stairs; i++) {
        const sol_limit_t *s = g_world.stair_zones[i];
        if (!s) continue;
        const u8 *b = (const u8 *)s;
        i32 x0 = *(const i32 *)(b + 0x1DC), x1 = *(const i32 *)(b + 0x1E8);
        i32 z0 = *(const i32 *)(b + 0x1E4), z1 = *(const i32 *)(b + 0x1F0);
        if (!(x0 < x && x < x1 && z0 < z && z < z1)) continue;
        if (skip_10 && (s->flags & 0x10)) continue;
        if (!(s->flags & 1)) continue;
        if (zone_contains(*(const i32 *)(b + 0x1D8), x, z, (const i32 *)(b + 0x14))) {
            if (zone) *zone = (void *)s;
            return *(const i32 *)(b + 0x1EC);
        }
    }
    return *(const i32 *)((const u8 *)g_world.world_controller + 0x1E0);
}

/* =========================================================================
 * Node positions — sub_463A24 @ 0x463A24
 * ========================================================================= */

void actor_node_positions(obc_node_t *root, const fmat_t *start) {
    fmat_t stack_m[16];
    obc_node_t *stack_n[16];
    i32 sp = 0;

    fmat_t cur = *start;
    fmat_rotate_translation(&cur, &cur);          /* multiply_matrices(m, m) */
    obc_node_t *n = root;
    for (;;) {
        while (n) {
            if (n->next && sp < 16) {             /* push the sibling */
                stack_n[sp] = n->next;
                stack_m[sp] = cur;
                sp++;
            }
            fmat_t rot, pos;
            fmat_rotation(&rot, n->rot[0], n->rot[1], n->rot[2]);
            fmat_position(&pos, n->pos[0], n->pos[1], n->pos[2]);
            fmat_rotate_translation(&cur, &pos);
            fmat_premul_rotation(&rot, &cur);
            cur.t[0] += pos.t[0];
            cur.t[1] += pos.t[1];
            cur.t[2] += pos.t[2];
            n->raw_88[2] = cur.t[0];              /* +0x90 */
            n->raw_88[3] = cur.t[1];              /* +0x94 */
            n->raw_88[4] = cur.t[2];              /* +0x98 */
            n = n->child;
        }
        if (sp == 0) break;
        sp--;
        n   = stack_n[sp];
        cur = stack_m[sp];
    }
}

/* =========================================================================
 * Animation lookup
 * ========================================================================= */

i32 actor_anim_state(entity_t *e, const c8 *anim) {          /* sub_41918C */
    if (strcmp(anim, "attente") == 0)
        return (e == g_player_entity) ? 0x3B : -5;
    if (strcmp(anim, "ar") == 0) return 999;
    if (anim[0] == 'g' && strncmp(anim + 3, "arb", 3) == 0) return 1000;
    const u8 *d = EDESC(e);
    if (!d) return 0;
    for (i32 i = 0; i < 16; i++)
        if (strncmp((const c8 *)d + 0x9F + i * 8, anim, 8) == 0) return -(i + 1);
    i32 n = (e == g_player_entity) ? 0x3F : 0x20;
    for (i32 i = 0; i < n; i++)
        if (strncmp((const c8 *)d + 0x11F + i * 8, anim, 8) == 0) return i + 1;
    return 0;
}

i32 actor_prepare_anim(entity_t *e, i32 state, c8 *out) {    /* 0x419307 */
    if (e == g_player_entity && E32(e, 0xD58) == 0x1A) return 0;
    const u8 *d = EDESC(e);
    if (!d) return 0;
    const u8 *src = (state < 0) ? d + 0x9F + (-state - 1) * 8
                                : d + 0x117 + state * 8;
    E32(e, 0xD58) = state;
    if (src[0] == 'x') return 0;
    memcpy(out, src, 8);
    return 1;
}

void actor_bake_root_yaw(entity_t *e) {                       /* 0x41A9ED */
    can_rec_t *r = (can_rec_t *)EPTR(e, 0xD50);
    obc_node_t *g = EROOT(e);
    if (!r || !g || !g->child || !(CAN_FLAGS(r) & 1)) return;
    obc_node_t *skel = g->child;
    if (CAN_ROOT_YAW(r)) {
        i32 cur = skel->rot[0] & 0xFFFF;
        skel->rot[0] = CAN_ROOT_YAW(r);
        g->rot[2] -= cur - CAN_ROOT_YAW(r);
        g->rot[2] &= 0xFFFF;
        skel->rot[0] &= 0xFFFF;
    } else {
        g->rot[2] -= skel->rot[0];
        skel->rot[0] = 0;
    }
}


/* sub_465B47 — time stamp of the foot-contact message for `foot`. */
static i32 anim_foot_phase(entity_t *e, const can_rec_t *r, void *foot) {
    if (!foot) return -1;
    for (i32 i = 0; i < CAN_NMES(r); i++) {
        const u8 *m = r->mes[i];
        if (!m || m[1] != 0) continue;
        i32 slot = *(const i32 *)(m + 8);
        if (slot >= 0 && slot < ENTITY_BONE_SLOTS && e->ptr[(0xFC >> 2) + slot] == foot)
            return *(const i32 *)(m + 4);
    }
    return -1;
}

/* =========================================================================
 * Matrix pose blend, CAN flag 0x800 (sub_415021 branch, play_entity_animation
 * 0x465E65). Each bone keeps, at entity +0x240 + 72 * i, the rotation of the
 * outgoing clip's pose when the clip started (identity for bone 0 and for
 * bones at rest); the blend goes from it to the new pose along the shortest
 * rotation, S * (S^T * T)^t, instead of lerping the three angles.
 * ========================================================================= */
typedef f64 m3_t[9];

/* sub_492CF0 @ 0x492CF0: rotation from three angles (radians). */
static void m3_from_angles(m3_t m, f64 a, f64 b, f64 c) {
    f64 ca = cos(a), sa = sin(a), cb = cos(b), sb = sin(b), cc = cos(c), sc = sin(c);
    m[0] = cc * cb;
    m[3] = -sc;
    m[6] = -(cc * sb);
    m[4] = cc * ca;
    m[5] = cc * sa;
    m[1] = sc * cb * ca - sb * sa;
    m[2] = sc * sa * cb + sb * ca;
    m[7] = -(sa * cb + ca * (sb * sc));
    m[8] = cb * ca - (sb * sc) * sa;
}

/* sub_492C60 @ 0x492C60: the same from BAM words (0x8000 = pi). */
static void m3_from_bam(m3_t m, u16 a, u16 b, u16 c) {
    const f64 k = 0.000030517578125 * 3.141592653589793;
    m3_from_angles(m, a * k, b * k, c * k);
}

/* sub_492BF0 @ 0x492BF0: out = b * a (row-major); out may alias. */
static void m3_mul(const f64 *a, const f64 *b, f64 *out) {
    m3_t r;
    for (i32 i = 0; i < 3; i++)
        for (i32 k = 0; k < 3; k++)
            r[3 * i + k] = b[3 * i] * a[k] + b[3 * i + 1] * a[3 + k] + b[3 * i + 2] * a[6 + k];
    memcpy(out, r, sizeof(r));
}

/* sub_492DA0 @ 0x492DA0: squared distance between two matrices. */
static f64 m3_dist(const f64 *a, const f64 *b) {
    f64 d = 0;
    for (i32 i = 0; i < 9; i++) d += (a[i] - b[i]) * (a[i] - b[i]);
    return d;
}

/* sub_492F30 @ 0x492F30: the angles of m; of the two solutions, the one
 * that rebuilds m closest. */
static void m3_angles(const f64 *m, f64 *a, f64 *b, f64 *c) {
    f64 h = sqrt(m[5] * m[5] + m[4] * m[4]);
    f64 a1, b1, c1, a2, b2, c2;
    m3_t t;
    if (fabs(h) <= 0.000001) { b1 = 0.0; a1 = atan2(-m[7], m[8]); }
    else                     { a1 = atan2(m[5], m[4]); b1 = atan2(-m[6], m[0]); }
    c1 = atan2(-m[3], h);
    m3_from_angles(t, a1, b1, c1);
    f64 d1 = m3_dist(m, t);
    if (fabs(-h) <= 0.000001) { b2 = 0.0; a2 = atan2(-m[7], m[8]); }
    else                      { a2 = atan2(m[5], m[4]); b2 = atan2(-m[6], m[0]); }
    c2 = atan2(-m[3], -h);
    m3_from_angles(t, a2, b2, c2);
    if (m3_dist(m, t) < d1) { a1 = a2; b1 = b2; c1 = c2; }
    *a = a1; *b = b1; *c = c1;
}

static f64 det2(f64 a, f64 b, f64 c, f64 d) { return a * d - c * b; }   /* sub_415C99 */

/* sub_41599C @ 0x41599C: the rotation axis of m, solving (m - I) v = 0 with
 * one component set to 1, then normalised. */
static void m3_axis(const f64 *m, f64 v[3]) {
    f64 a = m[0] - 1.0, b = m[3], c = m[6], d = m[1], e = m[4] - 1.0, f = m[7];
    f64 d1 = det2(b, e, c, f);
    v[0] = v[1] = v[2] = 0;
    if (d1 != 0.0) {
        v[0] = 1.0; v[1] = det2(-a, -d, c, f) / d1; v[2] = det2(b, e, -a, -d) / d1;
    } else {
        f64 d2 = det2(a, d, c, f);
        if (d2 != 0.0) {
            v[0] = det2(-b, -e, c, f) / d2; v[1] = 1.0; v[2] = det2(a, d, -b, -e) / d2;
        } else {
            f64 d3 = det2(a, d, b, e);
            if (d3 != 0.0) { v[0] = det2(-c, -f, b, e) / d3; v[1] = det2(a, d, -c, -f) / d3; v[2] = 1.0; }
            else v[0] = 1.0;                         /* original: left as it was */
        }
    }
    f64 n = sqrt(fabs(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
    for (i32 k = 0; k < 3; k++) v[k] /= n;
}

/* sub_41560C @ 0x41560C: out = m^t, turning by t times its angle about its
 * own axis (small rotations: t times each angle). */
static void m3_power(const f64 *m, f64 *out, f64 t) {
    f64 a, b, c;
    m3_angles(m, &a, &b, &c);
    if (sqrt(fabs(c * c + a * a + b * b)) < 0.0001) {
        m3_from_angles(out, a * t, b * t, c * t);
        return;
    }
    f64 ax[3];
    m3_axis(m, ax);
    f64 p[3];
    if (ax[0] == 0.0 && ax[1] == 0.0) { p[0] = 0.0; p[1] = ax[1]; p[2] = -ax[2]; }
    else                              { p[0] = ax[1]; p[1] = -ax[0]; p[2] = 0.0; }
    f64 n = 1.0 / sqrt(fabs(p[1] * p[1] + p[2] * p[2] + p[0] * p[0]));
    f64 F[9] = { ax[0], ax[1], ax[2], n * p[0], p[1] * n, p[2] * n, 0, 0, 0 };
    F[6] = F[5] * ax[1] - F[4] * ax[2];
    F[7] = ax[2] * F[3] - F[5] * ax[0];
    F[8] = F[4] * ax[0] - ax[1] * F[3];
    f64 Ft[9] = { F[0], F[3], F[6], F[1], F[4], F[7], F[2], F[5], F[8] };   /* sub_492AC0 */
    m3_t k;
    m3_mul(Ft, m, k);                                 /* m * F^T */
    m3_mul(k, F, k);                                  /* F * m * F^T */
    m3_angles(k, &a, &b, &c);
    m3_from_angles(out, a * t, b, c);
    m3_mul(F, out, out);                              /* out * F */
    m3_mul(out, Ft, out);                             /* F^T * out * F */
}

/* sub_41553F @ 0x41553F: S * (S^T * T)^t. */
static void m3_blend(const f64 *S, const f64 *T, f64 *out, f64 t) {
    f64 St[9] = { S[0], S[3], S[6], S[1], S[4], S[7], S[2], S[5], S[8] };
    m3_mul(T, St, out);                               /* S^T * T */
    m3_power(out, out, t);
    m3_mul(out, S, out);                              /* S * out */
}

/* sub_492EB0 @ 0x492EB0: angles back to BAM words. */
static void m3_to_bam(const f64 *m, i32 *a, i32 *b, i32 *c) {
    f64 x, y, z;
    m3_angles(m, &x, &y, &z);
    *a = (u16)(i64)(x * 32768.0 * 0.3183098861837907);
    *b = (u16)(i64)(y * 32768.0 * 0.3183098861837907);
    *c = (u16)(i64)(z * 32768.0 * 0.3183098861837907);
}

#define BLEND_M3(e, i) ((f64 *)&(e)->raw.b[0x240 + 72 * (i)])

/* sub_418CC2 @ 0x418CC2 — load every clip named in the descriptor (desc
 * +0x11F, 8-byte names; 0x3F for the heroes, 0x20 for the others; 'x' marks
 * an empty entry) so the room does not stall on first use. */
void actor_preload_clips(entity_t *e) {
    if (!e || !EDESC(e)) return;
    i32 n = (i32)E32(e, 0xB0) < 4 ? 0x3F : 0x20;
    for (i32 i = 0; i < n; i++) {
        const u8 *nm = EDESC(e) + 0x11F + i * 8;
        if (nm[0] == 'x') continue;
        c8 clip[16] = {0};
        memcpy(clip, nm, 8);
        can_get_anim(clip);
    }
}

/* sub_443720 @ 0x443720 — pick the hero clip variant in place. A generic
 * "gHHkkkNN" name (hero HH 0..3, kind kkk, number NN) is renumbered for the
 * held weapon (desc+0x97 flags in OBJETS.CTX), the dark weapons 0x17, 0x20
 * and 0x23 (dword_505DDC) and normal mode (special_mode_active == 0), then
 * rebuilt for the hero being played. An 's' prefix (sound-synced clip) is
 * kept. "sar..." and "ar..." names pass through. */
void actor_clip_variant(c8 *name) {
    if (!name || !strncasecmp(name, "sar", 3) || !strncasecmp(name, "ar", 2)) return;
    const u8 *d = g_player_entity ? EDESC(g_player_entity) : NULL;
    i32 wt = d ? d[0x97] : 0;                                  /* var_4 */
    u8 fl = (wt > 0 && wt < 100) ? objets_flags(wt) : 0;
    c8 b[32];
    snprintf(b, sizeof(b), "%s", name[0] == 's' ? name + 1 : name);
    if (!isdigit((u8)b[1]) || !isdigit((u8)b[2])) {
        print("Erreur!(et oui)numero de perso inconnu!%s >\n", b);
        return;
    }
    i32 hero = atoi(b + 1);                                    /* var_20 */
    i32 resound = 0;                                           /* var_C */
    if (hero >= 0 && hero <= 3 && name[0] == 's' && name[1] == 'g') {
        static const c8 *const kinds[] = { "dia", "ouv", "pre", "att", "con",
                                           "sav", "man", "str", "stc", "ecr" };
        for (u32 k = 0; k < sizeof(kinds) / sizeof(kinds[0]); k++)
            if (!strncmp(name + 4, kinds[k], 3)) {
                resound = 1;
                memmove(name, name + 1, strlen(name));
                break;
            }
    }
    if (hero < 0 || hero > 3 || name[0] != 'g') return;
    i32 n = atoi(name + 6);                                    /* var_8 */
    i32 w5 = *lieu_state_slot(0x19C);                          /* dword_505DDC */
    i32 dark = (w5 == 0x17 || w5 == 0x20 || w5 == 0x23);
    i32 normal = !g_special_mode_active;
    const c8 *kind = NULL;                                     /* var_24 */
    const c8 *k3 = name + 3;
    if (!strncmp(k3, "dia", 3) && n >= 1 && n <= 8) {
        if (fl & 2) n += 8;
        if (dark) n += 8;
        if (normal) n += 0x18;
        kind = "dia";
    }
    if (!strncmp(k3, "ouv", 3) && (n == 1 || (n >= 4 && n <= 16))) {
        if (n != 10 && n != 11 && n != 14 && n != 15 && dark) n += 0x14;
        if (normal) n += 0x28;
        kind = "ouv";
    }
    if (!strncmp(k3, "pre", 3)) {
        if (n >= 0 && n <= 9) {
            if (dark) n += 10;
            if (normal) n += 0x14;
            kind = "pre";
        }
        if (n >= 0x50 && n <= 0x53) {                          /* 0x443C2D */
            if (n == 0x53 && actor_hero_id() > 1 && dark) n = normal ? 0x59 : 0x58;
            else if (normal) n += 4;
            kind = "pre";
        }
    }
    if (!strncmp(k3, "att", 3) && n == 1) {
        if (fl & 2) n += 2;
        if (dark) n += 2;
        if (normal) n++;
        kind = "att";
    }
    if (!strncmp(k3, "con", 3) && n == 1) {
        if (fl & 2) n++;
        if (dark) n++;
        kind = "con";
    }
    if (!strncmp(k3, "sav", 3) && n == 1) {
        if (dark) n++;
        if (normal) n += 2;
        kind = "sav";
    }
    if (!strncmp(k3, "man", 3) && n == 1) {
        if (normal) n++;
        kind = "man";
    }
    if (!strncmp(k3, "str", 3) && n >= 1 && n <= 2) {
        if (fl & 2) n += 2;
        if (dark) n += 2;
        if (normal) n += 10;
        kind = "str";
    }
    if (!strncmp(k3, "stc", 3) && n >= 1 && n <= 2) {
        if (fl & 0x04) n += 2;                                 /* is_character_type_a */
        if (fl & 0x08) n += 4;                                 /* is_character_type_b */
        if (fl & 0x90) n += 6;                                 /* type_c (0x10) or 0x80 */
        if (fl & 0x40) n += 8;
        if (fl & 0x20) n += 10;
        kind = "stc";
    }
    if (!strncmp(k3, "ecr", 3) && n == 1) {
        if (dark) n++;
        kind = "ecr";
    }
    if (kind) snprintf(name, 16, "g%02d%s%02d", actor_hero_id(), kind, n);
    if (resound) {
        memmove(name + 1, name, strlen(name) + 1);
        name[0] = 's';
    }
}


i32 actor_play_anim(entity_t *e, can_rec_t *rec, i32 keep_phase) { /* 0x465BDF */
    if (!e || !rec) return 0;
    const u8 *d = EDESC(e);
    if (e == g_player_entity && d && *(const i32 *)(d + 0x84) <= 0 && E32(e, 0xD58) != 0x1A)
        return 0;
    if (E32(e, 0xD58) == 0x1A && actor_anim_state(e, (const c8 *)rec->hdr) != 0x1A)
        return 0;
    if (E32(e, 0xD0C)) keep_phase = 0;
    /* 465C9D..465D4A: the player's strike state while in combat.
     * is_creature_special_level_type (attacking: 7..12, 14, 29, 60) ->
     * 2 for the 29/60 strikes, 1 for the others; 0 when not attacking.
     * dword_505D4C (= state 62) is written here and never read. */
    if (e == g_player_entity && E32(e, 0xD60)) {
        i32 s = E32(e, 0xD04);
        if ((s >= 7 && s <= 12) || s == 14 || s == 29 || s == 60)
            g_player_strike = (s == 29 || s == 60) ? 2 : 1;
        else
            g_player_strike = 0;
    }

    E32(e, 0xC48) = 0;
    snprintf(ESTR(e, 0xC4), 14, "%.8s", (const c8 *)rec->hdr);
    E32(e, 0xC40) = 0;
    if (CAN_FLAGS(rec) & 0x20) {
        E32(e, 0xE88) = EROOT(e)->pos[0];
        E32(e, 0xE90) = EROOT(e)->pos[2];
    }
    E32(e, 0xD3C)++;

    i32 phase = -1;
    can_rec_t *cur = (can_rec_t *)EPTR(e, 0xD50);
    if (cur) {
        if (CAN_FLAGS(rec) & 0x800) {
            /* 0x465E65: the outgoing clip's pose now, as per-bone start
             * matrices for the matrix blend (bone 0 and bones at rest:
             * identity, +0xBD0 flag 0). */
            static i16 snap[103];
            memset(snap, 0, sizeof(snap));
            anim_sample(cur, snap, E32(e, 0xC40));
            for (i32 i = 0; i < 34; i++) {
                const i16 *a = &snap[i * 3 + 1];
                if (i && (a[0] || a[1] || a[2])) {
                    E8(e, 0xBD0 + i) = 1;
                    m3_from_bam(BLEND_M3(e, i), (u16)a[0], (u16)a[1], (u16)a[2]);
                } else {
                    E8(e, 0xBD0 + i) = 0;
                    f64 *m = BLEND_M3(e, i);
                    memset(m, 0, 72);
                    m[0] = m[4] = m[8] = 1.0;
                }
            }
        }
        E32(e, 0xD4C) = (CAN_FLAGS(cur) & 0x1000) ? (CAN_BLEND(cur) >> 16) : 0;
        if ((CAN_FLAGS(cur) & 0x80) && 0 /* is_master_eligible_creature */) {
            E32(e, 0xC6C) = 1;
            E32(e, 0xC70) = (i32)now_ms();
        } else if ((i32)now_ms() - E32(e, 0xC70) > 500) {
            E32(e, 0xC6C) = 0;
        }
        if (keep_phase && !E32(e, 0xC6C)) {
            void *foot = EPTR(e, 0xF0);
            if (E32(e, 0xB0) != 0x40) {
                if (EPTR(e, 0x144) == foot) foot = EPTR(e, 0x14C);
                if (EPTR(e, 0x148) == foot) foot = EPTR(e, 0x150);
                phase = anim_foot_phase(e, rec, foot);
                if (phase == -1) keep_phase = 0;
            } else {
                keep_phase = 0;
            }
        }
    } else {
        keep_phase = 0;
    }

    for (i32 o = 0xC80; o <= 0xCA8; o += 4) E32(e, o) = 0;
    EPTR(e, 0xD50) = rec;

    i32 t = (i32)now_ms();
    if (!keep_phase) {
        E32(e, 0xC28) = t;
        E32(e, 0xC2C) = t;
        E32(e, 0xC34) = t;
    } else {
        i32 back = (i32)((f64)t - (f64)phase / g_anim_divisor);
        E32(e, 0xC28) = back;
        E32(e, 0xC2C) = t;
        E32(e, 0xC34) = back;
    }
    E32(e, 0xD54) = 0;

    /* Root yaw of the first keyframe (466350..4663C2). */
    i32 yaw0 = rec->frame[0] ? rec->frame[0][1] : 0;
    obc_node_t *g = EROOT(e);
    if (g && g->child) {
        if ((CAN_FLAGS(rec) & 1) && CAN_ROOT_YAW(rec) == 0) g->rot[2] += yaw0;
        g->child->rot[0] = yaw0;
    }
    E32(e, 0xCE8) = 0;
    return 1;
}

i32 actor_play_state(entity_t *e, i32 st) {
    c8 name[16] = {0};
    actor_bake_root_yaw(e);
    if (!actor_prepare_anim(e, st, name)) return 0;
    return actor_play_anim(e, can_get_anim(name), 0);
}

i32 actor_play_named(entity_t *e, const c8 *anim) {
    if (!e || !anim) return 0;
    c8 name[16];
    snprintf(name, sizeof(name), "%s", anim);
    for (c8 *p = name; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    actor_bake_root_yaw(e);
    i32 ok = actor_play_anim(e, can_get_anim(name), 0);
    E32(e, 0xD58) = actor_anim_state(e, name);
    return ok;
}

i32 actor_anim_time(const entity_t *e) {
    return (i32)((f64)((i32)now_ms() - E32(e, 0xC28)) * g_anim_divisor);
}

i32 actor_anim_done(entity_t *e) {                            /* 0x418D7F */
    if (!e) return 1;
    if (lieu_loading()) return 1;                             /* dword_4B52DC == -1 */
    can_rec_t *r = (can_rec_t *)EPTR(e, 0xD50);
    if (!r) return 1;
    if (E32(e, 0xC48))
        return E32(e, 0xC48) <= actor_anim_time(e);
    if (CAN_FLAGS(r) & 0x200)
        return CAN_DURATION(r) - 1 == E32(e, 0xC40);
    return CAN_DURATION(r) <= actor_anim_time(e);
}

/* =========================================================================
 * Sampling — sub_414B8C, sub_414E66 (easing), sub_414C8A (lerp)
 * ========================================================================= */

static i32 anim_ease(i32 frac, i32 ease_in, i32 ease_out) {   /* 0x414E66 */
    i32 a = ease_in * 2;
    i32 b = ease_out * 2 + 0x200;
    i32 c = 0x400 - b;
    b -= a;
    i32 f = frac << 5;
    i32 s = 0x2000 - (cosine_table[((u32)(f + 8) >> 4) & 0xFFF] / 2);
    if (f < 0x4000) {
        i32 w = cosine_table[((u32)(f - 0x3FF8) >> 4) & 0xFFF];
        return (s * b + w * a + 0x2000) >> 14;
    }
    i32 w = 0x4000 - cosine_table[((u32)(f - 0x3FF8) >> 4) & 0xFFF];
    return ((s * b + c * w + 0x2000) >> 14) + a;
}

void anim_sample(const can_rec_t *r, i16 *pose, i32 t) {      /* 0x414B8C */
    for (i32 i = 0; i < CAN_NFRAMES(r) - 1; i++) {
        i32 t0 = CAN_TIME(r, i), t1 = CAN_TIME(r, i + 1);
        if (t0 > t || t1 < t) continue;
        i32 frac = ((t - t0) << 10) / (t1 - t0 ? t1 - t0 : 1);
        frac = anim_ease(frac, CAN_EASE_IN(r, i), CAN_EASE_OUT(r, i));
        const i16 *a = r->frame[i], *b = r->frame[i + 1];
        if (!a || !b) return;
        for (i32 j = 0; j < 34; j++)                          /* 0x414C8A */
            for (i32 k = 1; k <= 3; k++) {
                i32 d = (i16)(b[j * 3 + k] - a[j * 3 + k]);
                pose[j * 3 + k] = (i16)(((d * frac) >> 10) + a[j * 3 + k]);
            }
        return;
    }
}

void actor_set_pose(entity_t *e, const i16 *pose) {           /* 0x414DDE */
    for (i32 j = 0; j < 34; j++) {
        obc_node_t *n = EBONE(e, j);
        if (!n) continue;
        n->rot[0] = pose[j * 3 + 1];
        n->rot[1] = pose[j * 3 + 2];
        n->rot[2] = pose[j * 3 + 3];
    }
}

void actor_blend_pose(entity_t *e, const i16 *pose, i32 t) {  /* 0x415021 */
    can_rec_t *r = (can_rec_t *)EPTR(e, 0xD50);
    i32 dur;
    if (E32(e, 0xD4C))
        dur = (i32)((f64)E32(e, 0xD4C) * 0.48 / g_anim_divisor);
    else if (r && (CAN_FLAGS(r) & 0x100))
        dur = (i32)((f64)(CAN_BLEND(r) & 0xFFFF) * 0.48 / g_anim_divisor);
    else
        dur = (i32)(168.0 / g_anim_divisor);

    if (dur <= t) {
        actor_set_pose(e, pose);
        return;
    }
    i32 w = (t << 10) / (dur ? dur : 1), iw = 0x400 - w;
    if (r && (CAN_FLAGS(r) & 0x800)) {
        EF32(e, 0xBF4) = (f32)((f64)w / 1024.0);
        for (i32 j = 0; j < 34; j++) {
            obc_node_t *n = EBONE(e, j);
            if (!n) continue;
            m3_t T, out;
            m3_from_bam(T, (u16)pose[j * 3 + 1], (u16)pose[j * 3 + 2], (u16)pose[j * 3 + 3]);
            m3_blend(BLEND_M3(e, j), T, out, EF32(e, 0xBF4));
            m3_to_bam(out, &n->rot[0], &n->rot[1], &n->rot[2]);
        }
        return;
    }
    for (i32 j = 0; j < 34; j++) {
        obc_node_t *n = EBONE(e, j);
        if (!n) continue;
        for (i32 k = 0; k < 3; k++) {
            i32 p = pose[j * 3 + 1 + k];
            i32 diff = n->rot[k] - p;
            if (diff < 0) diff = -diff;
            if (diff < 0x8000) n->rot[k] = (p * w + n->rot[k] * iw) / 1024;
        }
    }
}

/* =========================================================================
 * Timing — sub_461468 @ 0x4614B5..0x4617EE, update_entity_animation_timings
 * ========================================================================= */

/* The actors in the order 00406B51 / 00406C30 list them: companion,
 * secondary companion, player, missing ones skipped. */
static i32 detail_list(entity_t *v[3]) {
    i32 n = 0;
    if (g_companion_entity)           v[n++] = g_companion_entity;
    if (g_secondary_companion_entity) v[n++] = g_secondary_companion_entity;
    if (g_player_entity)              v[n++] = g_player_entity;
    return n;
}

/* 00406B51 (IDA: synchronize_entity_combat_modes) — lower the shadow level
 * +0x94 of the first actor that is at the player's level, if that is >= 2. */
static void detail_down(void) {
    entity_t *v[3];
    i32 n = detail_list(v);
    if (n == 0 || v[n - 1] != g_player_entity) return;
    i32 lv = E32(v[n - 1], 0x94);
    if (lv < 2) return;
    for (i32 i = 0; i < n; i++)
        if (E32(v[i], 0x94) == lv) { E32(v[i], 0x94)--; return; }
}

/* 00406C30 (IDA: synchronize_entity_combat_modes_up) — raise the last actor
 * that is at the first actor's level, unless that level is already 3. */
static void detail_up(void) {
    entity_t *v[3];
    i32 n = detail_list(v);
    if (n == 0 || v[n - 1] != g_player_entity) return;
    i32 lv = E32(v[0], 0x94);
    if (lv == 3) return;
    for (i32 i = n - 1; i >= 0; i--)
        if (E32(v[i], 0x94) == lv) { E32(v[i], 0x94)++; return; }
}

void actor_update_timing(u32 now) {
    static i32 frames = 0;
    static u32 window = 0;
    static f64 target = 0.48;                                 /* dbl_4B72A0 */
    if (window == 0) window = now;
    if (++frames == 10) {
        frames = 0;
        f64 dt = (f64)(now - window);
        window = now;
        f64 fps = dt > 0 ? 10000.0 / dt : 100.0;
        if (fps < 17.0) detail_down();                        /* 0x461516 */
        if (fps > 30.0) detail_up();                          /* 0x46152F */
        if (fps >= 15.0) target = 0.48;
        if (fps <= 10.0) target = 0.24;
        if (fps > 10.0 && fps < 15.0) target = (fps - 10.0) * 0.24 / 5.0 + 0.24;
        if (scene_render_mode() == 1) target = 0.24;          /* underwater: half speed */
    }
    f64 diff = target - g_anim_divisor;
    if (diff < 0) diff = -diff;
    if (diff <= 0.04) return;

    entity_t *list[3] = { g_companion_entity, g_secondary_companion_entity, g_player_entity };
    for (i32 i = 0; i < 3; i++) {
        entity_t *e = list[i];
        if (!e) continue;
        static const i32 clocks[3] = { 0xC28, 0xC34, 0xC2C };
        for (i32 k = 0; k < 3; k++) {
            f64 el = (f64)((i32)now - E32(e, clocks[k]));
            E32(e, clocks[k]) = (i32)((f64)now - el * g_anim_divisor / target);
        }
    }
    g_anim_divisor = target;
}

/* =========================================================================
 * Placement — sub_463C2E, sub_463FB5, sub_4640BC
 * ========================================================================= */

/* Camera matrix the node positions are taken in (parameter_table). The port
 * keeps the scene camera in scene.c; placement only needs heights, so an
 * identity start gives world-space node positions directly. */
static void identity_fmat(fmat_t *m) {
    memset(m, 0, sizeof(*m));
    m->m[0] = m->m[4] = m->m[8] = 0x4000;
}

/* sub_46399F — the node named by the clip's first type-0 message. */
static obc_node_t *actor_foot_node(entity_t *e) {
    can_rec_t *r = (can_rec_t *)EPTR(e, 0xD50);
    if (!r) return NULL;
    for (i32 i = 0; i < CAN_NMES(r); i++) {
        const u8 *m = r->mes[i];
        if (m && m[1] == 0) {
            i32 slot = *(const i32 *)(m + 8);
            return (slot >= 0 && slot < ENTITY_BONE_SLOTS) ? EBONE(e, slot) : NULL;
        }
    }
    return NULL;
}

void actor_place(entity_t *e, i32 x, i32 z, i32 facing, const c8 *anim) {
    obc_node_t *g = EROOT(e);
    g->pos[0] = x;
    g->pos[2] = z;
    E32(e, 0x8C) = actor_floor_height(x, z, NULL);
    g->rot[2] = facing;

    i32 st = E32(e, 0xD04);
    if (st != 0x18 && st != 0x1B && st != 0x1C && st != 0x1A) {
        E32(e, 0xD08) = 0;
        E32(e, 0xD04) = 0;
    }
    if (E32(e, 0xD04) == 0) {
        c8 name[16] = {0};
        snprintf(name, sizeof(name), "%s", anim ? anim : "");
        E32(e, 0xD58) = actor_anim_state(e, name);
        if (E32(e, 0xD58) == 999) {
            memset(name, 0, sizeof(name));
            if (E32(e, 0xD60))
                actor_prepare_anim(e, 5, name);
            else if (e != g_player_entity)
                actor_prepare_anim(e, -5, name);
            else
                actor_prepare_anim(e, 0x3B, name);
            E32(e, 0xD58) = actor_anim_state(e, name);
        } else {
            E32(e, 0xCF0) = 0;
        }
        actor_play_anim(e, can_get_anim(name), 0);
        E32(e, 0xD58) = actor_anim_state(e, name);
    }

    can_rec_t *r = (can_rec_t *)EPTR(e, 0xD50);
    if (r) {
        /* 463E17: 'e' messages re-parent one bone under another. */
        const u8 *d = EDESC(e);
        if (d && d[0x99]) {
            for (i32 i = 0; i < CAN_NMES(r); i++) {
                const u8 *m = r->mes[i];
                if (!m || m[1] != 'e') continue;
                i32 p = *(const i32 *)(m + 8);
                i32 a = p & 0xFF, b = (p & ~0xFF) >> 8;
                if (a >= ENTITY_BONE_SLOTS || b >= ENTITY_BONE_SLOTS) continue;
                obc_node_t *na = EBONE(e, a), *nb = EBONE(e, b);
                if (na && nb && na->parent) {
                    na->parent->child = NULL;
                    na->parent = nb;
                    nb->child  = na;
                }
            }
        }
        i32 last = CAN_NFRAMES(r) - 1;
        const i16 *kf = (E32(e, 0x70) == 2 && last >= 0) ? r->frame[last] : r->frame[0];
        if (kf) actor_set_pose(e, kf);
        EPTR(e, 0xF0) = actor_foot_node(e);
    }

    fmat_t cam;
    identity_fmat(&cam);
    actor_node_positions(g, &cam);
    obc_node_t *foot = (obc_node_t *)EPTR(e, 0xF0);
    if (foot)
        g->pos[1] += E32(e, 0x8C) - foot->raw_88[3];
    else
        g->pos[1] = E32(e, 0x8C) + 60000;
    if (getenv("DKE_ACTORDBG"))
        print("actor: place p%02d at (%d,%d,%d) floor=%d foot=%s footY=%d facing=%d anim=%s\n",
              E32(e, 0xB0), g->pos[0], g->pos[1], g->pos[2], E32(e, 0x8C),
              foot ? foot->name : "-", foot ? foot->raw_88[3] : 0, facing,
              ESTR(e, 0xC4));
}

static void actor_place_ex(i32 id, entity_t *e, i32 x, i32 z, i32 facing,
                           const c8 *anim, i32 zone, i32 radius) {   /* sub_463FB5 */
    E32(e, 0xB0) = id < 0 ? -id : id;
    snprintf(ESTR(e, 0xC4), 14, "%s", anim ? anim : "");
    actor_place(e, x, z, facing, anim);
    if (radius != -1 && zone != -1) {
        i32 half = radius / 2;
        lieu_zone_attach(zone, e, half ? half * 600 : 150000, radius & 1);
    }
}

static void actor_place_ex(i32 id, entity_t *e, i32 x, i32 z, i32 facing,
                           const c8 *anim, i32 zone, i32 radius);

/* sub_465278 @ 0x465278: replace the player with hero `id` (0..3), e.g.
 * Arkhan putting his uniform on (P00 -> P01). The new actor takes the old
 * one's spot, heading, combat stance and a few bookkeeping fields. */
void actor_hero_swap(i32 id) {
    entity_t *old = g_player_entity;
    if (id < 0 || id > 0x62 || !old || !EROOT(old)) return;
    entity_t keep = *old;                                   /* rep movsd 0x3A8 */
    i32 px = EROOT(old)->pos[0], py = EROOT(old)->pos[1], pz = EROOT(old)->pos[2];
    i32 head = EROOT(old)->rot[2];
    lieu_set_death_state(id);                               /* game_state = game_death_state */
    lieu_zone_detach(old);
    g_player_entity = NULL;
    actor_free(old);                                        /* sub_4658D4 */
    entity_t *e = actor_create(id);                         /* sub_46493B */
    if (!e) { print("actor: hero swap to %d failed\n", id); return; }
    g_player_entity = e;
    /* sub_464F6D (0x465278+): the player's nav workspace, byte_4F60E0. Without it a scripted
     * walk (JOINDRE) that needs a detour finds no waypoint and the hero walks on the spot. */
    EPTR(e, 0xCD8) = &g_nav_workspace[0];
    actor_place_ex(id, e, px, pz, head, "ar", -1, -1);      /* sub_463FB5 */
    EROOT(e)->pos[0] = px; EROOT(e)->pos[1] = py; EROOT(e)->pos[2] = pz;
    for (i32 k = 0; k < 4; k++) E32(e, k * 4) = E32(&keep, 0x10 + k * 4);
    for (i32 k = 0; k < 4; k++) E32(e, 0x78 + k * 4) = E32(&keep, 0x78 + k * 4);
    E32(e, 0x64) = E32(&keep, 0x64);
    E32(e, 0x70) = E32(&keep, 0x70);
    E32(e, 0x74) = E32(&keep, 0x74);
    E32(e, 0x90) = E32(&keep, 0x90);
    E32(e, 0x94) = E32(&keep, 0x94);
    E32(e, 0xD60) = E32(&keep, 0xD60);
    E32(e, 0xCF0) = 1;
    print("actor: hero swap -> P%02d\n", id);
}

entity_t *actor_pos_perso(i32 id, i32 x, i32 z, i32 facing, i32 vie,
                          const c8 *anim, i32 zone, i32 radius) {    /* sub_4640BC */
    entity_t *e = NULL;
    /* 0x4640E9..0x464250: 0x62 / 0x63 turn the player into another body
     * on the spot (P98 / P99, the SOB86 transformation), 0x64..0x67 bring
     * back hero 0..3. The new actor keeps the old one's x / z, takes
     * `facing` and the "g01arr01" stance, counts as hero 2 (+0xB0) and
     * re-holds the equipped object (sub_426D2C). */
    if (id >= 0x62 && id <= 0x67) {
        entity_t *old = g_player_entity;
        if (!old || !EROOT(old)) return NULL;
        i32 px = EROOT(old)->pos[0], pz = EROOT(old)->pos[2];
        g_player_entity = NULL;
        actor_free(old);                                   /* sub_4663E3 + sub_4658D4 */
        e = actor_create(id >= 0x64 ? id - 0x64 : id);     /* sub_46493B */
        if (!e) { print("actor: PosPerso %d: no actor\n", id); return NULL; }
        g_player_entity = e;
        actor_place_ex(2, e, px, pz, facing, "g01arr01", -1, -1);   /* sub_463FB5 */
        inv_rehold();                                      /* sub_426D2C */
        if (id <= 0x63) E32(e, 0xC78) = 1;
        EPTR(e, 0xCD8) = &g_nav_workspace[0];              /* byte_4F60E0 */
        print("actor: PosPerso body swap -> %d\n", id);
        return e;
    }

    switch (vie) {
    case 0: case 1: case 2:
        if (id >= 0 && id < HERO_COUNT) {
            /* 0x4643A0: another hero, or vie 0 (reload), rebuilds the player
             * (sub_465278); vie 0 then counts as 1. */
            if (id != g_hero_id || vie == 0) actor_hero_swap(id);
            if (vie == 0) vie = 1;
            e = g_player_entity;
            if (e) E32(e, 0xC78) = 0;
        } else {
            e = (id < 0) ? NULL : actor_find(id < 0 ? -id : id);
            if (!e) {
                if (g_companion_entity && g_secondary_companion_entity) {
                    print("actor: PosPerso %d : too enemies loaded !\n", id);
                    return NULL;
                }
                entity_t **slot = !g_companion_entity ? &g_companion_entity
                                                      : &g_secondary_companion_entity;
                e = actor_create(id < 0 ? -id : id);
                if (!e) return NULL;
                *slot = e;
                E32(e, 0x14) = 1000; E32(e, 0x10) = 1000;
                E32(e, 0x1C) = -1;   E32(e, 0x18) = -1;
                E32(e, 0x04) = 1000; E32(e, 0x00) = 1000;
                E32(e, 0x0C) = -1;   E32(e, 0x08) = -1;
                E32(e, 0xD7C) = id < 0 ? -id : id;
                if (id >= 0 && vie == 2 && EDESC(e)) {
                    EDESC(e)[0x99] = 0x1B;
                    EDESC(e)[0x96] = 1;
                }
                EPTR(e, 0xCD8) = &g_nav_workspace[(slot == &g_companion_entity ? 1 : 2) * 0x1000];
                if (id >= 0 && id < PERSONA_COUNT) {
                    g_persona_desc[id].entity = e;
                    g_persona_desc[id].raw[0x95] = 1;
                }
                if (id >= 0) weapon_persona_init(e);           /* sub_464F6D */
                if (vie == 2) E32(e, 0x70) = 2;
            }
        }
        if (!e) return NULL;
        lieu_set_persona_vie(id, vie);
        actor_place_ex(id, e, x, z, facing, anim, zone, radius);
        if (vie == 2 && radius != -1) {
            E32(e, 0x70) = 0;
            if (EDESC(e)) EDESC(e)[0x96] = 1;
            /* 0x464312: render_entity_with_ui(e, 0) bakes the corpse (the port
             * draws it as an actor); create_model_render_data makes it floor. */
            combat_corpse_floor(e);
        }
        break;
    case 4:
        if (id < HERO_COUNT) {
            print("actor: POSPERSO %d ne doit pas avoir la vie a 4\n", id);
            return NULL;
        }
        e = actor_find(id);
        if (!e) return NULL;
        lieu_zone_detach(e);
        g_persona_desc[id].entity = NULL;
        g_persona_desc[id].raw[0x95] = 0;
        if (g_companion_entity == e) g_companion_entity = NULL;
        if (g_secondary_companion_entity == e) g_secondary_companion_entity = NULL;
        actor_free(e);
        return NULL;
    default:
        break;
    }
    /* 0x4648A8: room 61 hands the hero OB26A and warms the actor's clips. */
    if (state && state->current_level_id == 0x3D) {
        if (id == 1) inv_use_by_name("OB26A", 1);
        actor_preload_clips(e);
    }
    return e;
}

/* --- mesh scaling: sub_433490 / sub_433610 (DIVERS 38 / 37) ----------
 * Scales this actor's own tree in place (permanent, cumulative); the
 * atom render caches are dropped so the next draw rebuilds them. */
f64 g_character_scale_factor = 1.0;            /* character_scale_factor */

static void atom_invalidate_render(atm_atom_t *a) {
    if (a->render) {
        if (atm_render_free) atm_render_free(a->render);
        a->render = NULL;
    }
}

static void atom_scale_verts(atm_atom_t *a, f64 s) {
    /* a->raw_18 = (i32)((f64)(u32)a->raw_18 * s);  -- +0x18, add the field if wanted */
    for (i32 i = 0; i < a->vert_count; i++) {
        i32 *v = a->verts + (size_t)i * ATM_VERT_STRIDE;
        v[ATM_VERT_X] = (i32)((f64)v[ATM_VERT_X] * s);
        v[ATM_VERT_Y] = (i32)((f64)v[ATM_VERT_Y] * s);
        v[ATM_VERT_Z] = (i32)((f64)v[ATM_VERT_Z] * s);
    }
    atom_invalidate_render(a);
}

/* sub_433490 @ 0x433490 (ecx = entity, edx = bone, stack: double s, int mode) */
void actor_scale_bone(entity_t *e, i32 bone, f64 s, i32 mode) {
    if (!e || bone < 0 || bone >= ENTITY_BONE_SLOTS) return;   /* original: no bound */
    obc_node_t *n = EBONE(e, bone);
    if (!n) return;
    if (!(mode & 2)) {
        n->pos[0] = (i32)((f64)n->pos[0] * s);
        n->pos[1] = (i32)((f64)n->pos[1] * s);
        n->pos[2] = (i32)((f64)n->pos[2] * s);
    }
    if (n->atom[0]) {
        n->raw_14 = (i32)((f64)(u32)n->raw_14 * s);
        atom_scale_verts(n->atom[0], s);
    }
    if (n->atom[1]) atom_scale_verts(n->atom[1], s);
    if ((mode & 1) && n->child) {
        obc_node_t *c = n->child;
        c->pos[0] = (i32)((f64)c->pos[0] * s);
        c->pos[1] = (i32)((f64)c->pos[1] * s);
        c->pos[2] = (i32)((f64)c->pos[2] * s);
    }
}

/* sub_433610 @ 0x433610: bones 1..0x21 except 0x1F (arme) / 0x20 (armea),
 * mode 0. Slot 0 (tree) is skipped, so the root offset to gravit is not
 * scaled. */
void actor_scale_body(entity_t *e, f64 s) {
    if (!e) return;
    g_character_scale_factor *= s;
    for (i32 i = 0; i < 0x22; i++) {
        if (i == 0 || i == 0x1F || i == 0x20 || i == 0x22) continue;
        if (EBONE(e, i)) actor_scale_bone(e, i, s, 0);
    }
}


/* game_init_46BEEB @ 0x46C49B creates the player again after the records
 * are rebuilt (player_entity = sub_46493B(dword_4B70E8)), which reads the
 * hero's record back from PERSOS. The port keeps the player entity, so a
 * new game reloads the record of the first hero into it instead. */
void actor_hero_desc_restore(i32 hero) {
    entity_t *e = g_player_entity;
    if (!e) return;
    c8 name[16];
    snprintf(name, sizeof(name), "p%02d", hero);
    g_hero_id = hero;
    EPTR(e, 0xAC) = g_hero_desc[0];
    actor_desc_load(name, hero, 0, e);
}

/* sub_462BCC: reload the hero's move set for the held weapon's class. */
i32 actor_desc_reload(entity_t *e, i32 weapon) {
    c8 name[16];
    i32 hero = actor_hero_id();
    snprintf(name, sizeof(name), "P%02d", hero);
    return actor_desc_load(name, hero, weapon, e);
}

/* sub_46E4A8 (room release): the two companion slots are emptied; the
 * next room's script places its own cast. */
void actor_release_companions(void) {
    entity_t **slots[2] = { &g_companion_entity, &g_secondary_companion_entity };
    for (i32 i = 0; i < 2; i++) {
        entity_t *e = *slots[i];
        if (!e) continue;
        i32 id = E32(e, 0xB0);
        lieu_zone_detach(e);
        if (id >= 0 && id < PERSONA_COUNT) {
            g_persona_desc[id].entity = NULL;
            g_persona_desc[id].raw[0x95] = 0;
        }
        *slots[i] = NULL;
        actor_free(e);
    }
    /* The hero outlives the room, but his floor zone (+0xA8) points into the
     * world data the caller frees right after this; the next frame's
     * actor_update would read freed memory. */
    if (g_player_entity) EPTR(g_player_entity, 0xA8) = NULL;
}
