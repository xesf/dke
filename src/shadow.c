/*
 * shadow.c — actor shadows (update_game_hud 0x466D4F, first pass over the
 * sorted actors).
 *
 *   0x433670 sub_433670            bone shadow: 7 bones, 5 triangles
 *   0x416F70 render_entity_bounds  mesh shadow ("rshadow"): every face of the
 *                                  actor's atoms dropped on its floor plane
 *   0x417E40 / 0x417E80 / 0x4184C0 polygon set-up, 2D clip, flat fill
 *   dword_511790 / dword_5317A0    darken the backdrop under the mask
 *
 * The fill writes colour 0xFFFF into the entity buffer; the blit then copies
 * render_buffer1 (the backdrop) to render_buffer2 (the frame) inside the
 * bounding box, through the shade ramp column given as its last argument.
 * The port keeps a coverage mask instead of the entity buffer, fills with a
 * plain edge-function rasteriser (the original's 2D clipper only matters for
 * its own span filler), and darkens the frame pixel: through the GRD ramp
 * when it still shows the backdrop, by the same brightness ratio when an
 * object was drawn there (the original has objects baked in the backdrop).
 */

#include <math.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>

#include "shadow.h"
#include "obc.h"

#define SH_W 640
#define SH_H 480

static u8  s_mask[SH_W * SH_H];     /* this actor's coverage */
static u8  s_done[SH_W * SH_H];     /* already darkened this frame */
static i32 s_minx, s_miny, s_maxx, s_maxy;   /* dword_5317AC / B0 / A4 / A8 */

/* Rows of each mask that hold something: only those are cleared. */
typedef struct { i32 y0, y1; } rows_t;
static rows_t s_mask_rows = { 0, -1 }, s_done_rows = { 0, -1 };
static void rows_add(rows_t *r, i32 y0, i32 y1) {
    if (r->y1 < r->y0) { r->y0 = y0; r->y1 = y1; return; }
    if (y0 < r->y0) r->y0 = y0;
    if (y1 > r->y1) r->y1 = y1;
}
static void rows_clear(rows_t *r, u8 *mask) {
    if (r->y1 >= r->y0) memset(mask + r->y0 * SH_W, 0, (size_t)(r->y1 - r->y0 + 1) * SH_W);
    r->y0 = 0;
    r->y1 = -1;
}

void shadow_frame_begin(void) { rows_clear(&s_done_rows, s_done); }

i32 shadow_level(const entity_t *e, i32 setting, b8 underwater) {
    if (setting == 0) setting = 1;                 /* update_game_hud: 0 becomes 1 */
    i32 v = setting == 4 ? e->raw.d[0x94 >> 2] : setting;
    if (underwater) v = 1;                         /* render_mode_flag == 1 */
    return (v >= 1 && v <= 3) ? v : 0;
}

/* ---- projection ---------------------------------------------------------- */

typedef struct { i32 sx, sy, flags; } spt_t;     /* flags: the +0x24 clip bits */
#define SP_BAD   0x100000                         /* behind the near plane */
#define SP_OUT   0x0F0000                         /* off screen, some side */

/* transform_vector with the camera, then the divide of render_entity_bounds:
 * k = (param[24] / 16384) / ((-z) >> 9), truncated to a short. */
static void project_i(const shadow_cam_t *c, i32 wx, i32 wy, i32 wz, i32 near_z, spt_t *o) {
    i64 x = wx, y = wy, z = wz;
    const i32 *R = c->R;
    i64 cx = ((x * R[0] + y * R[3] + z * R[6]) >> 14) + c->T[0];
    i64 cy = ((x * R[1] + y * R[4] + z * R[7]) >> 14) + c->T[1];
    i64 cz = ((x * R[2] + y * R[5] + z * R[8]) >> 14) + c->T[2];
    o->flags = 0;
    if (cz >= near_z) { o->flags = SP_BAD; o->sx = o->sy = -1; return; }
    i32 d = (i32)((-cz) >> 9);
    if (d < 1) d = 1;
    real k = ((real)c->gscale * (real)0.00006103515625) / (real)d;
    o->sx = (i16)(i32)((real)cx * k) + 320;
    o->sy = 240 - (i16)(i32)((real)cy * k);
    if (o->sx < 0) o->flags |= 0x10000;
    else if (o->sx > SH_W - 1) o->flags |= 0x20000;
    if (o->sy < 0) o->flags |= 0x80000;
    else if (o->sy > SH_H - 1) o->flags |= 0x40000;
    if (!(o->flags & SP_OUT)) {
        if (o->sx < s_minx) s_minx = o->sx;
        if (o->sx > s_maxx) s_maxx = o->sx;
        if (o->sy < s_miny) s_miny = o->sy;
        if (o->sy > s_maxy) s_maxy = o->sy;
    }
}

