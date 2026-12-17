#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "menu/menu.h"
#include "state.h"
#include "actor.h"
#include "game_init.h"
#include "scene.h"
#include "libsys/common.h"
#include "libsys/system.h"
#include "libsys/graphics/graphic.h"
#include "libsys/graphics/shading.h"
#include "libsys/graphics/font.h"
#include "libsys/movie.h"
#include "libsys/file_system.h"
#include "libsys/audio/wav.h"
#include "menu/screens.h"
#include "sfx.h"
#include "lieu_cb.h"
#include "entity.h"

/*
 * menu.c — Main menu skeleton (Slice B pass 1)
 *
 * 00437EB7  process_mainmenu_437EB7
 * ASM lines: 77596..80147 (~2551 lines of dkev.asm)
 *
 * The main menu: intro reveal, hover, keyboard nav, the quit box, and the
 * dispatch to the sub-screens (files.c, persos.c, sound.c, cine.c, dial.c).
 *
 * Colour constants — XRGB byte order: 0xFF000000 | (B<<16) | (G<<8) | R
 * matching blit_bmap_to_framebuffer palette expansion.
 */

/* -------------------------------------------------------------------------
 * Colour constants
 * RGB stored as 0xFFBBGGRR to match blit_bmap_to_framebuffer's
 * `0xFF000000 | (r<<16) | (g<<8) | b` expansion.
 * We pass u32 directly to draw_text_at which writes to front_buffer u32 XRGB.
 * front_buffer pixel = 0xFF000000 | (R<<16) | (G<<8) | B
 * So WHITE = 0xFFFFFFFF, YELLOW = 0xFFFFFF00.
 * ------------------------------------------------------------------------- */
#define COLOR_WHITE  0xFFFFFFFFu
#define COLOR_YELLOW 0xFFFFFF00u

/* Menu sounds go through sfx_ui_click (help_screen_context, INVENT2.WAV):
 * moves play at the sample's rate, confirmations at 8000 Hz (0x438D3E). */
#define CLICK_MOVE     0
#define CLICK_CONFIRM  8000

/* -------------------------------------------------------------------------
 * sub_4374B0 @ 0x4374B0 — fade scan: find the colour-0 seam of each row.
 *
 * MENU_<lang> is cut in two by a line of colour-0 pixels. row_offsets[r] is
 * the length of the row's first non-zero run (the seam column); every
 * colour-0 pixel from there on becomes 1, so the sprite is opaque and the
 * curtain-reveal wipe (sub_4375DF) copies solid pixels.
 *
 * Parameters (thiscall):
 *   ECX = bmap pointer (source sprite)
 *   EDX = row_offsets array (i32[480])
 *   arg_0 = out_min (i32*) — smallest offset across all rows
 *   arg_4 = out_max (i32*) — largest offset across all rows
 *
 * Log message: "Fred : Trait couleur 0 pas bon ligne %d" when offset > 640.
 * ------------------------------------------------------------------------- */
static void fade_scan_offsets(bmap_t *bmap, i32 *row_offsets,
                              i32 *out_min, i32 *out_max) {
    /* sub_4374B0 @ 0x4374B0 */
    *out_min = 640;
    *out_max = -1;
    i32 stride = bmap->stride > 0 ? bmap->stride : (i32)bmap->width;
    i32 h = bmap->height < 480 ? bmap->height : 480;
    i32 w = (i32)bmap->width < 640 ? (i32)bmap->width : 640;
    for (i32 row = 0; row < h; row++) {
        u8 *rowp = bmap->pixels + row * stride;
        i32 off = 0;                                  /* the colour-0 seam */
        while (off < w && rowp[off] != 0) off++;
        row_offsets[row] = off;
        for (i32 x = off; x < w; x++)                 /* 0x437533 */
            if (rowp[x] == 0) rowp[x] = 1;
        if (off > 640) print("Fred : Trait couleur 0 pas bon ligne %d\n", row);
        if (off < *out_min) *out_min = off;
        if (off > *out_max) *out_max = off;
    }
    for (i32 row = h; row < 480; row++) row_offsets[row] = 0;
}

/* The intro reveal (process_mainmenu 0x43885A..0x43897A): INVENT1.WAV plays,
 * the two halves of MENU_<lang> slide in over MENUGEN for 350 ms
 * (sub_4375DF), then the finished menu shakes sideways for 200 ms
 * (sub_4378EA). Input waits until it is over. */
#define INTRO_WIPE_MS   350                           /* dbl_4B0618 */
#define INTRO_BOUNCE_MS 200                           /* dbl_4B0608 */
static i32   g_wipe_off[480];                         /* var_790 */
static i32   g_wipe_lo, g_wipe_hi;                    /* var_4B48 / var_4B5C */
static i32   g_intro_on;
static i32   g_intro_ready;                           /* the seams were found */
static i32   g_intro_from_game;                       /* back from the game by Esc */
static u32   g_intro_t0;
static u32  *g_intro_under;                           /* game_context as the menu opened */
static i32   g_intro_under_w, g_intro_under_h;
static wav_t g_intro_wav;

static inline u32 pal_rgb(const u8 *pal, u8 idx) {
    return 0xFF000000u | ((u32)pal[idx * 3 + 2] << 16) | ((u32)pal[idx * 3 + 1] << 8) | pal[idx * 3];
}

/* sub_4375DF @ 0x4375DF, 8-bit path with arg_10 = 0: the part of each row
 * left of the seam enters from the left edge, the rest from the right. */
