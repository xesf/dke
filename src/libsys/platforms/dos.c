/*
 * dos.c — MS-DOS backend, 32-bit protected mode (Open Watcom, DOS/32A),
 * built by `make dos`.
 *
 *   video  a 640x480 VESA 2.0 mode with a linear frame buffer, 16 bits like
 *          the original game, or 15, 32 or 24
 *   input  an INT 9 handler (set 1 scancodes to virtual keys) and the INT 33h
 *          mouse
 *   timer  the PIT at 1000 Hz, chained to the BIOS clock
 *   sound  a Sound Blaster 16 (BLASTER variable), 22050 Hz stereo; its
 *          interrupt refills the DMA buffer from the ring the engine pushes
 *          into. There are no threads: the mixer steps in ls_update_events
 *          and ls_delay
 */

#include <conio.h>
#include <dos.h>
#include <i86.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gamma.h"
#include "envfx.h"
#include "../frame_diff.h"
#include "sfx.h"
#include "../system.h"
#include "../common.h"
#include "../keys.h"
#include "../vclock.h"
#include "../audio/audio.h"

/* ---- real mode calls through DPMI ----------------------------------------- */

#pragma pack(push, 1)
typedef struct {
    u32 edi, esi, ebp, reserved, ebx, edx, ecx, eax;
    u16 flags, es, ds, fs, gs, ip, cs, sp, ss;
} rm_regs_t;

typedef struct {                        /* VBE mode information block */
    u16 attributes;
    u8  win[14];
    u16 pitch, width, height;
    u8  char_w, char_h, planes, bpp, banks, model, bank_kb, pages, reserved;
    u8  red_bits, red_pos, green_bits, green_pos, blue_bits, blue_pos, rsv_bits, rsv_pos, direct;
    u32 lfb;
    u8  rest[212];
} vbe_mode_t;
#pragma pack(pop)

/* Memory below 1 MB, for the BIOS and the DMA controller. */
static void *dos_alloc(u32 bytes, u16 *segment) {
    union REGS r;
    memset(&r, 0, sizeof(r));
    r.w.ax = 0x0100;
    r.w.bx = (unsigned short)((bytes + 15) >> 4);
    int386(0x31, &r, &r);
    if (r.w.cflag) return NULL;
    if (segment) *segment = r.w.ax;
    return (void *)((u32)r.w.ax << 4);
}

static void real_int(int n, rm_regs_t *rm) {
    union REGS r;
    struct SREGS s;
    memset(&r, 0, sizeof(r));
    segread(&s);
    r.w.ax = 0x0300;
    r.w.bx = (unsigned short)n;
    r.x.edi = (u32)rm;
    int386x(0x31, &r, &r, &s);
}

static u8 *map_physical(u32 address, u32 bytes) {
    union REGS r;
    memset(&r, 0, sizeof(r));
    r.w.ax = 0x0800;
    r.w.bx = (unsigned short)(address >> 16);
    r.w.cx = (unsigned short)address;
    r.w.si = (unsigned short)(bytes >> 16);
    r.w.di = (unsigned short)bytes;
    int386(0x31, &r, &r);
    if (r.w.cflag) return NULL;
    return (u8 *)(((u32)r.w.bx << 16) | r.w.cx);
}

/* ---- keyboard and timer interrupts ---------------------------------------- */

#define EVENT_QUEUE 64
static volatile u8 s_ev[EVENT_QUEUE];               /* scancode, 0x80 release */
static volatile u8 s_ev_ext[EVENT_QUEUE];
static volatile int s_ev_head, s_ev_tail, s_extended;
static void (__interrupt __far *s_old_keyboard)(void);

static void __interrupt __far keyboard_handler(void) {
    int code = inp(0x60);
    if (code == 0xE0) {
        s_extended = 1;
    } else {
        int next = (s_ev_tail + 1) % EVENT_QUEUE;
        if (next != s_ev_head) {
            s_ev[s_ev_tail] = (u8)code;
            s_ev_ext[s_ev_tail] = (u8)s_extended;
            s_ev_tail = next;
        }
        s_extended = 0;
    }
    outp(0x20, 0x20);
}

#define PIT_HZ   1193182
#define TIMER_HZ 1000
static void (__interrupt __far *s_old_timer)(void);
static volatile u32 s_ticks, s_bios_count;