static void project(const shadow_cam_t *c, f64 wx, f64 wy, f64 wz, i32 near_z, spt_t *o) {
    project_i(c, (i32)wx, (i32)wy, (i32)wz, near_z, o);
}

/* sub_417E80 + sub_4184C0: flat triangle into the mask, clipped to the screen. */
static void fill_tri(const spt_t *a, const spt_t *b, const spt_t *c) {
    i32 x0 = a->sx, y0 = a->sy, x1 = b->sx, y1 = b->sy, x2 = c->sx, y2 = c->sy;
    i64 area = (i64)(x1 - x0) * (y2 - y0) - (i64)(y1 - y0) * (x2 - x0);
    if (area == 0) return;
    i32 minx = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    i32 maxx = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    i32 miny = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    i32 maxy = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    i32 small = minx > -8192 && maxx < 8192 && miny > -8192 && maxy < 8192;
    if (minx < 0) minx = 0;
    if (miny < 0) miny = 0;
    if (maxx > SH_W - 1) maxx = SH_W - 1;
    if (maxy > SH_H - 1) maxy = SH_H - 1;
    if (minx > maxx || miny > maxy) return;
    rows_add(&s_mask_rows, miny, maxy);
    /* The three edge functions at (minx, miny) and their steps, negated for
     * the other winding, so inside is always >= 0. Each cuts the row at one
     * end; what is left between the ends is inside. */
    i64 w[3] = { 0 };
    w[0] = (i64)(x1 - minx) * (y2 - miny) - (i64)(y1 - miny) * (x2 - minx);
    w[1] = (i64)(x2 - minx) * (y0 - miny) - (i64)(y2 - miny) * (x0 - minx);
    w[2] = (i64)(x0 - minx) * (y1 - miny) - (i64)(y0 - miny) * (x1 - minx);
    i32 dx[3] = { 0 }, dy[3] = { 0 };
    dx[0] = y1 - y2; dx[1] = y2 - y0; dx[2] = y0 - y1;
    dy[0] = x2 - x1; dy[1] = x0 - x2; dy[2] = x1 - x0;
    if (area < 0) for (i32 k = 0; k < 3; k++) { w[k] = -w[k]; dx[k] = -dx[k]; dy[k] = -dy[k]; }
    for (i32 y = miny; y <= maxy; y++) {
        i32 xs = 0, xe = maxx - minx;
        for (i32 k = 0; k < 3; k++) {
            if (small) {                            /* the same in 32 bits */
                i32 e = (i32)w[k], d = dx[k];
                if (d > 0) { if (d * xs + e < 0) xs = (-e + d - 1) / d; }
                else if (e < 0) xe = -1;
                else if (d < 0 && d * xe + e < 0) xe = e / -d;
            } else {
                i64 e = w[k], d = dx[k];
                if (d > 0) { if (d * xs + e < 0) { i64 x = (-e + d - 1) / d; xs = x > xe ? xe + 1 : (i32)x; } }
                else if (e < 0) xe = -1;
                else if (d < 0 && d * xe + e < 0) xe = (i32)(e / -d);
            }
            w[k] += dy[k];
        }
        if (xs <= xe) memset(&s_mask[y * SH_W + minx + xs], 1, (size_t)(xe - xs + 1));
    }
}

/* ---- the node walk shared by both shadows -------------------------------- */

typedef struct { obc_node_t *n; fmat_t m; } walk_t;