static void intro_wipe(u32 *fb, i32 fb_w, i32 fb_h, const bmap_t *spr, const u8 *pal, f64 f) {
    i32 stride = spr->stride > 0 ? spr->stride : (i32)spr->width;
    i32 lw = (i32)(g_wipe_hi * f);                    /* var_20 */
    i32 rw = (i32)((640 - g_wipe_lo) * f);            /* var_2C */
    i32 h = spr->height < 480 ? spr->height : 480;
    if (fb_w < 640) return;
    for (i32 r = 0; r < h && r < fb_h; r++) {
        const u8 *src = spr->pixels + r * stride;
        u32 *dst = fb + r * fb_w;
        i32 n = lw - (g_wipe_hi - g_wipe_off[r]) - 1;
        for (i32 x = 0; x < n; x++) dst[x] = pal_rgb(pal, src[g_wipe_hi - lw + x]);
        i32 n2 = rw - (g_wipe_off[r] - g_wipe_lo);
        i32 se = rw + g_wipe_lo;                      /* source column shown at 639 */
        for (i32 k = 0; k <= n2 && k <= 639; k++) {
            i32 sx = se - k;
            if (sx > 639) sx = 639;                   /* the original reads one past */
            if (sx >= 0) dst[639 - k] = pal_rgb(pal, src[sx]);
        }
    }
}

/* sub_4378EA @ 0x4378EA: x = sin-wave / 1024, damped linearly to 0. */
static i32 intro_bounce_x(u32 t) {
    i32 s = cosine_table[(((t << 8) - 0x3FF8u) >> 4) & 0xFFF] / 1024;
    return (i32)((1.0 - (f64)t / (f64)INTRO_BOUNCE_MS) * (f64)s);
}

/* 1 while the intro draws (menu_render returns early, input waits). */
static i32 intro_render(menu_t *menu, u32 *fb, i32 fb_w, i32 fb_h) {
    if (!g_intro_on) return 0;
    const bmap_t *spr = menu->overlay_bmap;
    const u8 *pal = spr && spr->palette ? spr->palette : menu->backdrop_palette;
    if (!spr || !spr->pixels || !pal) { g_intro_on = 0; return 0; }
    u32 now = ls_tick();
    if (!g_intro_t0) {
        g_intro_t0 = now ? now : 1;
        /* 0x438790..0x43883A: the halves slide in over game_context as it
         * is, the last frame of the intro movie or the game left by Esc
         * (remapped to the menu palette in 8-bit mode only). */
        if (g_intro_under_w != fb_w || g_intro_under_h != fb_h) {
            free(g_intro_under);
            g_intro_under = (u32 *)malloc((size_t)fb_w * fb_h * sizeof(u32));
            g_intro_under_w = fb_w; g_intro_under_h = fb_h;
        }
        if (g_intro_under) {
            i32 mw, mh;
            const u32 *mv = ls_movie_last_frame(&mw, &mh);
            if (!g_intro_from_game && mv && mw == fb_w && mh == fb_h)
                memcpy(g_intro_under, mv, (size_t)fb_w * fb_h * sizeof(u32));
            else
                memcpy(g_intro_under, fb, (size_t)fb_w * fb_h * sizeof(u32));
        }
        if (!g_intro_wav.samples && state && state->game_path) {
            c8 p[512];
            snprintf(p, sizeof(p), "%s/wav/ANIMS/INVENT1.WAV", state->game_path);
            if (!wav_load(&g_intro_wav, p)) print("menu: no %s\n", p);
        }
        if (g_intro_wav.samples) sfx_ui_play(&g_intro_wav, 0, 0);
    }
    u32 dt = now - g_intro_t0;
    if (g_intro_under) memcpy(fb, g_intro_under, (size_t)fb_w * fb_h * sizeof(u32));
    if (dt < INTRO_WIPE_MS) {
        intro_wipe(fb, fb_w, fb_h, spr, pal, (f64)dt / INTRO_WIPE_MS);
        return 1;
    }
    if (dt < INTRO_WIPE_MS + INTRO_BOUNCE_MS) {
        intro_wipe(fb, fb_w, fb_h, spr, pal, 1.0);
        blit_bmap_to_framebuffer(fb, fb_w, fb_h, spr, pal, intro_bounce_x(dt - INTRO_WIPE_MS), 0);
        return 1;
    }
    g_intro_on = 0;
    return 0;
}

