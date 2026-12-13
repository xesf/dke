/*
 * player.c — the player's actor at game start.
 *
 *   player_entity_init           game_init @ 0x46C49B: player_entity = sub_46493B(..)
 *   player_entity_init_secondary sub_464F6D @ 0x464F6D: nav workspace, the
 *                                descriptor's weapon in hand, sub_471B80
 *   entity_register_bones        sub_41F6BA @ 0x41F6BA
 *   player_input_update          the scene's keyboard / mouse snapshot
 *
 * The actor itself is built by actor_create (actor.c, sub_46493B).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsys/common.h"
#include "libsys/system.h"
#include "state.h"
#include "entity.h"
#include "obc.h"
#include "player.h"
#include "scene.h"
#include "object.h"
#include "combat.h"
#include "game_init.h"
#include "actor.h"
#include "lieu_cb.h"

/* The actor globals and their creation live in actor.c (sub_46493B). */

/* dword_505DDC (ST_PLAYER_WEAPON, the held object id) and dword_505D68
 * (ST_USED_VARIANT, its letter - 'A') are script variables. */
#define ST_PLAYER_WEAPON_ 0x19C
#define ST_USED_VARIANT_  0x128

/* sub_41F6BA — re-register bone slots after the tree changed (weapon attach). */
void entity_register_bones(void *entity, obc_node_t *scene_root) {
    entity_t *e = (entity_t *)entity;
    obc_node_t *stack[256];
    i32 sp = 0;
    if (!e || !scene_root) return;
    stack[sp++] = scene_root;
    while (sp > 0) {
        obc_node_t *node = stack[--sp];
        const i32 slot = obc_node_type(node->name);
        if (slot >= 0 && slot < ENTITY_BONE_SLOTS)
            e->ptr[(0xFC >> 2) + slot] = node;
        for (obc_node_t *child = node->child; child; child = child->next)
            if (sp < 256) stack[sp++] = child;
    }
}

/* Live player transform: the gravit node (entity+0x50) holds the world
 * position and the heading (rot[2], 16-bit BAM). */
i32 player_get_pos(i32 *x, i32 *y, i32 *z) {
    if (!g_player_entity || !EROOT(g_player_entity)) return 0;
    const obc_node_t *g = EROOT(g_player_entity);
    if (x) *x = g->pos[0];
    if (y) *y = g->pos[1];
    if (z) *z = g->pos[2];
    return 1;
}

u16 player_get_facing(void) {
    if (!g_player_entity || !EROOT(g_player_entity)) return 0;
    return (u16)(EROOT(g_player_entity)->rot[2] & 0xFFFF);
}

/* game_init @ 0x46C49B: player_entity = sub_46493B(dword_4B70E8). */
void player_entity_init(void) {
    g_player_entity = actor_create(0);
    print("player: player_entity = %p\n", (void *)g_player_entity);
}

/* sub_4648DC @ 0x4648DC — entity class identifier (0x5F bytes).
 * Returns single char: 'B' for player, 'C' companion, 'D' secondary, 'A' default.
 * Used to build weapon object names: sprintf("O%c%02d", class, weapon_type). */
static c8 entity_get_class_char(void *entity) { /* sub_4648DC @ 0x4648DC */
    if (entity == g_player_entity) return 'B';
    if (entity == g_companion_entity) return 'C';
    if (entity == g_secondary_companion_entity) return 'D';
    return 'A';
}

/* sub_471B80 @ 0x471B80: dword_505D68 = the held object's letter - 'A'
 * (player +0xD6), 0 without a weapon or a letter. */
static void post_weapon_global_setup(void) {
    i32 v = 0;
    u8 *desc = g_player_entity ? EDESC(g_player_entity) : NULL;
    if (desc && desc[0x97]) {
        v = (i8)E8(g_player_entity, 0xD6) - 'A';
        if (v == -0x41) v = 0;
    }
    *lieu_state_slot(ST_USED_VARIANT_) = v;
}

/* -------------------------------------------------------------------------
 * 00464F6D
 * player_entity_init_secondary — weapon/companion buffer wire-up.
 * Mirrors sub_464F6D.
 *
 * asm: ECX = player_entity (or companion_entity / secondary_companion_entity).
 * Called once for player_entity from game_init phase 34.
 *
 * Key asm logic:
 *   1. If entity == player_entity  → [entity+0xCD8] = &byte_4F60E0
 *   2. If entity == companion      → [entity+0xCD8] = &byte_4F60E0 + 0x1000
 *   3. If entity == secondary_comp → [entity+0xCD8] = &byte_4F60E0 + 0x2000
 *   4. Read [entity+0xACh] (slot ptr), get slot[0x97] → var_C (weapon type)
 *   5. If var_C == 0 → skip weapon init branch
 *   6. Player branch (var_94=0): sub_4648DC + sprintf "O%c%02d" + sub_475BB6
 *      → weapon entity load, sub_472C5C, sub_473756, sub_41F6BA
 *   7. After: if player_entity match → dword_505DDC = var_C; sub_471B80
 *
 * All nested calls are >100 asm lines — stubbed per spec.
 * ---------------------------------------------------------------------- */