/* World matrices of every node, from an identity start (render_entity_bounds
 * starts its stack from 0x4000 on the diagonal, like actor_node_positions).
 * The root's own siblings are not followed. Returns the node count. */
static i32 walk_tree(obc_node_t *root, walk_t *out, i32 max) {
    fmat_t stack_m[32];
    obc_node_t *stack_n[32];
    i32 sp = 0, cnt = 0;
    fmat_t cur;
    fmat_rotation(&cur, 0, 0, 0);
    cur.t[0] = cur.t[1] = cur.t[2] = 0;
    obc_node_t *n = root;
    for (;;) {
        while (n) {
            if (n->next && n != root && sp < 32) { stack_n[sp] = n->next; stack_m[sp] = cur; sp++; }
            fmat_t rot, pos;
            fmat_rotation(&rot, n->rot[0], n->rot[1], n->rot[2]);
            fmat_position(&pos, n->pos[0], n->pos[1], n->pos[2]);
            fmat_rotate_translation(&cur, &pos);
            fmat_premul_rotation(&rot, &cur);
            cur.t[0] += pos.t[0]; cur.t[1] += pos.t[1]; cur.t[2] += pos.t[2];
            if (cnt < max) { out[cnt].n = n; out[cnt].m = cur; cnt++; }
            n = n->child;
        }
        if (sp == 0) break;
        sp--; n = stack_n[sp]; cur = stack_m[sp];
    }
    return cnt;
}

#define MAX_NODES 128

/* ---- sub_433670: the bone shadow ----------------------------------------- */

static void shadow_bones(entity_t *e, const shadow_cam_t *cam, const walk_t *w, i32 nw) {
    /* v4[83], [77], [84], [82], [79], [81], [80]: entity +0xFC + 4 * slot. */
    static const i32 slot[7] = { 0x14, 0x0E, 0x15, 0x13, 0x10, 0x12, 0x11 };
    static const i32 tri[5][3] = { {0, 1, 5}, {1, 2, 4}, {2, 3, 4}, {1, 4, 5}, {1, 4, 6} };
    f64 bw[7][3];
    for (i32 i = 0; i < 7; i++) {
        obc_node_t *b = EBONE(e, slot[i]);
        i32 k = 0;
        while (k < nw && w[k].n != b) k++;
        if (!b || k == nw) return;
        /* Every bone must be at least 12000 in front of the camera. */
        const i32 *R = cam->R;
        i64 cz = (((i64)w[k].m.t[0] * R[2] + (i64)w[k].m.t[1] * R[5] + (i64)w[k].m.t[2] * R[8]) >> 14) + cam->T[2];
        if (cz > -12000) return;
        bw[i][0] = w[k].m.t[0]; bw[i][1] = w[k].m.t[1]; bw[i][2] = w[k].m.t[2];
    }
    /* Dropped on the floor (y = +0x8C), near limit -8192. */
    spt_t p[7];
    f64 floor_y = (f64)e->raw.d[0x8C >> 2];
    for (i32 i = 0; i < 7; i++) project(cam, bw[i][0], floor_y, bw[i][2], -8192, &p[i]);
    for (i32 t = 0; t < 5; t++) {
        const spt_t *a = &p[tri[t][0]], *b = &p[tri[t][1]], *c = &p[tri[t][2]];
        if ((a->flags | b->flags | c->flags) & SP_BAD) continue;
        fill_tri(a, b, c);
    }
}

/* ---- render_entity_bounds: the mesh shadow ------------------------------- */

