/*
 * psp.c — PlayStation Portable backend (pspdev), built by `make psp`.
 *
 *   video  the GE scales the 640x480 frame to 362x272, 4:3 in the middle of
 *          the 480x272 screen, in 64 pixel columns (a texture ends at 512)
 *   input  buttons and the analog stick through the shared layout
 *          (libsys/pad.c); see pad_poll for the two shoulder buttons
 *   sound  one 44.1 kHz stereo channel, each frame played twice, fed by a
 *          thread from the ring the engine pushes into
 *
 * The game files sit next to EBOOT.PBP. The engine needs the 64 MB of a
 * PSP-2000 or later. Settings other systems take from the environment
 * (DKE_...) are read from dke.env, one NAME=value per line.
 */

/* psptypes.h has a u32 of its own, a long: keep it apart from common.h's. */
#define u32 psp_u32
#include <pspaudio.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <pspge.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <psppower.h>
#undef u32
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gamma.h"
#include "envfx.h"
#include "../frame_diff.h"
#include "../system.h"
#include "../common.h"
#include "../pad.h"
#include "../vclock.h"
#include "../audio/audio.h"

PSP_MODULE_INFO("DKE", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_MAIN_THREAD_STACK_SIZE_KB(1024);
PSP_HEAP_SIZE_KB(-1024);                /* all but 1 MB, for the threads */

#define SCREEN_W 480
#define SCREEN_H 272
#define STRIDE   512
#define FB_BYTES (STRIDE * SCREEN_H * 4)

static unsigned int __attribute__((aligned(16))) s_list[4096];
static u32 *s_surface;                  /* corrected copy of the frame, the texture */
static frame_diff_t s_diff;
static int  s_back;
static volatile int s_exit;
static volatile u32 s_blocks, s_short;     /* sound blocks played, and those the ring could not fill */

/* ---- system -------------------------------------------------------------- */

static int exit_callback(int a, int b, void *c) { (void)a; (void)b; (void)c; s_exit = 1; return 0; }
static int callback_thread(SceSize n, void *p) {
    (void)n; (void)p;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("dke exit", exit_callback, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

/* Before main: the engine reads some settings before the window opens. */
__attribute__((constructor)) static void read_env(void) {
    char line[256];
    FILE *f = fopen("dke.env", "r");
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        setenv(line, eq + 1, 1);
    }
    fclose(f);
    if (getenv("DKE_LOG")) {            /* the console has nowhere else to print */
        freopen(getenv("DKE_LOG"), "w", stdout);
        setvbuf(stdout, NULL, _IOLBF, 1024);
    }
}

i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    system->quit = false;
    system->width = width;
    system->height = height;
    system->bpp = (i16)bpp;
    scePowerSetClockFrequency(333, 333, 166);
    s_surface = (u32 *)memalign(64, (size_t)width * height * sizeof(u32));
    if (!s_surface) return 0;
    memset(s_surface, 0, (size_t)width * height * sizeof(u32));

    SceUID t = sceKernelCreateThread("dke callbacks", callback_thread, 0x11, 0xFA0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);

    sceGuInit();
    sceGuStart(GU_DIRECT, s_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, STRIDE);
    sceGuDispBuffer(SCREEN_W, SCREEN_H, (void *)FB_BYTES, STRIDE);
    sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
    sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClearColor(0);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    return 1;
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    return (u32)(sceKernelGetSystemTimeWide() / 1000);
}

void ls_delay(u32 ms) {
    if (vclock_active()) { vclock_advance(ms); return; }
    sceKernelDelayThread(ms * 1000);
}

void ls_set_title(system_t *system, c8 *title) { (void)system; (void)title; }

void ls_release(system_t *system) {
    (void)system;
    struct mallinfo m = mallinfo();
    printf("psp: %u ms, %d KB in use of %d KB taken, %u audio blocks, %u short\n",
           (u32)(sceKernelGetSystemTimeWide() / 1000), (int)(m.uordblks / 1024), (int)(m.arena / 1024),
           s_blocks, s_short);
    ls_platform_audio_close();
    sceGuTerm();
    free(s_surface);
    s_surface = NULL;
    fflush(stdout);
    sceKernelExitGame();
}

/* ---- input --------------------------------------------------------------- */

/* L and R take the L2 / R2 part of the layout, run and attack, as on the
 * Vita. Select held with a face button is a hotkey item: 1-4, or 5-8 with R.
 * Select itself (pause, on release) and Select + Start / L go to pad.c. */
void ls_update_events(system_t *system) {
    static int was_select, used, pulse;
    SceCtrlData d;
    pad_t p;
    if (s_exit) system->quit = true;
    memset(&d, 0, sizeof(d));
    memset(&p, 0, sizeof(p));
    sceCtrlPeekBufferPositive(&d, 1);
    unsigned b = d.Buttons;
    int select = (b & PSP_CTRL_SELECT) != 0;
    int face = (b & (PSP_CTRL_CROSS | PSP_CTRL_CIRCLE | PSP_CTRL_SQUARE | PSP_CTRL_TRIANGLE)) != 0;

    p.b[PAD_SOUTH] = (b & PSP_CTRL_CROSS) != 0;
    p.b[PAD_EAST]  = (b & PSP_CTRL_CIRCLE) != 0;
    p.b[PAD_WEST]  = (b & PSP_CTRL_SQUARE) != 0;
    p.b[PAD_NORTH] = (b & PSP_CTRL_TRIANGLE) != 0;
    p.b[PAD_L2]    = (b & PSP_CTRL_LTRIGGER) != 0;
    p.b[PAD_R2]    = (b & PSP_CTRL_RTRIGGER) != 0;
    p.b[PAD_START] = (b & PSP_CTRL_START) != 0;
    p.b[PAD_UP]    = (b & PSP_CTRL_UP) != 0;
    p.b[PAD_DOWN]  = (b & PSP_CTRL_DOWN) != 0;
    p.b[PAD_LEFT]  = (b & PSP_CTRL_LEFT) != 0;
    p.b[PAD_RIGHT] = (b & PSP_CTRL_RIGHT) != 0;

    if (select && face) {
        used = 1;
        p.b[p.b[PAD_R2] ? PAD_R1 : PAD_L1] = 1;
        p.b[PAD_R2] = 0;
    } else if (select && (p.b[PAD_START] || p.b[PAD_L2])) {
        used = 1;
        p.b[PAD_SELECT] = 1;
    } else if (!select) {
        if (was_select && !used) pulse = 2;          /* a tap: press it now, then let go */
        used = 0;
        if (pulse > 0) { p.b[PAD_SELECT] = 1; pulse--; }
    }
    was_select = select;

    p.lx = ((int)d.Lx - 128) / 128.0f;
    p.ly = ((int)d.Ly - 128) / 128.0f;
    pad_update(system, &p, ls_tick());
}

/* ---- video --------------------------------------------------------------- */

typedef struct { unsigned short u, v; short x, y, z; } vertex_t;

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!s_surface || !front_buffer) return;
    frame_diff_update(&s_diff, s_surface, front_buffer, system->width, system->height);
    sceKernelDcacheWritebackAll();                  /* the GE reads memory, not the cache */
}