static void __interrupt __far timer_handler(void) {
    s_ticks++;
    s_bios_count += PIT_HZ / TIMER_HZ;
    if (s_bios_count >= 65536) {
        s_bios_count -= 65536;
        _chain_intr(s_old_timer);                   /* the BIOS clock keeps its 18.2 Hz */
    }
    outp(0x20, 0x20);
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    return s_ticks;
}

void ls_delay(u32 ms) {
    u32 end = s_ticks + ms;
    if (vclock_active()) { vclock_advance(ms); return; }
    do sfx_thread_step(); while ((i32)(s_ticks - end) < 0);
}

/* ---- video ----------------------------------------------------------------- */

static u8  *s_lfb;
static i32  s_pitch, s_bpp, s_video_on;
static u32 *s_surface;
static frame_diff_t s_diff;
static u16  s_red[256], s_green[256], s_blue[256];  /* channel to 15/16-bit pixel */
static keys_t s_keys;
static i32  s_mouse;

static void restore(void) {
    if (s_old_keyboard) { _dos_setvect(0x09, s_old_keyboard); s_old_keyboard = NULL; }
    if (s_old_timer) {
        _disable();
        outp(0x43, 0x36);
        outp(0x40, 0);
        outp(0x40, 0);
        _dos_setvect(0x08, s_old_timer);
        _enable();
        s_old_timer = NULL;
    }
    ls_platform_audio_close();
    if (s_video_on) {
        union REGS r;
        memset(&r, 0, sizeof(r));
        r.w.ax = 0x0003;
        int386(0x10, &r, &r);
        s_video_on = 0;
    }
}

/* The 640x480 mode to use: 16 bits, else 15, 32, 24. */
static i32 vbe_find(i32 width, i32 height, vbe_mode_t *best) {
    static const u8 order[] = { 16, 15, 32, 24 };
    u16 seg;
    u8 *low = (u8 *)dos_alloc(1024, &seg);
    rm_regs_t rm;
    u16 modes[256];
    i32 n = 0, found = -1, rank = 99, i, k;
    u16 *list;
    if (!low) return -1;
    memset(low, 0, 512);
    memcpy(low, "VBE2", 4);
    memset(&rm, 0, sizeof(rm));
    rm.eax = 0x4F00;
    rm.es = seg;
    real_int(0x10, &rm);
    if ((rm.eax & 0xFFFF) != 0x004F || memcmp(low, "VESA", 4) != 0) return -1;
    list = (u16 *)(((u32)*(u16 *)(low + 16) << 4) + *(u16 *)(low + 14));
    while (n < 256 && list[n] != 0xFFFF) { modes[n] = list[n]; n++; }
    for (i = 0; i < n; i++) {
        vbe_mode_t *m = (vbe_mode_t *)(low + 512);
        memset(m, 0, 256);
        memset(&rm, 0, sizeof(rm));
        rm.eax = 0x4F01;
        rm.ecx = modes[i];
        rm.es = (u16)(seg + 32);
        real_int(0x10, &rm);
        /* supported, graphics, linear frame buffer, direct colour */
        if ((rm.eax & 0xFFFF) != 0x004F || (m->attributes & 0x91) != 0x91) continue;
        if (m->width != width || m->height != height || (m->model != 6 && m->model != 4)) continue;
        for (k = 0; k < 4; k++) {
            i32 bpp = m->bpp == 16 && m->green_bits == 5 ? 15 : m->bpp;
            if (order[k] == bpp && k < rank) { rank = k; found = modes[i]; *best = *m; }
        }
    }
    return found;
}