static void shadow_mesh(entity_t *e, i32 directional, const shadow_cam_t *cam, const i32 L[3],
                        const walk_t *w, i32 nw) {
    obc_node_t *root = EROOT(e);
    f64 floor_y = (f64)e->raw.d[0x8C >> 2];        /* a4 */
    /* v72 / v70 / v71: root minus light; no shadow when the light is not above. */
    f64 dx = (f64)(root->pos[0] - L[0]), dy = (f64)(root->pos[1] - L[1]), dz = (f64)(root->pos[2] - L[2]);
    if (dy >= 0.0) return;
    f64 inv = 1.0 / sqrt(dz * dz + dy * dy + dx * dx);
    f64 slope_x = dx * inv / (dy * inv);           /* v68 */
    f64 slope_z = inv * dz / (dy * inv);           /* v67 */
    f64 drop = (f64)L[1] - floor_y;                /* v66 */

    static spt_t pt[1024];
    static u8    bad[1024];
    for (i32 k = 0; k < nw; k++) {
        obc_node_t *n = w[k].n;
        if (!strncasecmp(n->name, "flam", 4)) continue;
        i32 lod = directional;                     /* dword_5317B4 */
        if (!strncmp(n->name, "arme", 4)) lod = 0;
        atm_atom_t *a = n->atom[lod];
        if (!a || n->raw_18 < 0 || !a->verts || !a->faces) continue;
        if (a->vert_count > 1024) continue;        /* "Too many points in shadow" at 512 */
        const fmat_t *M = &w[k].m;

        /* v84..v86: (node position - light) turned into the node's frame by
         * sub_48F4B4 with the transposed matrix, for the back-face test. */
        i64 qx = (i64)M->t[0] - L[0], qy = (i64)M->t[1] - L[1], qz = (i64)M->t[2] - L[2];
        f64 lx = (f64)((qx * M->m[0] + qy * M->m[1] + qz * M->m[2]) >> 14);
        f64 ly = (f64)((qx * M->m[3] + qy * M->m[4] + qz * M->m[5]) >> 14);
        f64 lz = (f64)((qx * M->m[6] + qy * M->m[7] + qz * M->m[8]) >> 14);

        for (i32 i = 0; i < a->vert_count; i++) {
            const i32 *v = &a->verts[i * ATM_VERT_STRIDE];
            i64 vx = v[ATM_VERT_X], vy = v[ATM_VERT_Y], vz = v[ATM_VERT_Z];
            i64 wx = ((vx * M->m[0] + vy * M->m[3] + vz * M->m[6]) >> 14) + M->t[0];
            i64 wy = ((vx * M->m[1] + vy * M->m[4] + vz * M->m[7]) >> 14) + M->t[1];
            i64 wz = ((vx * M->m[2] + vy * M->m[5] + vz * M->m[8]) >> 14) + M->t[2];
            bad[i] = 0;
            if (wy >= L[1]) { bad[i] = 1; pt[i].flags = SP_BAD; continue; }
            if (directional) {
                real h = (real)(wy - (i64)floor_y);
                wx -= (i64)((real)slope_x * h);
                wz -= (i64)(h * (real)slope_z);
            } else {
#ifdef DKE_SLOW_FPU
                real t = (real)drop / (real)(L[1] - (i32)wy);
                wx = L[0] + (i32)((real)((i32)wx - L[0]) * t);
                wz = L[2] + (i32)((real)((i32)wz - L[2]) * t);
#else
                f64 t = drop / (f64)((i64)L[1] - wy);
                wx = (i64)((f64)L[0] + (f64)(wx - L[0]) * t);
                wz = (i64)(t * (f64)(wz - L[2]) + (f64)L[2]);
#endif
            }
            project_i(cam, (i32)wx, (i32)floor_y, (i32)wz, -32768, &pt[i]);
            if (pt[i].flags & SP_BAD) bad[i] = 1;
        }

        for (i32 f = 0; f < a->face_count; f++) {
            const i32 *fc = &a->faces[f * ATM_FACE_STRIDE];
            i32 vc = fc[ATM_FACE_VCNT];
            if (vc < 3 || vc > 4) continue;
            const i32 *ix = &fc[ATM_FACE_IDX];
            i32 skip = 0;
            for (i32 j = 0; j < vc; j++)
                if (ix[j] < 0 || ix[j] >= a->vert_count || bad[ix[j]]) skip = 1;
            if (skip) continue;
            if (fc[14] & 0x20) {                   /* face +0x38: one-sided */
                const i32 *v0 = &a->verts[ix[0] * ATM_VERT_STRIDE];
                f64 d = (f64)fc[ATM_FACE_NZ] * (lz - v0[ATM_VERT_Z])
                      + (lx - v0[ATM_VERT_X]) * (f64)fc[ATM_FACE_NX]
                      + (ly - v0[ATM_VERT_Y]) * (f64)fc[ATM_FACE_NY];
                if (d >= 0.0) continue;
            }
            fill_tri(&pt[ix[0]], &pt[ix[1]], &pt[ix[2]]);
            if (vc == 4) fill_tri(&pt[ix[0]], &pt[ix[2]], &pt[ix[3]]);
        }
    }
}

