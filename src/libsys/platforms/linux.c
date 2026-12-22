#include "../vclock.h"
#include "gamma.h"
#include "envfx.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <dlfcn.h>
#include <pthread.h>
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "../system.h"
#include "../common.h"
#include "../pad.h"
#include "../keys.h"
#include "../audio/audio.h"

static Display    *display = NULL;
static Window      xwindow = 0;
static GC          gc;
static XImage     *ximage  = NULL;
static u8         *surface = NULL;
static b8          s_swap_rb;          /* the visual keeps blue in the low byte */
static Atom        s_wm_delete;
static keys_t      s_keys;

i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    system->quit   = false;
    system->width  = width;
    system->height = height;
    system->bpp    = bpp;

    display = XOpenDisplay(NULL);
    if (!display) return 0;

    i32 screen = DefaultScreen(display);
    xwindow = XCreateSimpleWindow(display, RootWindow(display, screen),
                                  0, 0, (u32)width, (u32)height, 0,
                                  BlackPixel(display, screen),
                                  BlackPixel(display, screen));
    XStoreName(display, xwindow, system->title ? system->title : "DKE");
    XSelectInput(display, xwindow,
                 ExposureMask | KeyPressMask | KeyReleaseMask |
                 PointerMotionMask | ButtonPressMask | ButtonReleaseMask | FocusChangeMask);
    s_wm_delete = XInternAtom(display, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(display, xwindow, &s_wm_delete, 1);      /* the close button asks */
    XkbSetDetectableAutoRepeat(display, True, NULL);         /* a held key sends no releases */
    {   /* The picture is not scaled: keep the window at its size. */
        XSizeHints *h = XAllocSizeHints();
        if (h) {
            h->flags = PMinSize | PMaxSize;
            h->min_width = h->max_width = width;
            h->min_height = h->max_height = height;
            XSetWMNormalHints(display, xwindow, h);
            XFree(h);
        }
    }
    {   /* The game draws its own pointer (WinMain: ShowCursor(0)): a blank X cursor. */
        static const char blank[8] = {0};
        XColor black = {0};
        Pixmap pm = XCreateBitmapFromData(display, xwindow, blank, 8, 8);
        Cursor c = XCreatePixmapCursor(display, pm, pm, &black, &black, 0, 0);
        XDefineCursor(display, xwindow, c);
        XFreePixmap(display, pm);
    }
    XMapWindow(display, xwindow);

    gc = XCreateGC(display, xwindow, 0, NULL);

    surface = (u8 *)malloc((size_t)(width * height * bpp));
    if (!surface) return 0;
    memset(surface, 0, (size_t)(width * height * bpp));

    /* The visual's depth (24 on most X servers, Xwayland and the Steam Deck
     * included) with 32-bit pixels: an image of depth 32 on a 24-bit window
     * fails with BadMatch. */
    ximage = XCreateImage(display, DefaultVisual(display, screen),
                          (u32)DefaultDepth(display, screen), ZPixmap, 0,
                          (char *)surface, (u32)width, (u32)height,
                          32, width * bpp);
    if (!ximage) return 0;
    s_swap_rb = ximage->red_mask == 0xFF0000;
    return 1;
}

/* ---- file names, case-insensitive ----------------------------------------
 * The game names its files in capitals (DATAS>GLOBAL>IMAGES>...), and copies
 * of the game mix cases (DATAS/global/images). Windows, macOS, Android and the
 * Vita do not care; Linux does. fopen, stat, access and opendir are wrapped
 * at link time (-Wl,--wrap, Makefile): a path that does not exist as written
 * is looked up again one part at a time, ignoring case. A part that does not
 * exist in any case (a file about to be written) is kept as written. */
FILE *__real_fopen(const char *path, const char *mode);
int   __real_stat(const char *path, struct stat *st);
int   __real_access(const char *path, int mode);
DIR  *__real_opendir(const char *path);

static const char *case_fix(const char *in, char *out, size_t cap) {
    if (!in || !in[0] || __real_access(in, F_OK) == 0 || strlen(in) >= cap) return in;
    size_t n = 0;
    const char *p = in;
    if (*p == '/') { out[n++] = '/'; while (*p == '/') p++; }
    out[n] = 0;
    while (*p) {
        const char *e = strchr(p, '/');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char part[256];
        if (len >= sizeof(part)) return in;
        memcpy(part, p, len);
        part[len] = 0;
        if (n + len + 2 >= cap) return in;
        size_t at = n;
        memcpy(out + n, part, len + 1);
        if (__real_access(out, F_OK) != 0) {
            out[at] = 0;
            DIR *d = __real_opendir(at ? out : ".");
            if (d) {
                struct dirent *de;
                while ((de = readdir(d)))
                    if (strcasecmp(de->d_name, part) == 0) { memcpy(part, de->d_name, len + 1); break; }
                closedir(d);
            }
            memcpy(out + at, part, len + 1);
        }
        n = at + len;
        p += len;
        if (*p == '/') { out[n++] = '/'; out[n] = 0; while (*p == '/') p++; }
    }
    return out;
}