i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    vbe_mode_t m;
    rm_regs_t rm;
    union REGS r;
    i32 mode, i;

    system->quit = false;
    system->width = width;
    system->height = height;
    system->bpp = (i16)bpp;
    s_surface = (u32 *)calloc((size_t)width * height, sizeof(u32));
    if (!s_surface) { fprintf(stderr, "DKE: not enough memory.\n"); return 0; }

    mode = vbe_find(width, height, &m);
    if (mode < 0) {
        fprintf(stderr, "DKE needs a VESA 2.0 video BIOS with a 640x480 high colour mode.\n"
                        "On an older card, load a VESA driver such as UNIVBE first.\n");
        return 0;
    }
    s_pitch = m.pitch;
    s_bpp = (m.bpp + 7) / 8;
    s_lfb = map_physical(m.lfb, (u32)s_pitch * height);
    if (!s_lfb) { fprintf(stderr, "DKE: cannot map the video memory.\n"); return 0; }
    for (i = 0; i < 256; i++) {
        s_red[i]   = (u16)((i >> (8 - m.red_bits)) << m.red_pos);
        s_green[i] = (u16)((i >> (8 - m.green_bits)) << m.green_pos);
        s_blue[i]  = (u16)((i >> (8 - m.blue_bits)) << m.blue_pos);
    }
    memset(&rm, 0, sizeof(rm));
    rm.eax = 0x4F02;
    rm.ebx = (u32)mode | 0x4000;                    /* linear frame buffer */
    real_int(0x10, &rm);
    if ((rm.eax & 0xFFFF) != 0x004F) { fprintf(stderr, "DKE: cannot set the video mode.\n"); return 0; }
    s_video_on = 1;
    atexit(restore);

    memset(&r, 0, sizeof(r));                       /* mouse: reset, then the range */
    int386(0x33, &r, &r);
    s_mouse = r.w.ax == 0xFFFF;
    if (s_mouse) {
        memset(&r, 0, sizeof(r));
        r.w.ax = 7;
        r.w.dx = (unsigned short)(width - 1);
        int386(0x33, &r, &r);
        memset(&r, 0, sizeof(r));
        r.w.ax = 8;
        r.w.dx = (unsigned short)(height - 1);
        int386(0x33, &r, &r);
    }

    s_old_keyboard = _dos_getvect(0x09);
    _dos_setvect(0x09, keyboard_handler);
    s_old_timer = _dos_getvect(0x08);
    _disable();
    _dos_setvect(0x08, timer_handler);
    outp(0x43, 0x36);
    outp(0x40, (PIT_HZ / TIMER_HZ) & 0xFF);
    outp(0x40, (PIT_HZ / TIMER_HZ) >> 8);
    _enable();
    return 1;
}

void ls_set_title(system_t *system, c8 *title) { (void)system; (void)title; }

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!s_surface || !front_buffer) return;
    frame_diff_update(&s_diff, s_surface, front_buffer, system->width, system->height);
}

void ls_flip(system_t *system) {
    i32 x, y, x0, x1, w = system->width;
    if (!s_video_on || !s_surface) return;
    for (y = 0; y < system->height; y++) {
        const u32 *in = s_surface + y * w;
        u8 *row = s_lfb + y * s_pitch;
        x0 = s_diff.x0[y] & ~1;                     /* only what changed, in pairs */
        x1 = s_diff.x1[y] | 1;
        if (s_diff.x0[y] > s_diff.x1[y]) continue;
        if (s_bpp == 2) {                           /* two pixels a write */
            u32 *out = (u32 *)(row + x0 * 2);
            in += x0;
            for (x = x0; x <= x1; x += 2, in += 2) {
                u32 a = in[0], b = in[1];
                *out++ = (u32)(s_red[a & 0xFF] | s_green[(a >> 8) & 0xFF] | s_blue[(a >> 16) & 0xFF])
                       | (u32)(s_red[b & 0xFF] | s_green[(b >> 8) & 0xFF] | s_blue[(b >> 16) & 0xFF]) << 16;
            }
        } else if (s_bpp == 4) {
            u32 *out = (u32 *)row;
            for (x = x0; x <= x1; x++) {
                u32 a = in[x];
                out[x] = (a & 0xFF00) | ((a & 0xFF) << 16) | ((a >> 16) & 0xFF);
            }
        } else {
            for (x = x0; x <= x1; x++) {
                u32 a = in[x];
                row[x * 3] = (u8)(a >> 16);
                row[x * 3 + 1] = (u8)(a >> 8);
                row[x * 3 + 2] = (u8)a;
            }
        }
    }
}

void ls_release(system_t *system) {
    (void)system;
    restore();
    free(s_surface);
    s_surface = NULL;
}

/* ---- input ----------------------------------------------------------------- */

/* Set 1 scancode to virtual key; the extended keys share the codes of the
 * numeric keypad. */