/* ---- the blit ------------------------------------------------------------ */

static u32 rgb(const u8 *pal, u8 i) {
    return 0xFF000000u | ((u32)pal[i * 3 + 2] << 16) | ((u32)pal[i * 3 + 1] << 8) | pal[i * 3];
}

static i32 luma(u32 c) { return (i32)(c & 0xFF) * 77 + (i32)((c >> 8) & 0xFF) * 150 + (i32)((c >> 16) & 0xFF) * 29; }

/* One pixel through shade column `col`: the backdrop index under it, or the
 * same darkening ratio when something was drawn over the backdrop there. */
static void shade_px(u32 *p, i32 x, i32 y, const bmap_t *bg, const u8 *pal, const u8 *grd, i32 col) {
    i32 bw = bg ? (i32)bg->width : 0, bh = bg ? bg->height : 0;
    i32 bs = bg ? (bg->stride > 0 ? bg->stride : bw) : 0;
    if (!bg || !bg->pixels || !pal || x >= bw || y >= bh) {
        if (col < 32) *p = (*p & 0xFF000000u) | ((*p >> 1) & 0x7F7F7F);
        return;
    }
    u8 idx = bg->pixels[y * bs + x];
    u32 lit = rgb(pal, idx);
    u32 dark = grd ? rgb(pal, grd[idx * 64 + col]) : (0xFF000000u | ((lit >> 1) & 0x7F7F7F));
    if ((*p & 0xFFFFFF) == (lit & 0xFFFFFF)) {
        *p = dark;
    } else if (col > 32) {
        /* Brightening over something already drawn (or shaded) here: the
         * 16-bit path's colour transform, each channel times col / 32. The
         * backdrop's ratio would blow up dark indices. */
        u32 c = *p, r = 0;
        for (i32 s = 0; s < 24; s += 8) {
            i32 ch = (i32)((c >> s) & 0xFF) * col / 32;
            r |= (u32)(ch > 255 ? 255 : ch) << s;
        }
        *p = (c & 0xFF000000u) | r;
    } else {
        /* An object drawn over the backdrop here: same ratio. */
        i32 l0 = luma(lit), l1 = luma(dark);
        if (l0 <= 0) return;
        u32 c = *p, r = 0;
        for (i32 s = 0; s < 24; s += 8) {
            i32 ch = (i32)((c >> s) & 0xFF) * l1 / l0;
            r |= (u32)(ch > 255 ? 255 : ch) << s;
        }
        *p = (c & 0xFF000000u) | r;
    }
}

static const bmap_t *s_z;
static i32 s_zval;
void shadow_set_depth(const bmap_t *z, i32 zval) { s_z = (z && z->pixels) ? z : NULL; s_zval = zval; }

static void composite(u32 *fb, i32 fb_w, i32 fb_h, const bmap_t *bg, const u8 *pal, const u8 *grd, i32 col) {
    if (s_maxx < 0 || s_miny == SH_H || s_minx == SH_W) return;   /* nothing on screen */
    if (s_maxx > SH_W - 1) s_maxx = SH_W - 1;
    if (s_maxy > SH_H - 1) s_maxy = SH_H - 1;
    if (s_minx < 0) s_minx = 0;
    if (s_miny < 0) s_miny = 0;
    if (col < 0) col = 0;
    if (col > 63) col = 63;
    if (s_miny <= s_maxy) rows_add(&s_done_rows, s_miny, s_maxy);
    for (i32 y = s_miny; y <= s_maxy && y < fb_h; y++) {
        for (i32 x = s_minx; x <= s_maxx && x < fb_w; x++) {
            i32 i = y * SH_W + x;
            if (!s_mask[i] || s_done[i]) continue;
            /* As the actor's own test (model.c plot_pixel): nearer scenery
             * and the HUD frame (stamped 0xFF) hide the shadow too. */
            if (s_z && x < (i32)s_z->width && y < s_z->height &&
                s_zval < s_z->pixels[y * (i32)s_z->width + x]) continue;
            s_done[i] = 1;
            shade_px(&fb[y * fb_w + x], x, y, bg, pal, grd, col);
        }
    }
}