FILE *__wrap_fopen(const char *path, const char *mode) {
    char buf[1024];
    return __real_fopen(case_fix(path, buf, sizeof(buf)), mode);
}
int __wrap_stat(const char *path, struct stat *st) {
    char buf[1024];
    return __real_stat(case_fix(path, buf, sizeof(buf)), st);
}
int __wrap_access(const char *path, int mode) {
    char buf[1024];
    return __real_access(case_fix(path, buf, sizeof(buf)), mode);
}
DIR *__wrap_opendir(const char *path) {
    char buf[1024];
    return __real_opendir(case_fix(path, buf, sizeof(buf)));
}

/* ---- gamepad (evdev) ------------------------------------------------------
 * Every /dev/input/event* device with a south button (BTN_SOUTH / A), read
 * without blocking and merged into one pad for the shared layout
 * (libsys/pad.c): a button is down when any device has it down, a stick is
 * the one pushed furthest. A Steam Deck shows both its own controller and
 * Steam's virtual pad, and which of them talks depends on Steam, so all are
 * read. Looked for every two seconds while there is none (at start, or
 * after all were unplugged). */
#define MAX_PADS 4
static struct {
    int fd;
    b8 by_position;      /* what 0x133 / 0x134 mean, see pad_event */
    pad_t pad;
    struct input_absinfo abs[ABS_CNT];
} s_pads[MAX_PADS];
static int s_npads;
static u32 s_pad_scan;

#define BIT_SET(a, n) (((a)[(n) / 8] >> ((n) % 8)) & 1)

static void pad_open(void) {
    DIR *d = opendir("/dev/input");
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) && s_npads < MAX_PADS) {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        char path[300];
        snprintf(path, sizeof(path), "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK);
        if (fd < 0) continue;
        u8 keys[KEY_CNT / 8 + 1];
        memset(keys, 0, sizeof(keys));
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0 && BIT_SET(keys, BTN_SOUTH)) {
            memset(&s_pads[s_npads], 0, sizeof(s_pads[0]));
            s_pads[s_npads].fd = fd;
            struct input_id id;
            if (ioctl(fd, EVIOCGID, &id) >= 0)
                s_pads[s_npads].by_position = id.vendor == 0x054C || id.vendor == 0x057E;   /* Sony, Nintendo */
            for (int a = 0; a < ABS_CNT; a++)
                if (ioctl(fd, EVIOCGABS(a), &s_pads[s_npads].abs[a]) < 0)
                    memset(&s_pads[s_npads].abs[a], 0, sizeof(s_pads[0].abs[0]));
            s_npads++;
        } else {
            close(fd);
        }
    }
    closedir(d);
}

/* An axis as -1..1 (sticks) or 0..1 (triggers, whose minimum is 0). */
static float pad_axis(const struct input_absinfo *i, int v) {
    if (i->maximum <= i->minimum) return 0;
    float t = (float)(v - i->minimum) / (float)(i->maximum - i->minimum);
    return i->minimum < 0 ? t * 2 - 1 : t;
}

/* 0x133 is both BTN_NORTH and BTN_X, 0x134 both BTN_WEST and BTN_Y. The Sony
 * and Nintendo drivers mean the position; xpad (and Steam's virtual pad) and
 * hid-steam mean the letter, and X sits on the left of those pads. */