static i32 scan_vk(i32 c) {
    static const u8 vk[0x59] = {
        0, 27, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0, 0, 8, 9,
        'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 219, 221, 13, 17, 'A', 'S',
        'D', 'F', 'G', 'H', 'J', 'K', 'L', 0, 0, 192, 16, 0, 'Z', 'X', 'C', 'V',
        'B', 'N', 'M', 0, 0, 0, 16, 0, 18, 32, 0, 112, 113, 114, 115, 116,
        117, 118, 119, 120, 121, 0, 0, 0, 38, 33, 0, 37, 0, 39, 0, 0,
        40, 34, 0, 0, 0, 0, 226, 122, 123
    };
    return c < 0x59 ? vk[c] : 0;
}

void ls_update_events(system_t *system) {
    if (!vclock_active()) sfx_thread_step();
    keys_frame(system, &s_keys);
    while (s_ev_head != s_ev_tail) {
        i32 code = s_ev[s_ev_head], ext = s_ev_ext[s_ev_head], vk = scan_vk(code & 0x7F);
        s_ev_head = (s_ev_head + 1) % EVENT_QUEUE;
        if (ext && ((code & 0x7F) == 0x2A || (code & 0x7F) == 0x36)) continue;   /* the fake Shift */
        if (ext && (code & 0x7F) == 0x37) vk = 44;                               /* PrintScreen */
        if (vk) keys_event(system, &s_keys, vk, !(code & 0x80));
    }
    if (s_mouse) {
        static i32 x = -1, y = -1, was;
        union REGS r;
        i32 b;
        memset(&r, 0, sizeof(r));
        r.w.ax = 3;
        int386(0x33, &r, &r);
        if (r.w.cx != x || r.w.dx != y) {           /* only when it moved: screens place it too */
            x = r.w.cx;
            y = r.w.dx;
            system->motion_x = x;
            system->motion_y = y;
        }
        for (b = 0; b < 3; b++)
            if ((r.w.bx ^ was) & (1 << b)) keys_mouse(system, &s_keys, b, (r.w.bx >> b) & 1);
        was = r.w.bx & 7;
    }
}

/* ---- Sound Blaster 16 ------------------------------------------------------ */

#define DMA_FRAMES 1024                             /* in each half of the buffer */
#define DMA_BYTES  (DMA_FRAMES * 4 * 2)
#define RING_WORDS (1 << 15)                        /* stereo frames */

static u32 s_ring[RING_WORDS];
static volatile i32 s_r, s_w;
static u32 *s_dma;                                  /* below 1 MB */
static volatile i32 s_half;
static volatile u32 s_blocks;                       /* halves played, for the log */
static i32 s_sb, s_irq, s_dma16;
static void (__interrupt __far *s_old_sb)(void);

static void dsp_write(i32 v) {
    i32 tries = 0xFFFF;
    while ((inp(s_sb + 0xC) & 0x80) && --tries > 0) { }
    outp(s_sb + 0xC, v);
}

static i32 dsp_reset(void) {
    i32 i;
    outp(s_sb + 6, 1);
    for (i = 0; i < 1000; i++) inp(s_sb + 6);       /* a few microseconds each */
    outp(s_sb + 6, 0);
    for (i = 0; i < 1000; i++)
        if ((inp(s_sb + 0xE) & 0x80) && inp(s_sb + 0xA) == 0xAA) return 1;
    return 0;
}

static i32 dsp_version(void) {
    i32 v, tries;
    dsp_write(0xE1);
    for (tries = 0; tries < 0xFFFF && !(inp(s_sb + 0xE) & 0x80); tries++) { }
    v = inp(s_sb + 0xA);
    for (tries = 0; tries < 0xFFFF && !(inp(s_sb + 0xE) & 0x80); tries++) { }
    inp(s_sb + 0xA);
    return v;
}