void shadow_draw(entity_t *e, i32 level, const shadow_cam_t *cam, const i32 light[3], i32 light_s,
                 u32 *fb, i32 fb_w, i32 fb_h, const bmap_t *bg, const u8 *pal, const u8 *grd) {
    obc_node_t *root = e ? EROOT(e) : NULL;
    if (!root || !cam || !fb || level < 1 || level > 3) return;
    static walk_t w[MAX_NODES];
    i32 nw = walk_tree(root, w, MAX_NODES);
    rows_clear(&s_mask_rows, s_mask);
    s_minx = SH_W; s_miny = SH_H; s_maxx = -1; s_maxy = -1;
    i32 col;
    if (level == 1) {
        shadow_bones(e, cam, w, nw);
        col = 18;                                  /* sub_433670's blit argument */
    } else {
        shadow_mesh(e, level == 2, cam, light, w, nw);
        col = (i32)(30.0 - (f64)(light_s >> 3) * 0.7);
    }
    composite(fb, fb_w, fb_h, bg, pal, grd, col);
}

/* ---- wading (clipzperso) -------------------------------------------------- */

#include "can.h"
#include "libsys/graphics/shading.h"

static i32 w_rnd(i32 n) {                          /* ls_random */
    return (i32)(((u32)n * ((u32)rand() & 0x7FFFu)) / 32767u) & 0xFFFF;
}

b8 wade_active(const entity_t *e, i32 clipz) {
    const u8 *zone = e ? (const u8 *)e->ptr[0xA8 >> 2] : NULL;
    return clipz && zone && *(const i32 *)(zone + 0x1E0) < clipz;
}

void wade_update(entity_t *e, i32 now) {
    i32 moving = e->raw.d[0xCEC >> 2] || e->raw.d[0xD04 >> 2];
    i32 *on = &e->raw.d[0xE60 >> 2], *t = &e->raw.d[0xE64 >> 2], *lv = &e->raw.d[0xE68 >> 2];
    if (moving && !*on)      { *on = 1; *t = now; }
    else if (*on && !moving) { *on = 0; *t = now; }
    if (*on) { *lv = (now - *t) / 2;       if (*lv > 256) *lv = 256; }
    else     { *lv = 256 - (now - *t) / 2; if (*lv < 0)   *lv = 0;   }
}

/* World position of every node of the tree (sub_42A5E3's first walk). */
typedef struct { obc_node_t *n; i32 p[3]; } wpos_t;

static i32 world_walk(obc_node_t *root, wpos_t *out, i32 max) {
    fmat_t stack_m[16], cur;
    obc_node_t *stack_n[16];
    i32 sp = 0, k = 0;
    memset(&cur, 0, sizeof(cur));
    cur.m[0] = cur.m[4] = cur.m[8] = 0x4000;
    obc_node_t *n = root;
    for (;;) {
        while (n) {
            if (n->next && n != root && sp < 16) { stack_n[sp] = n->next; stack_m[sp] = cur; sp++; }
            fmat_t rot, pos;
            fmat_rotation(&rot, n->rot[0], n->rot[1], n->rot[2]);
            fmat_position(&pos, n->pos[0], n->pos[1], n->pos[2]);
            fmat_rotate_translation(&cur, &pos);
            fmat_premul_rotation(&rot, &cur);
            cur.t[0] += pos.t[0]; cur.t[1] += pos.t[1]; cur.t[2] += pos.t[2];
            if (k < max) { out[k].n = n; out[k].p[0] = cur.t[0]; out[k].p[1] = cur.t[1]; out[k].p[2] = cur.t[2]; k++; }
            n = n->child;
        }
        if (sp == 0) break;
        sp--; n = stack_n[sp]; cur = stack_m[sp];
    }
    return k;
}

