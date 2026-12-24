/*
 * subtitle.c — in-game dialogue subtitles (dkev.exe):
 *   sub_4166A0           @ 0x4166A0  wrap a line at 520 pixels
 *   update_display_state @ 0x416AC0  box and lines (also sub_416C10)
 *   sub_4168F0           @ 0x4168F0  one text line per row, 19 pixels apart
 *   sub_416950           @ 0x416950  string, colour by speaker kind
 *   sub_416320           @ 0x416320  one glyph, 8-bit mode 9
 *
 * The font is FONTE11 as sub_415FB0 builds it (game_init.c): a width per
 * character and 19 row bit masks. Mode 9 shades each glyph pixel through
 * palette_buffer, the GRD ramp stored level-major, at level 64 - row - col:
 * bright at the top left of a glyph, darker toward its bottom right.
 */
#include "subtitle.h"
#include "game_init.h"
#include <string.h>

#define FONT_H 19                                   /* dword_4D0A38 */

static i32 glyph_w(const i32 *g, u8 c) {
    return c < 255 ? g[3 * c + 2] : 0;              /* dword_4CFE4C[3 * c] */
}

i32 subtitle_wrap(const c8 *text, i32 width,
                  c8 lines[SUBTITLE_MAX_LINES][SUBTITLE_LINE_LEN]) {
    const i32 *g = game_init_font_glyphs();
    c8 tmp[SUBTITLE_MAX_LINES][SUBTITLE_LINE_LEN];
    if (!lines) lines = tmp;
    memset(lines, 0, sizeof(tmp));
    if (!text) return 1;
    /* The dialogue file's line breaks (CR LF runs) read as one space. */
    c8 buf[1024];
    i32 n = 0;
    for (const u8 *p = (const u8 *)text; *p && n < (i32)sizeof(buf) - 1; p++) {
        if (*p < 0x20) { if (n && buf[n - 1] != ' ') buf[n++] = ' '; continue; }
        buf[n++] = (c8)*p;
    }
    buf[n] = 0;
    i32 count = 1, col = 0, w = 0;
    const c8 *p = buf;
    while (*p) {
        if (col < SUBTITLE_LINE_LEN - 1) lines[count - 1][col++] = *p;
        w += glyph_w(g, (u8)*p++);
        if (w >= width && *p) {
            if (*p != ' ') {                        /* back to the last space */
                const c8 *q = p;
                i32 c = col;
                while (q > buf && q[-1] != ' ' && c > 0) { q--; c--; }
                if (c > 0) {                        /* a word longer than a line stays cut */
                    for (i32 k = c; k < col; k++) lines[count - 1][k] = 0;
                    p = q;
                    col = c;
                }
            } else {
                p++;
            }
            if (count < SUBTITLE_MAX_LINES) { count++; col = 0; }
            w = 0;
        }
    }
    return count;
}

/* sub_416320, 8-bit path, mode 9. */
static void draw_glyph(u32 *fb, i32 fb_w, i32 fb_h, u8 c, i32 x, i32 y, i32 colour,
                       const u8 *pal, const u8 *grd) {
    const i32 *g = game_init_font_glyphs();
    const u16 *mask = game_init_font_mask() + FONT_H * c;
    i32 gw = glyph_w(g, c);
    if (gw > 16) gw = 16;
    for (i32 row = 0; row < FONT_H; row++) {
        i32 py = y + row;
        if (py < 0 || py >= fb_h) continue;
        for (i32 col = 0; col < gw; col++) {
            if (!(mask[row] & (1u << col))) continue;
            i32 px = x + col;
            if (px < 0 || px >= fb_w) continue;
            i32 lv = 64 - row - col;                 /* palette_buffer[lv * 256 + colour] */
            if (lv > 63) lv = 63;
            if (lv < 0) lv = 0;
            i32 idx = grd ? grd[colour * 64 + lv] : colour;
            u32 rgb = pal ? (0xFF000000u | ((u32)pal[idx * 3 + 2] << 16) | ((u32)pal[idx * 3 + 1] << 8) | pal[idx * 3])
                          : 0xFFFFFFFFu;               /* fb pixels are 0xAABBGGRR */
            fb[py * fb_w + px] = rgb;
        }
    }
}

i32 subtitle_draw(u32 *fb, i32 fb_w, i32 fb_h, const c8 *text, i32 kind,
                  const u8 *pal, const u8 *grd) {
    if (!fb || !text) return 0;
    const i32 *g = game_init_font_glyphs();
    if (glyph_w(g, 'A') <= 0) return 0;              /* FONTE11 not loaded */
    c8 lines[SUBTITLE_MAX_LINES][SUBTITLE_LINE_LEN];
    i32 n = subtitle_wrap(text, 520, lines);
    i32 x0 = 72, x1 = 635, y1 = 460;
    i32 y0 = FONT_H * (-1 - n) + 460;                /* dword_5317BC */
    u32 black = pal ? (0xFF000000u | ((u32)pal[2] << 16) | ((u32)pal[1] << 8) | pal[0]) : 0xFF000000u;
    for (i32 y = y0 < 0 ? 0 : y0; y <= y1 && y < fb_h; y++)
        for (i32 x = x0; x <= x1 && x < fb_w; x++) fb[y * fb_w + x] = black;
    /* sub_416950: colour 206, or 152 / 237 for speaker kinds 4 / 5. */
    i32 colour = kind >= 4 ? (kind == 4 ? 152 : 237) : 206;
    for (i32 li = 0; li < n; li++) {
        i32 x = x0 + 5, y = y0 + 5 + FONT_H * li;
        for (const u8 *p = (const u8 *)lines[li]; *p; p++) {
            draw_glyph(fb, fb_w, fb_h, *p, x, y, colour, pal, grd);
            x += glyph_w(g, *p);
        }
    }
    return 1;
}

i32 subtitle_draw_movie(u32 *fb, i32 fb_w, i32 fb_h, const c8 *text, i32 y) {
    const i32 *g = game_init_font_glyphs();
    if (!fb || !text || glyph_w(g, 'A') <= 0) return 0;
    i32 w = 0;
    for (const u8 *p = (const u8 *)text; *p; p++) w += glyph_w(g, *p);
    i32 x = (fb_w - w) / 2;
    for (const u8 *p = (const u8 *)text; *p; p++) {
        draw_glyph(fb, fb_w, fb_h, *p, x, y, 0, NULL, NULL);   /* dword_4B2AB0: flat 0xFFFF */
        x += glyph_w(g, *p);
    }
    return 1;
}

i32 subtitle_draw_label(u32 *fb, i32 fb_w, i32 fb_h, const c8 *text, i32 cx, i32 y, u32 bgr) {
    const i32 *g = game_init_font_glyphs();
    if (!fb || !text || glyph_w(g, 'A') <= 0) return 0;
    const u8 pal[3] = { (u8)bgr, (u8)(bgr >> 8), (u8)(bgr >> 16) };
    i32 w = 0;
    for (const u8 *p = (const u8 *)text; *p; p++) w += glyph_w(g, *p);
    i32 x = cx - w / 2;
    for (const u8 *p = (const u8 *)text; *p; p++) {
        draw_glyph(fb, fb_w, fb_h, *p, x, y, 0, pal, NULL);
        x += glyph_w(g, *p);
    }
    return w;
}