static void pad_event(pad_t *pd, b8 by_position, const struct input_absinfo *abs, const struct input_event *ev) {
    if (ev->type == EV_KEY) {
        int b = -1;
        switch (ev->code) {
        case BTN_SOUTH:  b = PAD_SOUTH; break;
        case BTN_EAST:   b = PAD_EAST; break;
        case BTN_NORTH:  b = by_position ? PAD_NORTH : PAD_WEST; break;    /* = BTN_X */
        case BTN_WEST:   b = by_position ? PAD_WEST : PAD_NORTH; break;    /* = BTN_Y */
        case BTN_TL:     b = PAD_L1; break;
        case BTN_TR:     b = PAD_R1; break;
        case BTN_TL2:    b = PAD_L2; break;
        case BTN_TR2:    b = PAD_R2; break;
        case BTN_THUMBL: b = PAD_L3; break;
        case BTN_THUMBR: b = PAD_R3; break;
        case BTN_START:  b = PAD_START; break;
        case BTN_SELECT: b = PAD_SELECT; break;
        case BTN_DPAD_UP:    b = PAD_UP; break;
        case BTN_DPAD_DOWN:  b = PAD_DOWN; break;
        case BTN_DPAD_LEFT:  b = PAD_LEFT; break;
        case BTN_DPAD_RIGHT: b = PAD_RIGHT; break;
        default: break;
        }
        if (b >= 0) pd->b[b] = ev->value != 0;
    } else if (ev->type == EV_ABS && ev->code < ABS_CNT) {
        float v = pad_axis(&abs[ev->code], ev->value);
        switch (ev->code) {
        case ABS_X:  pd->lx = v; break;
        case ABS_Y:  pd->ly = v; break;
        case ABS_RX: pd->rx = v; break;
        case ABS_RY: pd->ry = v; break;
        case ABS_Z:  pd->b[PAD_L2] = v > 0.5f; break;     /* analog triggers */
        case ABS_RZ: pd->b[PAD_R2] = v > 0.5f; break;
        case ABS_HAT0X: pd->b[PAD_LEFT] = ev->value < 0; pd->b[PAD_RIGHT] = ev->value > 0; break;
        case ABS_HAT0Y: pd->b[PAD_UP] = ev->value < 0;   pd->b[PAD_DOWN] = ev->value > 0; break;
        default: break;
        }
    }
}

static float further(float a, float b) { return (a < 0 ? -a : a) >= (b < 0 ? -b : b) ? a : b; }

static void pad_poll(system_t *system) {
    u32 now = ls_tick();
    if (s_npads == 0 && now - s_pad_scan >= 2000) { s_pad_scan = now; pad_open(); }
    pad_t m;
    memset(&m, 0, sizeof(m));
    for (int k = 0; k < s_npads; k++) {
        struct input_event ev[64];
        ssize_t n;
        while ((n = read(s_pads[k].fd, ev, sizeof(ev))) > 0)
            for (ssize_t i = 0; i < n / (ssize_t)sizeof(ev[0]); i++) pad_event(&s_pads[k].pad, s_pads[k].by_position, s_pads[k].abs, &ev[i]);
        if (n < 0 && errno != EAGAIN) {          /* unplugged: drop it, look again later */
            close(s_pads[k].fd);
            s_pads[k] = s_pads[--s_npads];
            k--;
            continue;
        }
        const pad_t *q = &s_pads[k].pad;
        for (int b = 0; b < PAD_BUTTONS; b++) m.b[b] |= q->b[b];
        m.lx = further(m.lx, q->lx); m.ly = further(m.ly, q->ly);
        m.rx = further(m.rx, q->rx); m.ry = further(m.ry, q->ry);
    }
    pad_update(system, &m, now);
}

/* X key symbol (unshifted) -> Windows virtual key, 0 for keys the game has no use for. */
static i32 vk_of(KeySym k) {
    if (k >= XK_a && k <= XK_z) return (i32)(k - XK_a) + 'A';
    if (k >= XK_A && k <= XK_Z) return (i32)(k - XK_A) + 'A';
    if (k >= XK_0 && k <= XK_9) return (i32)(k - XK_0) + '0';
    if (k >= XK_F1 && k <= XK_F12) return (i32)(k - XK_F1) + 112;
    switch (k) {
        case XK_Return: case XK_KP_Enter:          return 13;
        case XK_Escape:                            return 27;
        case XK_space:                             return 32;
        case XK_BackSpace:                         return 8;
        case XK_Tab: case XK_ISO_Left_Tab:         return 9;
        case XK_Shift_L: case XK_Shift_R:          return 16;
        case XK_Control_L: case XK_Control_R:      return 17;
        case XK_Alt_L: case XK_Alt_R: case XK_ISO_Level3_Shift: return 18;
        case XK_Prior: case XK_KP_Prior:           return 33;
        case XK_Next: case XK_KP_Next:             return 34;
        case XK_Left: case XK_KP_Left:             return 37;
        case XK_Up: case XK_KP_Up:                 return 38;
        case XK_Right: case XK_KP_Right:           return 39;
        case XK_Down: case XK_KP_Down:             return 40;
        case XK_Print:                             return 44;
        case XK_grave:                             return 192;
        case XK_bracketleft:                       return 219;
        case XK_bracketright:                      return 221;
        case XK_less:                              return 226;
        default:                                   return 0;
    }
}