/* -------------------------------------------------------------------------
 * Menu item table — MAIN_MENU_ITEMS
 *
 * Positions decoded from asm init block (process_mainmenu_437EB7 prologue):
 *
 * var_4AE0 array — 8 entries, each 40 bytes.
 * The asm initialises items 1..7 (item 0 = "no item" sentinel at idx 0).
 * We map them index 0..6 here for C convenience.
 *
 * Coordinates extracted from asm (screen = 640×480):
 *   Item 1: x=0x4C=76,  y=0x4D=77,  w=0x6F=111, h=0x14=20   action=NEWGAME
 *   Item 2: x=0x4C=76,  y=0x4D=77,  w=0x70=112, h=0x89=137  action=LOAD
 *   Item 3: x=0x4C=76,  y=0x9A=154, w=0x6F=111, h=0xFC=252  action=OPTIONS
 *   Item 4: x=0x4C=76,  y=0xE7=231, w=0x1C5=453,h=0x14=20   action=SAVE
 *   Item 5: x=0x4C=76,  y=0x134=308,w=0x1C5=453,h=0x88=136  action=TRAILER
 *   Item 6: x=0x4C=76,  y=0x181=385,w=0x1C4=452,h=0xFB=251  action=QUIT
 *   Item 7: x=0x99=153, y=0x72=114, w=0xF3=243, h=0xC1=193  action=CREDITS
 *
 * Note: the raw coords from the asm overlap — they are sprite hitboxes for
 * a localised menu IMAGE (MENU_%01d.CIF), not independent text lines.
 * For the skeleton, we use a simplified centred column layout for legibility
 * since the real image rendering (sub_43F7BD hitbox test) is deferred.
 *
 * Simplified layout: centred at x=240, starting y=180, gap=40.
 * These will be replaced with exact bounding-box coords in pass 2 when the
 * full MENU_*.CIF image pipeline lands.
 * ------------------------------------------------------------------------- */

#define MAIN_MENU_ITEM_COUNT 8

/* var_4AE0[8], set up in the process_mainmenu_437EB7 prologue. Each 40-byte
 * entry: +0 src_x, +4 src_y, +8 w, +C h (GENICO sub-rect), +10 dst_x,
 * +14 dst_y (hitbox origin), +1C value written to var_4C7C = var_C - 1.
 * Labels are the port's names for what each button opens. */
static const menu_item_t MAIN_MENU_ITEMS[MAIN_MENU_ITEM_COUNT] = {
    /* label         x    y    w    h   sx   sy  action                */
    { "NEW GAME",   111,  20,  76,  77,   0,  0, MENU_ACTION_NEW_GAME  },
    { "FILES",      112, 137,  76,  77,  77,  0, MENU_ACTION_FILES     },
    { "CHARACTERS", 111, 252,  76,  77, 154,  0, MENU_ACTION_PERSOS    },
    { "SOUND",      453,  20,  76,  77, 231,  0, MENU_ACTION_SOUND     },
    { "CINEMATICS", 453, 136,  76,  77, 308,  0, MENU_ACTION_CINEMA    },
    { "DIALOGUES",  452, 251,  76,  77, 385,  0, MENU_ACTION_DIALOGUES },
    { "RESUME",     243, 193, 153, 114, 531,  0, MENU_ACTION_RESUME    },
    { "QUIT",       282, 388,  68,  59, 463,  0, MENU_ACTION_QUIT      },
};

/* var_4B40[2]: the quit box buttons (GENICO sub-rects), drawn over
 * DIAB_<lang>.CIF which sits at (163,184), 314x111. */
static const menu_item_t QUIT_BOX_ITEMS[2] = {
    { "NO",  193, 225, 32, 31, 685,  0, MENU_ACTION_NONE },
    { "YES", 414, 221, 35, 37, 685, 32, MENU_ACTION_QUIT },
};
#define QUIT_BOX_X 163
#define QUIT_BOX_Y 184
#define QUIT_BOX_W 314
#define QUIT_BOX_H 111

static bmap_t *g_diab_bmap;   /* DIAB_<lang>.CIF, loaded when the quit box first opens */

/* var_4AEC = 6: "resume" is highlighted when the menu opens. */
#define MENU_DEFAULT_ITEM 6

/* -------------------------------------------------------------------------
 * Internal helpers
 * ------------------------------------------------------------------------- */

/*
 * menu_item_hit — test if screen coordinate (mx, my) falls inside item hitbox.
 * Returns 1 on hit, 0 otherwise.
 */
static i32 menu_item_hit(const menu_item_t *item, i32 mx, i32 my) {
    return (mx >= item->x && mx < item->x + item->w &&
            my >= item->y && my < item->y + item->h) ? 1 : 0;
}

/*
 * blit_bmap_subrect_masked — copy an (sw, sh) rect from src starting at
 * (sx, sy) to the framebuffer at (dx, dy), skipping pixels whose palette
 * index equals mask_idx.  Mirrors the overlay_cursor_image → ls_bit_move
 * path in the original asm, which takes a source sub-rectangle rather than
 * the whole bmap. The existing blit_bmap_masked_to_framebuffer draws the
 * entire src bmap; GENICO packs several icons into one sheet, so we need
 * per-item sub-rects.
 */
static void blit_bmap_subrect_masked(u32 *fb, i32 fb_w, i32 fb_h,
                                     const bmap_t *src, const u8 *palette,
                                     i32 sx, i32 sy, i32 sw, i32 sh,
                                     i32 dx, i32 dy, u8 mask_idx) {
    if (!fb || !src || !src->pixels || !palette) return;

    i32 src_w = (i32)src->width;
    i32 src_h = src->height;
    if (sx < 0) { sw += sx; dx -= sx; sx = 0; }
    if (sy < 0) { sh += sy; dy -= sy; sy = 0; }
    if (sx + sw > src_w) sw = src_w - sx;
    if (sy + sh > src_h) sh = src_h - sy;
    if (sw <= 0 || sh <= 0) return;

    if (dx < 0) { sw += dx; sx -= dx; dx = 0; }
    if (dy < 0) { sh += dy; sy -= dy; dy = 0; }
    if (dx + sw > fb_w) sw = fb_w - dx;
    if (dy + sh > fb_h) sh = fb_h - dy;
    if (sw <= 0 || sh <= 0) return;

    for (i32 row = 0; row < sh; row++) {
        const u8 *srow = src->pixels + (sy + row) * src_w + sx;
        u32      *drow = fb + (dy + row) * fb_w + dx;
        for (i32 col = 0; col < sw; col++) {
            u8 idx = srow[col];
            if (idx == mask_idx) continue;
            u8 r = palette[idx * 3 + 0];
            u8 g = palette[idx * 3 + 1];
            u8 b = palette[idx * 3 + 2];
            /* Byte order matches blit_bmap_to_framebuffer: byte0=R, byte1=G,
             * byte2=B — NSBitmapImageRep expects R in low byte. */
            drow[col] = 0xFF000000u | ((u32)b << 16) | ((u32)g << 8) | (u32)r;
        }
    }
}