static const i32 *wpos_of(const wpos_t *w, i32 nw, const obc_node_t *n) {
    for (i32 i = 0; i < nw; i++) if (w[i].n == n) return w[i].p;
    return NULL;
}

static i64 cam_z(const shadow_cam_t *c, const i32 p[3]) {
    return (((i64)p[0] * c->R[2] + (i64)p[1] * c->R[5] + (i64)p[2] * c->R[8]) >> 14) + c->T[2];
}

void wade_foam(entity_t *e, i32 clipz, const shadow_cam_t *cam, u32 *fb, i32 fb_w, i32 fb_h,
               const bmap_t *bg, const u8 *pal, const u8 *grd) {
    obc_node_t *root = EROOT(e);
    i32 lv = e->raw.d[0xE68 >> 2];
    if (!root || !lv) return;
    static wpos_t w[128];
    i32 nw = world_walk(root, w, 128);

    /* The joints at the surface: a bone under it whose parent is above. */
    const i32 *joint[4];
    i32 nj = 0;
    for (i32 i = 0; i < ENTITY_BONE_SLOTS && nj < 4; i++) {
        obc_node_t *b = EBONE(e, i);
        if (!b || !b->parent) continue;
        const i32 *pb = wpos_of(w, nw, b), *pp = wpos_of(w, nw, b->parent);
        if (pb && pp && pb[1] < clipz && pp[1] >= clipz) joint[nj++] = pb;
    }
    if (!nj) return;

    i32 bright = 4 * lv / 256, spread = 8 * lv / 256;
    can_rec_t *rec = (can_rec_t *)e->ptr[0xD50 >> 2];
    u32 yaw;
    if (rec && (CAN_FLAGS(rec) & 1) && root->child)
        yaw = (u16)(root->rot[2] - ((i32)(u16)root->child->rot[0] - (i32)(u16)CAN_ROOT_YAW(rec)));
    else
        yaw = (u32)root->rot[2] & 0xFFFF;
    yaw = (u16)(yaw + 0x4000);

    i64 z0 = cam_z(cam, joint[0]);
    i32 count = (i32)(z0 / -20000);
    if (count > 64) count = 64;
    count = 65 - count;
    if (count < 10) count = 10;

    s_minx = SH_W; s_miny = SH_H; s_maxx = -1; s_maxy = -1;
    for (i32 j = 0; j < nj; j++) {
        for (i32 i = 0; i < count; i++) {
            i32 a = w_rnd(0xFFFF);
            i32 d = abs(a - (i32)yaw);
            if (d > 0x8000) d -= 0x8000;
            d = d * d / 0x8000;
            i32 r = 32 * w_rnd((2 * d + 34000) / 32) + 6000;
            f64 x = joint[j][0] + r * cosine_table[((u32)(a + 8) >> 4) & 0xFFF] / 0x10000;
            f64 y = joint[j][1] + w_rnd(5000);
            f64 z = joint[j][2] + r * cosine_table[((u32)(a - 16376) >> 4) & 0xFFF] / 0x10000;
            spt_t s;
            project(cam, x, y, z, 0, &s);
            if (s.flags & SP_BAD) continue;
            if (s.sx < 0 || s.sx > 638 || s.sy < 0 || s.sy > 478 || s.sx + 1 >= fb_w || s.sy + 1 >= fb_h) continue;
            static const i32 dx[4] = { 0, 1, 1, 0 }, dy[4] = { 0, 0, 1, 1 };
            for (i32 q = 0; q < 4; q++) {
                i32 px = s.sx + dx[q], py = s.sy + dy[q];
                shade_px(&fb[py * fb_w + px], px, py, bg, pal, grd, w_rnd(spread) + bright + 32);
            }
        }
    }
}