/* The card finished one half: refill it. */
static void __interrupt __far sb_handler(void) {
    u32 *out = s_dma + s_half * DMA_FRAMES;
    i32 i, r = s_r, w = s_w;
    inp(s_sb + 0xF);                                /* acknowledge 16-bit DMA */
    for (i = 0; i < DMA_FRAMES; i++) {
        if (r != w) { out[i] = s_ring[r]; r = (r + 1) & (RING_WORDS - 1); }
        else out[i] = 0;
    }
    s_r = r;
    s_half ^= 1;
    s_blocks++;
    if (s_irq >= 8) outp(0xA0, 0x20);
    outp(0x20, 0x20);
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    static const u8 page_port[4] = { 0x8F, 0x8B, 0x89, 0x8A };
    const c8 *env = getenv("BLASTER");
    u32 address, words = DMA_BYTES / 2;
    i32 ch, vec, mask;
    (void)channels; (void)bit_depth;                /* the engine opens stereo i16 */
    if (s_dma || !env) return true;                 /* no card: the game runs silent */
    s_sb = 0x220; s_irq = 5; s_dma16 = 5;
    for (; *env; env++) {
        if (*env == 'A' || *env == 'a') s_sb = (i32)strtol(env + 1, NULL, 16);
        if (*env == 'I' || *env == 'i') s_irq = atoi(env + 1);
        if (*env == 'H' || *env == 'h') s_dma16 = atoi(env + 1);
    }
    if (!dsp_reset() || dsp_version() < 4) return true;
    address = (u32)dos_alloc(DMA_BYTES * 2, NULL);
    if (!address) return true;
    /* 16-bit DMA cannot cross a 128 KB boundary. */
    if ((address & 0x1FFFF) + DMA_BYTES > 0x20000) address = (address + 0x1FFFF) & ~0x1FFFFu;
    s_dma = (u32 *)address;
    memset(s_dma, 0, DMA_BYTES);
    s_half = 0;

    vec = s_irq < 8 ? 0x08 + s_irq : 0x70 + s_irq - 8;
    s_old_sb = _dos_getvect(vec);
    _dos_setvect(vec, sb_handler);
    mask = s_irq < 8 ? 0x21 : 0xA1;
    outp(mask, inp(mask) & ~(1 << (s_irq & 7)));

    ch = s_dma16 & 3;
    outp(0xD4, 4 | ch);
    outp(0xD8, 0);
    outp(0xD6, 0x58 | ch);                          /* single, auto-init, memory to card */
    outp(0xC0 + ch * 4, (address >> 1) & 0xFF);
    outp(0xC0 + ch * 4, (address >> 9) & 0xFF);
    outp(page_port[ch], (address >> 16) & 0xFE);
    outp(0xC2 + ch * 4, (words - 1) & 0xFF);
    outp(0xC2 + ch * 4, (words - 1) >> 8);
    outp(0xD4, ch);

    dsp_write(0x41);                                /* output rate */
    dsp_write(sample_rate >> 8);
    dsp_write(sample_rate & 0xFF);
    dsp_write(0xB6);                                /* 16-bit, auto-init, FIFO */
    dsp_write(0x30);                                /* stereo, signed */
    dsp_write((DMA_FRAMES * 2 - 1) & 0xFF);
    dsp_write((DMA_FRAMES * 2 - 1) >> 8);
    return true;
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    const u32 *in = (const u32 *)pcm;
    i32 i, w = s_w, n = bytes / 4, room = RING_WORDS - 1 - ((w - s_r) & (RING_WORDS - 1));
    if (!s_dma) return bytes;
    if (!pcm || n <= 0) return 0;
    if (n > room) n = room;
    for (i = 0; i < n; i++) { s_ring[w] = in[i]; w = (w + 1) & (RING_WORDS - 1); }
    s_w = w;
    return n * 4;
}

i32 ls_platform_audio_queued(void) {
    return s_dma ? ((s_w - s_r) & (RING_WORDS - 1)) * 4 : -1;
}

void ls_platform_audio_close(void) {
    i32 mask;
    if (!s_dma) return;
    print("audio: %u blocks of %d frames played in %u ms\n", s_blocks, DMA_FRAMES, s_ticks);
    dsp_write(0xD9);                                /* end auto-init */
    dsp_reset();
    outp(0xD4, 4 | (s_dma16 & 3));
    mask = s_irq < 8 ? 0x21 : 0xA1;
    outp(mask, inp(mask) | (1 << (s_irq & 7)));
    _dos_setvect(s_irq < 8 ? 0x08 + s_irq : 0x70 + s_irq - 8, s_old_sb);
    s_dma = NULL;
}