/*
 * menu_screenshot — dump front_buffer to timestamped PPM file.
 * Enables palette / colour parity verification.
 * Filename: screenshot_<seconds>.ppm in current working directory.
 * Format: P6 PPM (binary) with u32 XRGB bytes extracted to R,G,B triples.
 */
extern state_t *state;
static void menu_screenshot(system_t *sys) {
    (void)sys;  /* unused; accessing global state */
    if (!state) return;

    u32 *fb   = state->graphic.front_buffer;
    i32  w    = state->graphic.width;
    i32  h    = state->graphic.height;

    if (!fb || w <= 0 || h <= 0) {
        print("menu: screenshot failed — invalid framebuffer\n");
        return;
    }

    c8 fname[256];
    snprintf(fname, sizeof(fname), "screenshot_%ld.ppm", time(NULL));

    FILE *f = fopen(fname, "wb");
    if (!f) {
        print("menu: screenshot failed to open %s\n", fname);
        return;
    }

    /* Write PPM P6 header */
    fprintf(f, "P6\n%d %d\n255\n", w, h);

    /* Write pixels: u32 XRGB packing is 0xFF000000 | (B<<16) | (G<<8) | R.
     * Extract R (byte 0), G (byte 1), B (byte 2) and write in R,G,B order. */
    for (i32 y = 0; y < h; y++) {
        for (i32 x = 0; x < w; x++) {
            u32 pix = fb[y * w + x];
            u8 r = (u8)(pix & 0xFF);
            u8 g = (u8)((pix >> 8) & 0xFF);
            u8 b = (u8)((pix >> 16) & 0xFF);
            fputc(r, f);
            fputc(g, f);
            fputc(b, f);
        }
    }

    fclose(f);
    print("menu: screenshot saved %s (%dx%d)\n", fname, w, h);
}

/* -------------------------------------------------------------------------
 * Public API
 * ------------------------------------------------------------------------- */

// 00437EB7 (init phase)
void menu_init(menu_t *menu) {
    menu->state           = MENU_STATE_MAIN;
    menu->hovered_item    = MENU_DEFAULT_ITEM;  /* var_4AEC = 6 */
    menu->selected_item   = -1;
    menu->dirty           = 1;
    menu->quit_box        = 0;
    menu->quit_hover      = 1;
    menu->game_running    = 0;
    menu->pending         = MENU_ACTION_NONE;
    /* Headless: DKE_MENU_ACTION=<menu_action_e> opens a sub-screen at once. */
    if (getenv("DKE_MENU_ACTION")) menu->pending = atoi(getenv("DKE_MENU_ACTION"));
    menu->startup_frames_remaining = 30;  /* ignore Cocoa synth click ≈0.5s @60fps */

    /* Fetch backdrop loaded during game_init phase 3+7 */
    menu->backdrop_bmap    = NULL;
    menu->backdrop_palette = NULL;
    game_init_get_menu_backdrop(&menu->backdrop_bmap, &menu->backdrop_palette);


    /* ---- Pass 3: load cursor sprites ---- */

    /* CURS128.CIF — main pointer cursor.
     * Virtual path mirrors asm string "DATAS>GLOBAL>IMAGES>CURS128.GIF". */
    menu->cursor_bmap = NULL;
    {
        bmap_t *cb = game_init_load_cursor("DATAS>GLOBAL>IMAGES>CURS128.GIF");
        if (cb) {
            menu->cursor_bmap = cb;
            print("menu: cursor loaded CURS128.CIF -> %dx%d\n",
                  (i32)cb->width, cb->height);
        } else {
            print("menu: CURS128.CIF load failed — cursor render will be skipped\n");
        }
    }

    /* GENICO_<language_id>.CIF — single hover-icon sprite sheet.
     * Asm: image_load_compressed(sprintf("DATAS>MENUS>GENICO_%01d.GIF", language_id)).
     * NOT animation frames — GENICO_0..6.CIF are language variants (0..6).
     * Icons for each menu button are sub-rects within the single sheet
     * (see MAIN_MENU_ITEMS.src_x/src_y). */
    menu->genico_bmap = NULL;
    {
        i32 lang = (state && state->language_id > 0) ? state->language_id : 1;
        c8 gpath[64];
        snprintf(gpath, sizeof(gpath), "DATAS>MENUS>GENICO_%d.GIF", lang);
        bmap_t *gb = game_init_load_cursor(gpath);
        if (gb) {
            menu->genico_bmap = gb;
            print("menu: GENICO loaded GENICO_%d.CIF -> %dx%d\n",
                  lang, (i32)gb->width, gb->height);
        } else {
            print("menu: GENICO_%d.CIF load failed — hover icon disabled\n", lang);
        }
    }

    /* ---- Pass 3 refinement: load language-specific menu overlay sprite ----
     *
     * Asm: image_load_compressed("DATAS>MENUS>MENU_%01d.CIF") → var_4C78.
     * Language id from state->language_id (0 = default/French, 1 = English UK).
     * Default to 1 if language_id is 0 so we get a real sprite.
     * Gracefully skip on failure — falls back to text overlay.
     */
    menu->overlay_bmap = NULL;
    {
        i32 lang = (state && state->language_id > 0) ? state->language_id : 1;
        c8 ovpath[64];
        snprintf(ovpath, sizeof(ovpath), "DATAS>MENUS>MENU_%d.GIF", lang);
        bmap_t *ob = game_init_load_cursor(ovpath);
        if (ob) {
            menu->overlay_bmap = ob;
            print("menu: overlay loaded MENU_%d.CIF -> %dx%d\n",
                  lang, (i32)ob->width, ob->height);

            /* sub_4374B0: find each row's colour-0 seam for the reveal and
             * make the sprite opaque past it, so the steady-state blit
             * covers MENUGEN completely. */
            if (ob->pixels && ob->width > 0 && ob->height > 0) {
                fade_scan_offsets(ob, g_wipe_off, &g_wipe_lo, &g_wipe_hi);
                g_intro_on = 1;
                g_intro_ready = 1;
                g_intro_t0 = 0;
            }
        } else {
            print("menu: overlay MENU_%d.CIF load failed — using text fallback\n", lang);
        }
    }

    print("menu: init state=MAIN hovered=%d backdrop_bmap=%p palette=%p\n",
          menu->hovered_item,
          (void *)menu->backdrop_bmap,
          (void *)menu->backdrop_palette);
}

