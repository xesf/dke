/*
 * web.c — browser backend (Emscripten).
 *
 *   loops  the engine keeps its blocking loops: the build uses ASYNCIFY, and
 *          ls_delay and, every few milliseconds, ls_update_events hand control
 *          back to the browser, so the page keeps drawing and taking input
 *   video  the 640x480 frame goes to a canvas
 *   input  the page reports keys, mouse and gamepad through the web_*
 *          exports; ls_update_events applies them (keys.h, pad.c)
 *   sound  a ring buffer the page's audio node reads (web_audio_read). There
 *          are no threads: the mixer steps in ls_update_events and ls_delay
 *   files  the game is too big for memory. The page keeps it in IndexedDB and
 *          gives MEMFS one empty file per game file, with its size. fopen is
 *          wrapped: opening a file fetches it first, and the page drops the
 *          least recently used ones. A file written is stored again when it
 *          is closed. Names are upper case here, so case never matters.
 */

#include <ctype.h>
#include <emscripten.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "gamma.h"
#include "envfx.h"
#include "sfx.h"
#include "../system.h"
#include "../common.h"
#include "../keys.h"
#include "../pad.h"
#include "../vclock.h"
#include "../audio/audio.h"

#define YIELD_MS 8.0        /* a yield costs a few milliseconds of its own */

static u32   *s_surface;
static double s_last_yield;
static keys_t s_keys;

/* ---- files --------------------------------------------------------------- */

FILE *__real_fopen(const char *path, const char *mode);
int   __real_fclose(FILE *f);
int   __real_stat(const char *path, struct stat *st);
int   __real_access(const char *path, int mode);

/* The game folder is mounted at /DATA, all names in capitals. */
static const char *upper_path(const char *in, char *out, size_t cap) {
    size_t n = strlen(in);
    if (n >= cap) return in;
    for (size_t i = 0; i <= n; i++) out[i] = (char)toupper((unsigned char)in[i]);
    return out;
}

/* 1 when the page has to fetch the file first (it is a game file and its
 * bytes are not in memory). */
EM_JS(int, web_file_absent, (const char *path), {
    return Module.dkeFiles ? Module.dkeFiles.absent(UTF8ToString(path)) : 0;
});
EM_ASYNC_JS(void, web_file_fetch, (const char *path), {
    await Module.dkeFiles.fetch(UTF8ToString(path));
});
EM_JS(void, web_file_written, (const char *path), {
    if (Module.dkeFiles) Module.dkeFiles.written(UTF8ToString(path));
});

#define MAX_WRITERS 8
static struct { FILE *f; char path[256]; } s_writers[MAX_WRITERS];

FILE *__wrap_fopen(const char *path, const char *mode) {
    char buf[1024];
    path = upper_path(path, buf, sizeof(buf));
    if (mode[0] != 'w' && web_file_absent(path)) web_file_fetch(path);
    FILE *f = __real_fopen(path, mode);
    if (f && (mode[0] != 'r' || strchr(mode, '+')))
        for (i32 i = 0; i < MAX_WRITERS; i++)
            if (!s_writers[i].f) {
                s_writers[i].f = f;
                snprintf(s_writers[i].path, sizeof(s_writers[i].path), "%s", path);
                break;
            }
    return f;
}
int __wrap_fclose(FILE *f) {
    int r = __real_fclose(f);
    for (i32 i = 0; i < MAX_WRITERS; i++)
        if (s_writers[i].f == f) {
            s_writers[i].f = NULL;
            web_file_written(s_writers[i].path);
        }
    return r;
}
int __wrap_stat(const char *path, struct stat *st) {
    char buf[1024];
    return __real_stat(upper_path(path, buf, sizeof(buf)), st);
}
int __wrap_access(const char *path, int mode) {
    char buf[1024];
    return __real_access(upper_path(path, buf, sizeof(buf)), mode);
}

/* Emscripten builds the C environment once; the page sets options here. */
EMSCRIPTEN_KEEPALIVE void web_setenv(const char *name, const char *value) {
    setenv(name, value, 1);
}

/* ---- system -------------------------------------------------------------- */

i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    system->quit = false;
    system->width = width;
    system->height = height;
    system->bpp = (i16)bpp;
    s_surface = (u32 *)calloc((size_t)width * height, sizeof(u32));
    if (!s_surface) return 0;
    EM_ASM({ Module.dkeVideo($0, $1); }, width, height);
    ls_set_title(system, system->title);
    return 1;
}

static void yield(double ms) {
    emscripten_sleep((unsigned)ms);
    s_last_yield = emscripten_get_now();
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    return (u32)emscripten_get_now();
}

void ls_delay(u32 ms) {
    if (vclock_active()) { vclock_advance(ms); return; }
    double end = emscripten_get_now() + ms, left = ms;
    do {
        sfx_thread_step();
        yield(left > 20 ? 20 : left);
        left = end - emscripten_get_now();
    } while (left > 1);
}