void wade_ripple(entity_t *e, i32 now, i32 clipz, const shadow_cam_t *cam, u32 *fb, i32 fb_w, i32 fb_h,
                 const bmap_t *bg, const u8 *pal, const u8 *grd) {
    obc_node_t *root = EROOT(e);
    if (!root) return;
    i32 fade = e->raw.d[0xE68 >> 2];
    if (!fade && now - e->raw.d[0xE64 >> 2] > 3000) {
        fade = (now - e->raw.d[0xE64 >> 2] - 3000) / 4;
        if (fade > 256) fade = 256;
    }
    if (fade == 256) return;
    i32 amp = 256 - fade;

    /* The 129 x 129 ring, eightfold symmetric, rows of 128 (as the original
     * 128 x 128 bitmap, whose last row and column overlap). */
    static u8 tex[128 * 130];
    for (i32 i = 0; i <= 64; i++) {
        for (i32 j = 0; j <= i; j++) {
            i32 r2 = ((64 - i) * (64 - i) + (64 - j) * (64 - j)) << 6;
            i32 v;
            if (r2 >= 0x40000 || r2 <= 40960) v = 32;
            else {
                i32 c = cosine_table[((u32)(r2 - (now << 7) + 8) >> 4) & 0xFFF];
                v = amp * (c / 4096) / 256 + 32;
            }
            tex[i + (j << 7)] = (u8)v;
            tex[(j << 7) + 128 - i] = (u8)v;
            tex[i + ((128 - j) << 7)] = (u8)v;
            tex[((128 - j) << 7) - i + 128] = (u8)v;
            tex[j + (i << 7)] = (u8)v;
            tex[j + ((128 - i) << 7)] = (u8)v;
            tex[(i << 7) - j + 128] = (u8)v;
            tex[((128 - i) << 7) - j + 128] = (u8)v;
        }
    }

    i32 P[3] = { root->pos[0], clipz - 12000, root->pos[2] };
    const i32 *R = cam->R;
    f64 c[3];
    for (i32 k = 0; k < 3; k++)
        c[k] = (f64)((((i64)P[0] * R[k] + (i64)P[1] * R[3 + k] + (i64)P[2] * R[6 + k]) >> 14) + cam->T[k]);
    f64 len = sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
    f64 up = len > 0 ? (c[0] * R[3] + c[1] * R[4] + c[2] * R[5]) / 16384.0 / len : 0;   /* world y of the view ray */
    if (c[2] > -30000) return;
    spt_t s;
    s_minx = SH_W; s_miny = SH_H; s_maxx = -1; s_maxy = -1;
    project(cam, P[0], P[1], P[2], 0, &s);
    i32 w = (i32)(-28823582 / (i64)c[2]) | 1;
    i32 h = (i32)(i64)(fabs(up) * (f64)w) | 1;

    /* sub_42B0A6: scaled blit, skipping 32 and pixels already in a shadow. */
    i32 hw = w / 2, hh = h / 2;
    if (w >= 320 || h >= 240) return;
    if (s.sx - hw > 639 || s.sx + hw < 0 || s.sy - hh > 479 || s.sy + hh < 0) return;
    i32 colt[320], rowt[240];
    for (i32 i = 0, a = 0; i < w; i++) { a += 8355840 / w; colt[i] = a >> 16; }
    for (i32 i = 0, a = 0; i < h; i++) { a += 8355840 / h; rowt[i] = a >> 16; }
    i32 x0 = s.sx - hw, y0 = s.sy - hh, cs = 0, rs = 0, nx = w, ny = h;
    if (x0 >= 0) { if (x0 + nx > 639) nx = 640 - x0; }
    else         { nx += x0; cs = -x0; x0 = 0; }
    if (y0 >= 0) { if (y0 + ny > 479) ny = 480 - y0; }
    else         { ny += y0; rs = -y0; y0 = 0; }
    for (i32 y = 0; y < ny; y++) {
        i32 py = y0 + y;
        if (py >= fb_h) break;
        const u8 *trow = &tex[rowt[rs + y] << 7];
        for (i32 x = 0; x < nx; x++) {
            i32 px = x0 + x;
            if (px >= fb_w) break;
            u8 v = trow[colt[cs + x]];
            if (v == 32 || s_done[py * SH_W + px]) continue;
            shade_px(&fb[py * fb_w + px], px, py, bg, pal, grd, v);
        }
    }
}