/*
 * menu_release — free menu resources (call when done with the menu).
 * Frees click sfx and all cursor bmaps loaded in menu_init.
 *
 * NOTE: menu_t pointer is not available here (release is stateless).
 * Cursor bmaps must be freed by the caller after calling menu_release.
 * Use menu_release_cursors(menu) for cursor cleanup.
 */
void menu_release(void) {
}

/*
 * menu_release_cursors — free cursor bmaps owned by menu_t.
 * Called by process_mainmenu after the menu loop exits.
 */
static void menu_release_cursors(menu_t *menu) {
    if (!menu) return;
    if (menu->cursor_bmap) {
        if (menu->cursor_bmap->owns_buffer && menu->cursor_bmap->pixels)
            free(menu->cursor_bmap->pixels);
        if (menu->cursor_bmap->owns_palette && menu->cursor_bmap->palette)
            free(menu->cursor_bmap->palette);
        free(menu->cursor_bmap);
        menu->cursor_bmap = NULL;
    }
    if (menu->genico_bmap) {
        if (menu->genico_bmap->owns_buffer && menu->genico_bmap->pixels)
            free(menu->genico_bmap->pixels);
        if (menu->genico_bmap->owns_palette && menu->genico_bmap->palette)
            free(menu->genico_bmap->palette);
        free(menu->genico_bmap);
        menu->genico_bmap = NULL;
    }
    /* Free overlay sprite (pass 3 refinement) */
    if (menu->overlay_bmap) {
        if (menu->overlay_bmap->owns_buffer && menu->overlay_bmap->pixels)
            free(menu->overlay_bmap->pixels);
        if (menu->overlay_bmap->owns_palette && menu->overlay_bmap->palette)
            free(menu->overlay_bmap->palette);
        free(menu->overlay_bmap);
        menu->overlay_bmap = NULL;
    }
}

/* sub_43A63D(1, -1): New Game drops the level being played
 * (scene_release_level_resources_46E4A8) and game_init_46BEEB rebuilds the
 * hero and persona records and the ability flags, so nothing of a game
 * loaded or played before leaks into the new one. */
i32 menu_new_game(void) {
    if (state && state->current_level_id > 0) scene_unload_level();
    actor_desc_reset();                                   /* 0x46C10C..0x46C219 */
    actor_hero_desc_restore(state->first_perso);          /* 0x46C49B: the player again */
    memset(game_init_ability_bytes(), 0, 0xD2);           /* byte_4DCCC0 */
    menu_dial_log_load(NULL, 0);                          /* dword_4B787C = 0 */
    actor_new_game();
    lieu_set_room_state(0);                               /* dword_4B52E0 = 0 */
    return scene_load_level(state->first_room);
}

/*
 * menu_dispatch — central action router for both mouse and keyboard.
 * Called when selected_item is set. Routes action_code → state transitions
 * or pending flags. Resets selected_item to -1 to consume the event.
 * Pass 2: TRAILER and QUIT are wired; LOAD / OPTIONS / NEW_GAME are stubs.
 */