void ls_set_title(system_t *system, c8 *title) {
    (void)system;
    if (title) EM_ASM({ document.title = UTF8ToString($0); }, title);
}

void ls_release(system_t *system) {
    (void)system;
    free(s_surface);
    s_surface = NULL;
    EM_ASM({ if (Module.dkeQuit) Module.dkeQuit(); });
}

/* ---- input --------------------------------------------------------------- */

#define EVENT_QUEUE 128
typedef struct { i32 kind, a, b; } web_event_t;      /* kind: 1 key, 2 button, 3 move, 4 blur, 5 quit */
static web_event_t s_ev[EVENT_QUEUE];
static i32 s_ev_head, s_ev_tail;
static pad_t s_pad;

EMSCRIPTEN_KEEPALIVE void web_event(int kind, int a, int b) {
    i32 next = (s_ev_tail + 1) % EVENT_QUEUE;
    if (next == s_ev_head) return;
    s_ev[s_ev_tail].kind = kind;
    s_ev[s_ev_tail].a = a;
    s_ev[s_ev_tail].b = b;
    s_ev_tail = next;
}

/* mask: bit n = PAD_* button n (pad.h) */
EMSCRIPTEN_KEEPALIVE void web_pad(int mask, float lx, float ly, float rx, float ry) {
    for (i32 i = 0; i < PAD_BUTTONS; i++) s_pad.b[i] = (u8)((mask >> i) & 1);
    s_pad.lx = lx; s_pad.ly = ly;
    s_pad.rx = rx; s_pad.ry = ry;
}

void ls_update_events(system_t *system) {
    if (!vclock_active()) {
        sfx_thread_step();
        if (emscripten_get_now() - s_last_yield >= YIELD_MS) yield(0);
    } else if (emscripten_get_now() - s_last_yield >= 100.0) {
        yield(0);
    }
    keys_frame(system, &s_keys);
    while (s_ev_head != s_ev_tail) {
        web_event_t e = s_ev[s_ev_head];
        s_ev_head = (s_ev_head + 1) % EVENT_QUEUE;
        switch (e.kind) {
            case 1: keys_event(system, &s_keys, e.a, e.b); break;
            case 2: if (e.a >= 0 && e.a < 3) keys_mouse(system, &s_keys, e.a, e.b); break;
            case 3: system->motion_x = e.a; system->motion_y = e.b; break;
            case 4: keys_release_all(system, &s_keys); break;
            case 5: system->quit = true; break;
        }
    }
    pad_update(system, &s_pad, ls_tick());
}

/* ---- video --------------------------------------------------------------- */

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!s_surface || !front_buffer) return;
    i32 n = system->width * system->height;
    memcpy(s_surface, front_buffer, (size_t)n * sizeof(u32));
    envfx_apply_pixels(s_surface, n);
    gamma_apply_pixels(s_surface, n);
    for (i32 i = 0; i < n; i++) s_surface[i] |= 0xFF000000u;     /* the canvas has alpha */
}

void ls_flip(system_t *system) {
    if (s_surface)
        EM_ASM({ Module.dkeFrame(HEAPU8.subarray($0, $0 + $1)); }, s_surface,
               system->width * system->height * 4);
}

/* ---- audio --------------------------------------------------------------- */

#define RING_BYTES (1 << 18)
static u8  s_ring[RING_BYTES];
static i32 s_r, s_w, s_audio_open;

static i32 ring_used(void) { return (s_w - s_r + RING_BYTES) % RING_BYTES; }

/* The page's audio node asks for a block of stereo i16 frames. */
EMSCRIPTEN_KEEPALIVE void web_audio_read(u8 *dst, int bytes) {
    i32 have = ring_used(), take = have < bytes ? have : bytes;
    for (i32 i = 0; i < take; i++) { dst[i] = s_ring[s_r]; s_r = (s_r + 1) % RING_BYTES; }
    memset(dst + take, 0, (size_t)(bytes - take));
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    (void)channels; (void)bit_depth;                 /* the engine opens stereo i16 */
    if (!s_audio_open)
        s_audio_open = EM_ASM_INT({ return Module.dkeAudio ? Module.dkeAudio($0) : 0; }, sample_rate);
    return true;                                     /* without a device the game runs silent */
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    if (!s_audio_open) return bytes;
    if (!pcm || bytes <= 0) return 0;
    i32 room = (RING_BYTES - 1 - ring_used()) & ~3;
    if (bytes > room) bytes = room;
    const u8 *src = (const u8 *)pcm;
    for (i32 i = 0; i < bytes; i++) { s_ring[s_w] = src[i]; s_w = (s_w + 1) % RING_BYTES; }
    return bytes;
}

i32 ls_platform_audio_queued(void) { return s_audio_open ? ring_used() : -1; }

void ls_platform_audio_close(void) { s_r = s_w = 0; }