void ls_flip(system_t *system) {
    const int w = system->width, h = system->height;
    const int out_w = SCREEN_H * w / h, out_x = (SCREEN_W - out_w) / 2;
    if (!s_surface) return;
    sceGuStart(GU_DIRECT, s_list);
    sceGuDrawBufferList(GU_PSM_8888, (void *)(s_back ? FB_BYTES : 0), STRIDE);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuTexMode(GU_PSM_8888, 0, 0, GU_FALSE);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
    for (int x = 0; x < w; x += 64) {
        vertex_t *v = (vertex_t *)sceGuGetMemory(2 * sizeof(vertex_t));
        v[0].u = 0;
        v[0].v = 0;
        v[0].x = (short)(out_x + x * out_w / w);
        v[0].y = 0;
        v[0].z = 0;
        v[1].u = 64;
        v[1].v = (unsigned short)h;
        v[1].x = (short)(out_x + (x + 64) * out_w / w);
        v[1].y = SCREEN_H;
        v[1].z = 0;
        sceGuTexImage(0, 128, 512, w, s_surface + x);
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_16BIT | GU_VERTEX_16BIT | GU_TRANSFORM_2D, 2, NULL, v);
    }
    sceGuFinish();
    sceGuSync(0, 0);
    /* Faster than the screen: wait for it. Slower: show the frame at once. */
    static u32 last_ms;
    u32 now = (u32)(sceKernelGetSystemTimeWide() / 1000);
    if (now - last_ms < 16) sceDisplayWaitVblankStart();
    last_ms = now;
    sceGuSwapBuffers();
    s_back ^= 1;
}