static void menu_dispatch(menu_t *menu) {
    if (menu->selected_item < 0 || menu->selected_item >= MAIN_MENU_ITEM_COUNT) {
        menu->selected_item = -1;
        return;
    }

    menu_action_e act = MAIN_MENU_ITEMS[menu->selected_item].action_code;
    const c8     *lbl = MAIN_MENU_ITEMS[menu->selected_item].label;
    print("menu: click %s action=%d\n", lbl, (i32)act);

    sfx_ui_click(CLICK_CONFIRM);                   /* 0x438D3E / 0x439301 */

    switch (act) {
        case MENU_ACTION_NEW_GAME:                 /* sub_43A63D(1, -1) */
            print("menu: starting new game (level=%d)\n", state->first_room);
            if (menu_new_game() == 0) {
                menu->state = MENU_STATE_LOADING;
                menu->game_running = 1;
            } else {
                print("menu: scene_load_level failed\n");
            }
            break;

        case MENU_ACTION_RESUME:                   /* var_C 7: leave the menu */
            if (!menu->game_running) break;
            /* process_mainmenu, LABEL_238: leaving with the hero's vie (+0xAC -> +0x84) at 0
             * or less, and no game loaded from FILES, runs sub_43A63D(-1, 1):
             * a new game instead of going back to the dead one. */
            if (g_player_entity && EDESC(g_player_entity) &&
                *(const i32 *)(EDESC(g_player_entity) + 0x84) <= 0) {
                print("menu: resume with the hero dead -> new game\n");
                if (menu_new_game() != 0) { print("menu: scene_load_level failed\n"); break; }
            }
            menu->state = MENU_STATE_LOADING;
            break;

        case MENU_ACTION_QUIT:                     /* var_C 8: open the DIAB box */
            menu->quit_box   = 1;
            menu->quit_hover = 1;                  /* 0x43A0A3: var_4AEC = 1 */
            break;

        case MENU_ACTION_FILES:
        case MENU_ACTION_PERSOS:
        case MENU_ACTION_SOUND:
        case MENU_ACTION_CINEMA:
        case MENU_ACTION_DIALOGUES:
            menu->pending = act;                   /* run by menu_render */
            break;

        default:
            print("menu: unhandled action=%d\n", (i32)act);
            break;
    }

    menu->selected_item = -1;  /* consume */
}

/* process_input_event(vk) edge: consume the key so it fires once. */
static i32 menu_key(system_t *sys, i32 vk) {
    if (sys->actions[vk] != 1) return 0;
    sys->actions[vk] = 0;
    return 1;
}

/* The DIAB quit box (var_8 != 0, 0x438C0C): Left/Right pick no/yes, Enter or
 * a click confirms, Esc or "no" closes it, "yes" sets game_exit_code = 1. */
static void menu_quit_box_update(menu_t *menu, system_t *sys) {
    for (i32 i = 0; i < 2; i++)
        if (menu_item_hit(&QUIT_BOX_ITEMS[i], sys->motion_x, sys->motion_y)) menu->quit_hover = i;
    if (menu_key(sys, 37) && menu->quit_hover == 1) { menu->quit_hover = 0; sfx_ui_click(CLICK_MOVE); }
    if (menu_key(sys, 39) && menu->quit_hover == 0) { menu->quit_hover = 1; sfx_ui_click(CLICK_MOVE); }

    i32 pick = 0;                                   /* var_C: 1 no, 2 yes */
    if (sys->mouse_left == 2) {
        sys->mouse_left = 1;
        for (i32 i = 0; i < 2; i++)
            if (menu_item_hit(&QUIT_BOX_ITEMS[i], sys->motion_x, sys->motion_y)) pick = i + 1;
    }
    if (menu_key(sys, 13)) pick = menu->quit_hover + 1;
    if (menu_key(sys, 27)) pick = 1;
    if (!pick) return;
    sfx_ui_click(CLICK_CONFIRM);                    /* 0x438E3F */
    menu->quit_box = 0;
    menu->hovered_item = MENU_DEFAULT_ITEM;         /* var_4AEC = 6 */
    menu->dirty = 1;
    if (pick == 2) menu->state = MENU_STATE_QUIT;   /* game_exit_code = 1 */
}

/* Keyboard moves on the 3 x 2 + centre + quit layout (0x438F2E..0x439289):
 *   0 3        Left/Right swap columns, the centre (6) and quit (7)
 *   1 6 4      sit between them; Up/Down walk a column, Down from a
 *   2 7 5      column's last button or the centre goes to quit. */
static i32 menu_nav(i32 idx, i32 vk) {
    switch (vk) {
    case 37:                                        /* left */
        if (idx == 3 || idx == 4) return idx - 3;
        if (idx == 6 || idx == 7) return 2;
        if (idx == 5) return 6;
        return idx;
    case 39:                                        /* right */
        if (idx == 0 || idx == 1) return idx + 3;
        if (idx == 6 || idx == 7) return 5;
        if (idx == 2) return 6;
        return idx;
    case 38:                                        /* up */
        if (idx == 7) return 6;
        if (idx == 0 || idx == 3 || idx == 6) return idx;
        return idx - 1;
    case 40:                                        /* down */
        if (idx == 2 || idx == 5 || idx == 6) return 7;
        if (idx == 7) return idx;
        return (idx + 1) % 7;
    }
    return idx;
}