/* The digit row by position: AZERTY puts other symbols on it unshifted. */
static i32 vk_of_event(XKeyEvent *e) {
    i32 vk = vk_of(XLookupKeysym(e, 0));
    if (!vk) {
        KeySym s1 = XLookupKeysym(e, 1);
        if (s1 >= XK_0 && s1 <= XK_9) vk = vk_of(s1);
    }
    return vk;
}

void ls_update_events(system_t *system) {
    keys_frame(system, &s_keys);
    while (display && XPending(display)) {
        XEvent ev;
        XNextEvent(display, &ev);
        switch (ev.type) {
            case KeyPress:
            case KeyRelease: {
                i32 vk = vk_of_event(&ev.xkey);
                if (vk) keys_event(system, &s_keys, vk, ev.type == KeyPress);
                break;
            }
            case FocusOut:
                keys_release_all(system, &s_keys);
                break;
            case ClientMessage:
                if ((Atom)ev.xclient.data.l[0] == s_wm_delete) system->quit = true;
                break;
            case MotionNotify:
                system->motion_x = ev.xmotion.x;
                system->motion_y = ev.xmotion.y;
                break;
            case ButtonPress:
            case ButtonRelease: {
                u32 b = ev.xbutton.button;             /* 4.. are the wheel */
                system->motion_x = ev.xbutton.x;
                system->motion_y = ev.xbutton.y;
                if (b >= 1 && b <= 3)
                    keys_mouse(system, &s_keys, b == 1 ? 0 : b == 3 ? 1 : 2, ev.type == ButtonPress);
                break;
            }
            default:
                break;
        }
    }
    pad_poll(system);
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void ls_delay(u32 ms) {
    if (vclock_active()) { vclock_advance(ms); return; }
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000);
    ts.tv_nsec = (long)((ms % 1000) * 1000000);
    nanosleep(&ts, NULL);
}

void ls_set_title(system_t *system, c8 *title) {
    (void)system;
    if (display && xwindow) XStoreName(display, xwindow, title);
}

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!surface || !front_buffer) return;
    memcpy(surface, (u8 *)front_buffer,
           (size_t)(system->width * system->height * system->bpp));
    envfx_apply_pixels((u32 *)surface, system->width * system->height);   /* envfx.h */
    gamma_apply_pixels((u32 *)surface, system->width * system->height);   /* gamma.h */
    if (s_swap_rb) pixels_swap_rb((u32 *)surface, system->width * system->height);
}

void ls_flip(system_t *system) {
    if (!display || !ximage) return;
    XPutImage(display, xwindow, gc, ximage,
              0, 0, 0, 0, (u32)system->width, (u32)system->height);
    XFlush(display);
}

void ls_release(system_t *system) {
    (void)system;
    if (ximage) { ximage->data = NULL; XDestroyImage(ximage); ximage = NULL; }
    if (surface) { free(surface); surface = NULL; }
    if (display) { XCloseDisplay(display); display = NULL; }
}

/* ---- audio: ALSA ----------------------------------------------------------
 * libasound is opened at run time, so building needs no headers and a system
 * without it runs silent. PipeWire and PulseAudio both answer as its default
 * device. Pushes go to a ring buffer that a thread feeds to the device. */
#define RING_BYTES   (1 << 20)               /* 11 s of 22050 Hz stereo: a movie pushes ahead */
#define ALSA_FRAMES  256
#define ALSA_LATENCY 46000                   /* us, half of the mixer's lead */

typedef struct snd_pcm snd_pcm_t;
static struct {
    int  (*open)(snd_pcm_t **, const char *, int, int);
    int  (*set_params)(snd_pcm_t *, int, int, unsigned, unsigned, int, unsigned);
    long (*writei)(snd_pcm_t *, const void *, unsigned long);
    int  (*recover)(snd_pcm_t *, int, int);
    int  (*delay)(snd_pcm_t *, long *);
    int  (*drop)(snd_pcm_t *);
    int  (*close)(snd_pcm_t *);
} s_snd;

static snd_pcm_t      *s_pcm;
static pthread_t       s_audio_thread;
static pthread_mutex_t s_audio_mu = PTHREAD_MUTEX_INITIALIZER;
static u8              s_ring[RING_BYTES];
static u32             s_ring_r, s_ring_w;   /* free-running; the size is a power of two */
static i32             s_audio_run, s_frame_bytes, s_dev_bytes;