void player_entity_init_secondary(void) {
    print("player: player_entity_init_secondary start\n");

    if (!g_player_entity) {
        print("player: player_entity_init_secondary: g_player_entity is NULL, skipping\n");
        return;
    }

    /* Phase 1: +0xCD8 — per-entity nav workspace pointer (0x1000 bytes).
     * asm: cmp [var_98], player_entity; jnz ...; mov [ecx+0CD8h], offset byte_4F60E0
     * The player takes slot 0; companions take +0x1000 / +0x2000. */
    EPTR(g_player_entity, 0xCD8) = actor_nav_workspace(0);

    /* Phase 2: read weapon type from persona descriptor at [entity+0xACh]+0x97
     * (asm 0x464F94: mov eax,[ecx+0ACh]; movzx eax,byte ptr [eax+97h]).
     * Read the slot as a native pointer — player_entity_init stores a real
     * host pointer there via *(void **), so the 32-bit ent_get accessor
     * truncates it and the deref segfaults. Same access form as
     * post_weapon_global_setup (sub_471B80). */
    u8 *desc = EDESC(g_player_entity);
    u8 weapon_type = desc ? desc[0x97] : 0;
    print("player: weapon_type = %d (from persona descriptor)\n", weapon_type);

    /* Phase 3: weapon entity load (player branch)
     * asm: sub_4648DC → class char; sprintf "O%c%02d"; sub_475BB6 → slot lookup */
    if (weapon_type != 0) {
        c8 class_char = entity_get_class_char(g_player_entity); /* sub_4648DC @ 0x4648DC */
        c8 weapon_name[8];
        snprintf(weapon_name, sizeof(weapon_name), "O%c%02d", class_char, weapon_type);
        print("player: weapon object name = '%s'\n", weapon_name);

        /* sub_475BB6 + sub_472C5C: find or load the object */
        game_object_t *weapon_obj = object_get(weapon_name);
        if (weapon_obj) {
            /* sub_473756 @ 0x473756 — attach weapon to player skeleton */
            weapon_attach(g_player_entity, weapon_obj, 1);

            /* sub_41F6BA @ 0x41F6BA — re-register bone table */
            if (EROOT(g_player_entity))
                entity_register_bones(g_player_entity, EROOT(g_player_entity));
        } else {
            print("player: weapon '%s' cannot be loaded\n", weapon_name);
        }
    }

    /* Phase 4: set weapon globals + post-weapon setup */
    *lieu_state_slot(ST_PLAYER_WEAPON_) = weapon_type;   /* dword_505DDC */
    post_weapon_global_setup();                          /* sub_471B80 */

    print("player: player_entity_init_secondary done\n");
}

/* -------------------------------------------------------------------------
 * player_input_update — poll system_t.actions[] + mouse → fill *out.
 *
 * Key mappings (from macos.m confirmed):
 *   actions[119] (W) → velocity_z = -1.0f  (forward)
 *   actions[115] (S) → velocity_z = +1.0f  (backward)
 *   actions[97]  (A) → velocity_x = -1.0f  (strafe left)
 *   actions[100] (D) → velocity_x = +1.0f  (strafe right)
 *   mouse_left == 2  → want_action = 1      (attack edge)
 *
 * Semantics: reset per call; set based on current held state.
 * ---------------------------------------------------------------------- */
void player_input_update(player_input_t *out, system_t *sys) {
    if (!out || !sys) return;

    /* Reset per call — no accumulation. */
    out->velocity_x  = 0.0f;
    out->velocity_y  = 0.0f;
    out->velocity_z  = 0.0f;
    out->want_action = 0;

    /* Movement — arrow keys (primary) and WASD (alternate). */
    if (sys->actions[38] || sys->actions[119]) out->velocity_z = -1.0f; /* Up / W — forward  */
    if (sys->actions[40] || sys->actions[115]) out->velocity_z = +1.0f; /* Down / S — back   */
    if (sys->actions[37] || sys->actions[97])  out->velocity_x = -1.0f; /* Left / A — left   */
    if (sys->actions[39] || sys->actions[100]) out->velocity_x = +1.0f; /* Right / D — right */

    /* Attack edge: mouse_left pressed-this-frame (value == 2) */
    if (sys->mouse_left == 2) out->want_action = 1;

    // /* Log only when moving (suppress per-frame noise). */
    // if (out->velocity_x != 0.0f || out->velocity_z != 0.0f) {
    //     print("player: input v=(%.1f, %.1f) action=%d\n",
    //           out->velocity_x, out->velocity_z, out->want_action);
    // }
}
