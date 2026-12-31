#ifndef DKE_OBJECT_H
#define DKE_OBJECT_H

/*
 * object.h — level props and items ("objets").
 *
 * The original keeps 8 object slots (unk_4DAB60, 0x10C bytes each), filled
 * lazily by the script's EtatObjet (sub_445189 -> case 6 @ 0x44B00F):
 *   "IMnn"  level prop  -> DATAS>Lnn>IMnn.OME   (sub_412A2A / sub_412979)
 *   "OBnnX" item        -> OBJETS>OBnn.OME, X = instance letter A..F
 *                          (sub_472FB5 / sub_472C5C)
 * Placement (sub_475F7A) puts the object tree at the script position and
 * rotations; level props get a 4-vertex collision polygon from their
 * bounds (sub_47701F) that the actor collision (sub_459E80) tests.
 * AnimObjet (sub_412B94) turns one node about one axis over time.
 */

#include "libsys/common.h"
#include "obc.h"
#include "model_ome.h"

#define OBJ_SLOTS     8
#define OBJ_VARIANTS  6

#define OBJ_F_PLACED  0x02
#define OBJ_F_OPEN    0x08
#define OBJ_F_CLOSED  0x10
#define OBJ_F_FREE    0x20

typedef struct {
    i32         used;
    c8          name[8];          /* +0xA8, first 4 chars are the key   */
    obc_node_t *root;             /* +0x50 */
    ome_matr_t  matr;             /* +0x88 */
    i32         is_prop;          /* "IM" name                          */
    i32         flags;            /* +0xC4 */
    i32         mode;             /* +0xEC (a7): Z / shadow mode        */
    i32         pos[3];           /* +0xB4..+0xBC */
    i32         rot[3];           /* +0xE0..+0xE8 */
    /* Item instances A..F (dword_4DCDA0 / dword_4DC2E0 / byte_4DCCC0). */
    i32         var_on[OBJ_VARIANTS];
    i32         var_pos[OBJ_VARIANTS][3];
    i32         var_rot[OBJ_VARIANTS][3];
    /* Collision polygon (+0xB0, sol_limit layout) and its unrotated
     * footprint relative to the pivot. */
    u8          poly[0x208];
    i32         has_poly;
    i32         foot[4][2];
    i32         yaw_sign;
    i32         box[5];           /* +0xF8..+0x108: ColObjet's x0 z0 x1 z1 y */
    /* +0xF4 (sub_472C5C @ 0x472D80): weapon "27" (lance-feu) also carries OB54, the
     * flame projectile model. */
    obc_node_t *proj;
    ome_matr_t  proj_matr;
} game_object_t;

/* Drop every object (level change). */
void object_reset(void);

/* Free a persona's own weapon ("OC26" / "OD91") with its persona; any other
 * object is left alone. */
void object_release_carried(game_object_t *o);

/* dword_5099C0: the gun muzzle flash tree (FLAM / FLAM2) and its
 * materials, NULL until a gun is loaded. */
obc_node_t *object_flash(const ome_matr_t **matr);

/* EtatObjet: a6 = state (-1/0 place, -6 remove, ...), a7 = mode. */
void object_etat(const c8 *name, i32 x, i32 y, i32 z,
                 i32 r0, i32 r1, i32 r2, i32 a6, i32 a7);

/* AnimObjet: returns 1 once the animation it started has finished (the
 * script action then completes), 0 while it is running or waiting. */
i32  object_anim(const c8 *name, i32 axis, i32 degrees, i32 ease, i32 ms, u32 now_ms);

/* sub_412B94: advance the running AnimObjet. */
void object_tick(u32 now_ms);

/* ColObjet (case 7): box [x +- w/2] x [z +- d/2]; all zero clears it. */
void object_colobjet(const c8 *name, i32 x, i32 z, i32 w, i32 d);

/* sub_475BB6: find or load an object by name. */
game_object_t *object_get(const c8 *name);

/* sub_472B47: take an item instance (name's letter) out of the world. */
void object_world_remove(const c8 *name);

/* Footprint centre (+0xD8 / +0xDC) of a loaded object, for JoindreObj. */
i32 object_pos_xz(const c8 *name, i32 *x, i32 *z);

/* The savegame's object blocks, in the exe's layout (sub_43AB20 / sub_43B9ED).
 * A loaded room's INIT places nothing: its objects come from here. */
#define OBJ_SAVE_SLOT   0x10C
#define OBJ_SAVE_ITEMS  35                /* item rows of 6 instances */
typedef struct {
    u8  slot[OBJ_SLOTS * OBJ_SAVE_SLOT];          /* unk_4DAB60 */
    i32 node[OBJ_SLOTS][6];                       /* root position, angles (loaded slots) */
    i32 pos[OBJ_SAVE_ITEMS][OBJ_VARIANTS][3];     /* dword_4DCDA0 */
    i32 rot[OBJ_SAVE_ITEMS][OBJ_VARIANTS][3];     /* dword_4DC2E0 */
    u8  bits[OBJ_SAVE_ITEMS][OBJ_VARIANTS];       /* byte_4DCCC0: bit 2 = in the world */
} object_save_t;
void object_save(object_save_t *s);               /* s->bits: only bit 2 is changed */
void object_load(const object_save_t *s);         /* after the level is loaded */

/* Slots for the renderer and the collision code. */
game_object_t *object_slot(i32 i);
const void    *object_poly(i32 i);    /* NULL when the slot has none */
i32            object_animating(const game_object_t *o);

#endif /* DKE_OBJECT_H */