static b8 alsa_load(void) {
    static void *lib;
    if (lib) return true;
    lib = dlopen("libasound.so.2", RTLD_NOW);
    if (!lib) return false;
    const struct { void *fn; const char *name; } sym[] = {
        { &s_snd.open, "snd_pcm_open" }, { &s_snd.set_params, "snd_pcm_set_params" },
        { &s_snd.writei, "snd_pcm_writei" }, { &s_snd.recover, "snd_pcm_recover" },
        { &s_snd.delay, "snd_pcm_delay" }, { &s_snd.drop, "snd_pcm_drop" },
        { &s_snd.close, "snd_pcm_close" },
    };
    for (size_t i = 0; i < sizeof(sym) / sizeof(sym[0]); i++) {
        void *p = dlsym(lib, sym[i].name);
        if (!p) { dlclose(lib); lib = NULL; return false; }
        memcpy(sym[i].fn, &p, sizeof(p));
    }
    return true;
}

static void *audio_thread(void *arg) {
    (void)arg;
    u8 buf[ALSA_FRAMES * 4];
    const u32 need = (u32)(ALSA_FRAMES * s_frame_bytes);
    for (;;) {
        pthread_mutex_lock(&s_audio_mu);
        i32 run = s_audio_run;
        u32 n = s_ring_w - s_ring_r;
        if (n > need) n = need;
        for (u32 i = 0; i < n; i++) buf[i] = s_ring[(s_ring_r + i) & (RING_BYTES - 1)];
        s_ring_r += n;
        pthread_mutex_unlock(&s_audio_mu);
        if (!run) return NULL;
        memset(buf + n, 0, need - n);        /* nothing to play: silence keeps the device going */
        const u8 *p = buf;
        for (unsigned long left = ALSA_FRAMES; left > 0;) {
            long k = s_snd.writei(s_pcm, p, left);
            if (k < 0) k = s_snd.recover(s_pcm, (int)k, 1);
            if (k < 0) { usleep(10000); break; }
            p += k * s_frame_bytes;
            left -= (unsigned long)k;
        }
        long d = 0;
        if (s_snd.delay(s_pcm, &d) < 0 || d < 0) d = 0;
        pthread_mutex_lock(&s_audio_mu);
        s_dev_bytes = (i32)d * s_frame_bytes;
        pthread_mutex_unlock(&s_audio_mu);
    }
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    if (s_pcm) return true;
    if (bit_depth != 16 || channels < 1 || channels > 2) return true;
    if (!alsa_load()) { print("audio: libasound.so.2 not found, no sound\n"); return true; }
    if (s_snd.open(&s_pcm, "default", 0 /* playback */, 0) < 0) {
        print("audio: no ALSA device, no sound\n");
        s_pcm = NULL;
        return true;                         /* without a device the game runs silent */
    }
    s_frame_bytes = channels * 2;
    if (s_snd.set_params(s_pcm, 2 /* S16_LE */, 3 /* RW_INTERLEAVED */, (unsigned)channels,
                         (unsigned)sample_rate, 1, ALSA_LATENCY) < 0) {
        print("audio: ALSA refused %d Hz, no sound\n", sample_rate);
        s_snd.close(s_pcm);
        s_pcm = NULL;
        return true;
    }
    s_ring_r = s_ring_w = 0;
    s_dev_bytes = 0;
    s_audio_run = 1;
    if (pthread_create(&s_audio_thread, NULL, audio_thread, NULL) != 0) {
        s_snd.close(s_pcm);
        s_pcm = NULL;
        return true;
    }
    print("audio: ALSA, %d Hz, %d ch\n", sample_rate, channels);
    return true;
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    if (!s_pcm) return bytes;
    if (!pcm || bytes <= 0) return 0;
    const u8 *src = (const u8 *)pcm;
    pthread_mutex_lock(&s_audio_mu);
    u32 room = RING_BYTES - (s_ring_w - s_ring_r);
    if ((u32)bytes > room) bytes = (i32)(room - room % (u32)s_frame_bytes);
    for (i32 i = 0; i < bytes; i++) s_ring[(s_ring_w + (u32)i) & (RING_BYTES - 1)] = src[i];
    s_ring_w += (u32)bytes;
    pthread_mutex_unlock(&s_audio_mu);
    return bytes;
}

i32 ls_platform_audio_queued(void) {
    if (!s_pcm) return -1;
    pthread_mutex_lock(&s_audio_mu);
    i32 n = (i32)(s_ring_w - s_ring_r) + s_dev_bytes;
    pthread_mutex_unlock(&s_audio_mu);
    return n;
}

void ls_platform_audio_close(void) {
    if (!s_pcm) return;
    pthread_mutex_lock(&s_audio_mu);
    s_audio_run = 0;
    pthread_mutex_unlock(&s_audio_mu);
    pthread_join(s_audio_thread, NULL);
    s_snd.drop(s_pcm);
    s_snd.close(s_pcm);
    s_pcm = NULL;
}