/* ---- audio --------------------------------------------------------------- */

#define AUDIO_FRAMES 1024                   /* at 44.1 kHz: half as many of the engine's */
#define RING_BYTES   (1 << 16)

static u8           s_ring[RING_BYTES];
static volatile int s_r, s_w;               /* one writer, one reader */
static int          s_channel = -1;
static SceUID       s_thread = -1;
static volatile int s_running;

static int ring_used(void) { return (s_w - s_r + RING_BYTES) % RING_BYTES; }

static int audio_thread(SceSize n, void *arg) {
    static u32 __attribute__((aligned(64))) buf[2][AUDIO_FRAMES];
    int which = 0;
    (void)n; (void)arg;
    while (s_running) {
        u32 *out = buf[which];
        int have = ring_used() / 4, r = s_r;
        for (int i = 0; i < AUDIO_FRAMES / 2; i++) {
            u32 frame = 0;
            if (i < have) { frame = *(u32 *)(s_ring + r); r = (r + 4) % RING_BYTES; }
            out[i * 2] = out[i * 2 + 1] = frame;
        }
        s_r = r;
        s_blocks++;
        if (have > 0 && have < AUDIO_FRAMES / 2) s_short++;
        sceAudioOutputBlocking(s_channel, PSP_AUDIO_VOLUME_MAX, out);
        which ^= 1;
    }
    return 0;
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    (void)sample_rate; (void)channels; (void)bit_depth;      /* 22050 Hz stereo i16 */
    if (s_channel >= 0) return true;
    s_channel = sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL, AUDIO_FRAMES, PSP_AUDIO_FORMAT_STEREO);
    if (s_channel < 0) return true;                          /* the game runs silent */
    s_running = 1;
    s_thread = sceKernelCreateThread("dke audio", audio_thread, 0x12, 0x4000, 0, NULL);
    if (s_thread < 0) { sceAudioChRelease(s_channel); s_channel = -1; return true; }
    sceKernelStartThread(s_thread, 0, NULL);
    return true;
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    if (s_channel < 0) return bytes;
    if (!pcm || bytes <= 0) return 0;
    int room = (RING_BYTES - 4 - ring_used()) & ~3, w = s_w;
    if (bytes > room) bytes = room;
    int first = RING_BYTES - w < bytes ? RING_BYTES - w : bytes;
    memcpy(s_ring + w, pcm, (size_t)first);
    memcpy(s_ring, (const u8 *)pcm + first, (size_t)(bytes - first));
    s_w = (w + bytes) % RING_BYTES;
    return bytes;
}

i32 ls_platform_audio_queued(void) { return s_channel < 0 ? -1 : ring_used(); }

void ls_platform_audio_close(void) {
    if (s_channel < 0) return;
    s_running = 0;
    sceKernelWaitThreadEnd(s_thread, NULL);
    sceKernelDeleteThread(s_thread);
    sceAudioChRelease(s_channel);
    s_channel = -1;
}
