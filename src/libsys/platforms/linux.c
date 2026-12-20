#include "../vclock.h"
#include "gamma.h"
#include "envfx.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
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
#include "../audio/audio.h"

static Display    *display = NULL;
static Window      xwindow = 0;
static GC          gc;
static XImage     *ximage  = NULL;
static u8         *surface = NULL;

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
                 PointerMotionMask | ButtonPressMask | ButtonReleaseMask);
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

static void pad_event(pad_t *pd, const struct input_absinfo *abs, const struct input_event *ev) {
    if (ev->type == EV_KEY) {
        int b = -1;
        switch (ev->code) {
        case BTN_SOUTH:  b = PAD_SOUTH; break;
        case BTN_EAST:   b = PAD_EAST; break;
        case BTN_NORTH:  b = PAD_NORTH; break;
        case BTN_WEST:   b = PAD_WEST; break;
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
            for (ssize_t i = 0; i < n / (ssize_t)sizeof(ev[0]); i++) pad_event(&s_pads[k].pad, s_pads[k].abs, &ev[i]);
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

void ls_update_events(system_t *system) {
    pad_poll(system);
    if (!display) return;
    while (XPending(display)) {
        XEvent ev;
        XNextEvent(display, &ev);
        switch (ev.type) {
            case KeyPress:
                if (XLookupKeysym(&ev.xkey, 0) == 'q') system->quit = true;
                break;
            case ClientMessage:
                system->quit = true;
                break;
            case MotionNotify:
                system->motion_x = ev.xmotion.x;
                system->motion_y = ev.xmotion.y;
                break;
            default:
                break;
        }
    }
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

/* Audio platform stubs — ALSA not implemented */
b8   ls_platform_audio_open(i32 sr, i32 ch, i32 bd)   { (void)sr; (void)ch; (void)bd; return true; }
i32  ls_platform_audio_push(const i16 *p, i32 n)      { (void)p; return n; }
i32  ls_platform_audio_queued(void)                   { return -1; }
void ls_platform_audio_close(void)                    { }