// 00437EB7 (update phase — inner loop body)
void menu_update(menu_t *menu, system_t *sys) {
    if (menu->state != MENU_STATE_MAIN) return;
    /* The original runs the intro in blocking loops: no input until done. */
    if (g_intro_on) { if (sys->mouse_left == 2) sys->mouse_left = 0; return; }

    if (menu->startup_frames_remaining > 0) {
        /* Cocoa sends a synthetic click when the window gains focus. */
        menu->startup_frames_remaining--;
        if (sys->mouse_left == 2) sys->mouse_left = 0;
    }
    if (menu->quit_box) { menu_quit_box_update(menu, sys); return; }

    i32 prev_hovered = menu->hovered_item;

    /* sub_43F7BD: hover follows the mouse; the last hit stays selected. */
    for (i32 i = 0; i < MAIN_MENU_ITEM_COUNT; i++)
        if (menu_item_hit(&MAIN_MENU_ITEMS[i], sys->motion_x, sys->motion_y)) {
            menu->hovered_item = i;
            if (sys->mouse_left == 2) {
                sys->mouse_left = 1;
                menu->selected_item = i;
                menu_dispatch(menu);
                return;
            }
            break;
        }

    static const i32 arrows[4] = { 37, 38, 39, 40 };
    for (i32 k = 0; k < 4; k++)
        if (menu_key(sys, arrows[k])) {
            i32 next = menu_nav(menu->hovered_item, arrows[k]);
            if (next != menu->hovered_item) sfx_ui_click(CLICK_MOVE);
            menu->hovered_item = next;
        }

    if (menu_key(sys, 13)) {
        menu->selected_item = menu->hovered_item;
        menu_dispatch(menu);
        return;
    }
    /* Esc never quits directly: var_C = 8 opens the quit box (0x439378). */
    if (menu_key(sys, 27)) {
        sfx_ui_click(CLICK_MOVE);                   /* 0x43936B */
        menu->quit_box   = 1;
        menu->quit_hover = 1;
        return;
    }

    if (menu_key(sys, 111)) menu_screenshot(sys);   /* F12 */

    if (menu->hovered_item != prev_hovered) menu->dirty = 1;
}

/* process_mainmenu runs its reveal on every entry, from the game too. */
void menu_intro_restart(void) {
    if (!g_intro_ready) return;
    g_intro_from_game = 1;
    g_intro_on = 1;
    g_intro_t0 = 0;
}

