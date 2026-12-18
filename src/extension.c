/*
 * extension.c — the side bands' picture. See extension.h; the pack is made
 * by tools/extension_pack.py, whose header describes the format.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsys/common.h"
#include "state.h"
#include "extension.h"
#include "view.h"

typedef struct {
    c8  name[13];
    i32 sw, h;
    const u8 *f[2], *z[2];          /* left, right */
} ext_shot_t;

static u8         *s_pack;
static ext_shot_t *s_shots;
static i32         s_count;
static i32         s_tried;
static const ext_shot_t *s_cur;

static u32 rd32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static u32 rd16(const u8 *p) { return p[0] | p[1] << 8; }

static void ext_open(void) {
    s_tried = 1;
    c8 path[512];
    const c8 *env = getenv("DKE_EXTENSION");
    if (env) snprintf(path, sizeof(path), "%s", env);
    else snprintf(path, sizeof(path), "%s/extension.pak", (state && state->game_path) ? state->game_path : ".");
    FILE *f = fopen(path, "rb");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    u8 *d = n > 12 ? (u8 *)malloc((size_t)n) : NULL;
    if (!d || fread(d, 1, (size_t)n, f) != (size_t)n || memcmp(d, "DKEX", 4) || rd32(d + 4) != 1) {
        free(d);
        fclose(f);
        print("extension: %s is not a version 1 pack\n", path);
        return;
    }
    fclose(f);
    u32 count = rd32(d + 8);
    if (count > 4096 || 12 + 20 * (u64)count > (u64)n) { free(d); return; }
    s_shots = (ext_shot_t *)calloc(count ? count : 1, sizeof(ext_shot_t));
    if (!s_shots) { free(d); return; }
    for (u32 i = 0; i < count; i++) {
        const u8 *e = d + 12 + 20 * i;
        ext_shot_t *s = &s_shots[s_count];
        memcpy(s->name, e, 12);
        s->name[12] = 0;
        s->sw = (i32)rd16(e + 12);
        s->h = (i32)rd16(e + 14);
        u64 off = rd32(e + 16), sz = (u64)s->sw * s->h;
        if (s->sw <= 0 || s->h != 480 || off + 4 * sz > (u64)n) continue;
        for (i32 k = 0; k < 2; k++) {
            s->f[k] = d + off + k * sz;
            s->z[k] = d + off + (2 + k) * sz;
        }
        s_count++;
    }
    s_pack = d;
    print("extension: %s, %d shots\n", path, s_count);
}

void ext_select(i32 level, c8 light, i32 camera) {
    if (!s_tried) ext_open();
    c8 name[16];
    snprintf(name, sizeof(name), "L%02d%cC%d", level, light, camera);
    s_cur = NULL;
    for (i32 i = 0; i < s_count; i++)
        if (!strcmp(s_shots[i].name, name)) { s_cur = &s_shots[i]; break; }
}

/* Strip column of a band pixel at frame x: the strips are as wide as the
 * widest view (16:9), a narrower one shows their inner part. */
static const u8 *band(const u8 *const pics[2], i32 x, i32 y) {
    i32 ox = view_ox(), sw = s_cur->sw;
    if (y < 0 || y >= s_cur->h) return NULL;
    if (x < ox) {
        i32 c = sw - (ox - x);
        return c >= 0 ? &pics[0][y * sw + c] : NULL;
    }
    i32 c = x - ox - VIEW_BASE_W;
    return (c >= 0 && c < sw) ? &pics[1][y * sw + c] : NULL;
}

i32 ext_draw(u32 *fb, i32 fw, i32 fh, const u8 *pal) {
    i32 ox = view_ox();
    if (!s_cur || !fb || !pal || ox <= 0) return 0;
    for (i32 y = 0; y < fh; y++)
        for (i32 x = 0; x < fw; x++) {
            if (x == ox) x = ox + VIEW_BASE_W;
            if (x >= fw) break;
            const u8 *p = band(s_cur->f, x, y);
            u32 c = 0xFF000000u;
            if (p) c |= (u32)pal[3 * *p + 2] << 16 | (u32)pal[3 * *p + 1] << 8 | pal[3 * *p];
            fb[y * fw + x] = c;
        }
    return 1;
}

i32 ext_depth(i32 x, i32 y) {
    if (!s_cur) return 0;
    i32 ox = view_ox();
    if (x >= ox && x < ox + VIEW_BASE_W) return 0;
    const u8 *p = band(s_cur->z, x, y);
    return p ? *p : 0;
}