// 00437EB7 (render phase — draw_image + text overlay)
void menu_render(menu_t *menu, system_t *sys) {
    /* Sub-screens are modal; they draw over the frame buffer and the menu
     * is redrawn from scratch when they return. */
    if (menu->pending) {
        menu_action_e act = (menu_action_e)menu->pending;
        menu->pending = MENU_ACTION_NONE;
        switch (act) {
        case MENU_ACTION_FILES:
            if (menu_files_run()) { menu->state = MENU_STATE_LOADING; menu->game_running = 1; }
            break;
        case MENU_ACTION_PERSOS:    menu_persos_run(); break;
        case MENU_ACTION_SOUND:     menu_sound_run();  break;
        case MENU_ACTION_CINEMA:    menu_cine_run();   break;
        case MENU_ACTION_DIALOGUES: menu_dial_run();   break;
        default: break;
        }
        menu->dirty = 1;
        if (menu->state != MENU_STATE_MAIN) return;
    }

    /* Backdrop blit — mirrors:
     *   draw_image(game_context, var_4C78, 0,0, 640,480, 0,0)
     *   followed by draw_image(game_context, graphics_context, ...)
     * We replicate the Slice A per-frame blit here so ls_main can delegate. */
    extern state_t *state;  /* defined in main.c */

    u32 *fb   = state->graphic.front_buffer;
    i32  fb_w = state->graphic.width;
    i32  fb_h = state->graphic.height;

    if (menu->backdrop_bmap && menu->backdrop_palette && !g_intro_on) {
        i32 bmp_w = (i32)menu->backdrop_bmap->width;
        i32 bmp_h = menu->backdrop_bmap->height;
        i32 off_x = (fb_w > bmp_w) ? (fb_w - bmp_w) / 2 : 0;
        i32 off_y = (fb_h > bmp_h) ? (fb_h - bmp_h) / 2 : 0;
        blit_bmap_to_framebuffer(fb, fb_w, fb_h,
                                 menu->backdrop_bmap, menu->backdrop_palette,
                                 off_x, off_y);
    }

    if (intro_render(menu, fb, fb_w, fb_h)) return;

    /* Blit MENU_<lang>.CIF overlay opaque — mirrors asm main-loop
     * draw_image(var_4C78 → game_context) which is a mode-0 (no colour key)
     * blit.  MENU sprite covers the full 640×480 after the intro fade
     * completes; MENUGEN is only visible during the reveal transition.
     * We patched the sprite's index-0 pixels to index 1 at load time (see
     * menu_init), so a non-masked blit produces the same steady-state look
     * as the original engine's post-fade state. */
    if (menu->overlay_bmap && menu->overlay_bmap->pixels) {
        const u8 *opal = menu->overlay_bmap->palette
                         ? menu->overlay_bmap->palette
                         : menu->backdrop_palette;
        if (opal) {
            blit_bmap_to_framebuffer(fb, fb_w, fb_h,
                                     menu->overlay_bmap, opal,
                                     0, 0);
        }
    }

    /* Text overlay — rendered only when the real sprite overlay is absent.
     * When overlay_bmap is loaded, the sprite IS the text so we skip labels.
     * Highlighted item renders in YELLOW, others in WHITE (fallback only). */
    if (!menu->overlay_bmap) {
        for (i32 i = 0; i < MAIN_MENU_ITEM_COUNT; i++) {
            const menu_item_t *item = &MAIN_MENU_ITEMS[i];
            u32 colour = (i == menu->hovered_item) ? COLOR_YELLOW : COLOR_WHITE;
            draw_text_at(font_handle, item->x, item->y, item->label, colour);
        }
    }

    /* Quit box (0x43A0A3): the menu picture is darkened through the shade
     * table, then DIAB_<lang>.CIF (DIABOITE.GIF fallback) is pasted at
     * (163,184). */
    if (menu->quit_box) {
        for (i32 i = 0; i < fb_w * fb_h; i++) fb[i] = 0xFF000000u | ((fb[i] >> 1) & 0x7F7F7F);
        if (!g_diab_bmap) {
            i32 lang = (state && state->language_id > 0) ? state->language_id : 1;
            c8 path[64];
            snprintf(path, sizeof(path), "DATAS>MENUS>DIAB_%d.GIF", lang);
            g_diab_bmap = game_init_load_cursor(path);
            if (!g_diab_bmap) g_diab_bmap = game_init_load_cursor("DATAS>MENUS>DIABOITE.GIF");
        }
        if (g_diab_bmap && g_diab_bmap->pixels) {
            const u8 *pal = g_diab_bmap->palette ? g_diab_bmap->palette : menu->backdrop_palette;
            if (pal)
                blit_bmap_subrect_masked(fb, fb_w, fb_h, g_diab_bmap, pal,
                                         0, 0, QUIT_BOX_W, QUIT_BOX_H,
                                         QUIT_BOX_X, QUIT_BOX_Y, 0xFF /* opaque */);
        }
    }

    /* GENICO hover icon (overlay_cursor_image, 0x438B44 / 0x438C07): the
     * selected button's sub-rect of the sheet, from var_4AE0 or, with the
     * quit box up, var_4B40. Sprites carry their own palette. */
    const menu_item_t *hitem = NULL;
    if (menu->quit_box)
        hitem = &QUIT_BOX_ITEMS[menu->quit_hover ? 1 : 0];
    else if (menu->hovered_item >= 0 && menu->hovered_item < MAIN_MENU_ITEM_COUNT)
        hitem = &MAIN_MENU_ITEMS[menu->hovered_item];
    if (hitem && menu->genico_bmap && menu->genico_bmap->pixels) {
        const u8 *pal = menu->genico_bmap->palette
                        ? menu->genico_bmap->palette
                        : menu->backdrop_palette;
        if (pal)
            blit_bmap_subrect_masked(fb, fb_w, fb_h, menu->genico_bmap, pal,
                                     hitem->src_x, hitem->src_y, hitem->w, hitem->h,
                                     hitem->x, hitem->y, 0 /* index 0 = transparent */);
    }

    /* Mouse cursor — CURS128.CIF is a 65×35 sheet holding TWO cursor shapes
     * side-by-side. Asm process_mainmenu_437EB7+2351/+237E picks the crop:
     *   var_4AF0 != 0 (hovering a menu item) → src rect (0, 0, 29, 32)
     *   var_4AF0 == 0 (idle)                 → src rect (30, 0, 32, 32)
     * Previously we blit the entire sheet, so both cursors rendered as one
     * garbled sprite next to the pointer.  Blit only the current shape. */
    i32 mx = sys->motion_x;
    i32 my = sys->motion_y;
    if (menu->cursor_bmap && menu->cursor_bmap->pixels) {
        const u8 *cpal = menu->cursor_bmap->palette
                         ? menu->cursor_bmap->palette
                         : menu->backdrop_palette;
        if (cpal) {
            /* var_4AF0: is the mouse over a button right now? */
            i32 over = 0;
            const menu_item_t *tbl = menu->quit_box ? QUIT_BOX_ITEMS : MAIN_MENU_ITEMS;
            i32 n = menu->quit_box ? 2 : MAIN_MENU_ITEM_COUNT;
            for (i32 i = 0; i < n; i++) over |= menu_item_hit(&tbl[i], mx, my);
            i32 cur_sx, cur_sw;
            if (over) {
                cur_sx = 0;  cur_sw = 29;   /* "over-item" cursor */
            } else {
                cur_sx = 30; cur_sw = 32;   /* "idle" cursor */
            }
            blit_bmap_subrect_masked(fb, fb_w, fb_h,
                                     menu->cursor_bmap, cpal,
                                     cur_sx, 0, cur_sw, 32,
                                     mx, my, 0 /* index 0 = transparent */);
        }
    }

    /* Log render once per dirty cycle (hover state change gate).
     * hovered_item may be -1 when the cursor sits outside every hitbox, so
     * guard the array access — printing (idx=-1, label=<none>) is fine. */
    if (menu->dirty) {
        const c8 *lbl = (menu->hovered_item >= 0 &&
                         menu->hovered_item < MAIN_MENU_ITEM_COUNT)
                        ? MAIN_MENU_ITEMS[menu->hovered_item].label
                        : "<none>";
        print("menu: render items=%d hovered=%d (%s)\n",
              MAIN_MENU_ITEM_COUNT, menu->hovered_item, lbl);
        menu->dirty = 0;
    }
}

// 00437EB7
i32 process_mainmenu(menu_t *menu) {
    /* Returns the current menu state as i32 (0=MAIN, 2=QUIT) so ls_main
     * can break the loop. selected_item is consumed by menu_dispatch in
     * menu_update, so only the state is reported here. */

    /* Release cursor bmaps on QUIT (state transitions away from MAIN).
     * menu_release() handles the click sfx; cursors need explicit cleanup here
     * because menu_release() doesn't have a menu_t pointer. */
    if (menu->state == MENU_STATE_QUIT) {
        menu_release_cursors(menu);
    }

    return (i32)menu->state;
}
