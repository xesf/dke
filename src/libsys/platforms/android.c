/*
 * android.c — Android backend (NDK NativeActivity), built by
 * platforms/android/build.sh.
 *
 *   entry  android_main runs on the native_app_glue thread, waits for a
 *          window, changes to the game folder and calls the engine's main()
 *          (compiled as dke_main). ls_update_events drains the looper.
 *   video  the window buffer is 480 lines tall with the screen's aspect;
 *          the 640x480 frame goes in the middle and the compositor scales
 *          it to the screen (exactly 2x on a 1280x960 handheld).
 *   input  gamepad buttons and sticks, keyboards, and touch as the mouse
 *          (a tap clicks, for the menus); Back is Esc.
 *   sound  an AAudio callback drains the ring the engine pushes into.
 *
 * The game data is read from the app's external files folder,
 * /sdcard/Android/data/io.github.xesf.dke/files (see platforms/android/README.md).
 */

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "gamma.h"
#include "envfx.h"
#include "../system.h"
#include "../common.h"
#include "../vclock.h"
#include "../pad.h"
#include "../audio/audio.h"

#define LOG_TAG "dke"

int dke_main(int argc, char **argv);

static struct android_app *s_app;
static ANativeWindow *s_window;
static int s_win_w, s_win_h;            /* window in pixels, for touch */
static int s_buf_w, s_buf_h;            /* window buffer */
static int s_resumed;
static u32 *s_surface;                  /* corrected copy of the frame */
static system_t *s_system;

/* ---- stdout / stderr to logcat ------------------------------------------ */

static void *log_thread(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[1024];
    size_t used = 0;
    for (;;) {
        ssize_t n = read(fd, buf + used, sizeof(buf) - 1 - used);
        if (n <= 0) break;
        used += (size_t)n;
        buf[used] = 0;
        char *start = buf, *nl;
        while ((nl = strchr(start, '\n'))) {
            *nl = 0;
            __android_log_write(ANDROID_LOG_INFO, LOG_TAG, start);
            start = nl + 1;
        }
        used = strlen(start);
        if (used == sizeof(buf) - 1) {           /* a line longer than the buffer */
            __android_log_write(ANDROID_LOG_INFO, LOG_TAG, start);
            used = 0;
        } else {
            memmove(buf, start, used);
        }
    }
    return NULL;
}

static void log_redirect(void) {
    int fds[2];
    if (pipe(fds) != 0) return;
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    dup2(fds[1], 1);
    dup2(fds[1], 2);
    pthread_t t;
    if (pthread_create(&t, NULL, log_thread, (void *)(intptr_t)fds[0]) == 0) pthread_detach(t);
}

/* ---- window --------------------------------------------------------------- */

static void window_setup(ANativeWindow *win) {
    s_window = win;
    if (!win) return;
    s_win_w = ANativeWindow_getWidth(win);
    s_win_h = ANativeWindow_getHeight(win);
    int h = s_system ? s_system->height : 480, w = s_system ? s_system->width : 640;
    s_buf_h = h;
    s_buf_w = s_win_h > 0 ? (s_win_w * h + s_win_h / 2) / s_win_h : w;
    if (s_buf_w < w) s_buf_w = w;           /* taller than 4:3: bars top and bottom */
    if (s_buf_w == w && s_win_h > 0 && s_win_w * h < s_win_h * w)
        s_buf_h = s_win_w > 0 ? (s_win_h * w + s_win_w / 2) / s_win_w : h;
    ANativeWindow_setBuffersGeometry(win, s_buf_w, s_buf_h, WINDOW_FORMAT_RGBX_8888);
}

/* ---- audio ---------------------------------------------------------------- */

#define RING_BYTES (1 << 20)

static AAudioStream *s_stream;
static u8 s_ring[RING_BYTES];
static atomic_int s_r, s_w;                     /* read / write offsets (single producer, single consumer) */
static int s_frame_bytes = 4;

static int ring_used(void) {
    return (atomic_load(&s_w) - atomic_load(&s_r) + RING_BYTES) % RING_BYTES;
}

static aaudio_data_callback_result_t audio_cb(AAudioStream *st, void *user, void *data, int32_t frames) {
    (void)st; (void)user;
    int need = frames * s_frame_bytes;
    int have = ring_used();
    int take = have < need ? have : need;
    int r = atomic_load(&s_r);
    u8 *dst = (u8 *)data;
    int first = RING_BYTES - r < take ? RING_BYTES - r : take;
    memcpy(dst, s_ring + r, (size_t)first);
    memcpy(dst + first, s_ring, (size_t)(take - first));
    atomic_store(&s_r, (r + take) % RING_BYTES);
    if (take < need) memset(dst + take, 0, (size_t)(need - take));   /* underrun: silence */
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    (void)bit_depth;                            /* the engine pushes 16-bit PCM */
    if (s_stream) return true;
    AAudioStreamBuilder *b;
    if (AAudio_createStreamBuilder(&b) != AAUDIO_OK) return false;
    int ch = channels == 1 ? 1 : 2;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(b, ch);
    AAudioStreamBuilder_setSampleRate(b, sample_rate);
    AAudioStreamBuilder_setDataCallback(b, audio_cb, NULL);
    AAudioStream *st = NULL;
    aaudio_result_t r = AAudioStreamBuilder_openStream(b, &st);
    AAudioStreamBuilder_delete(b);
    if (r != AAUDIO_OK || !st) {
        print("audio: AAudio open failed: %s\n", AAudio_convertResultToText(r));
        return false;
    }
    print("audio: AAudio %d Hz, %d channels\n", AAudioStream_getSampleRate(st), AAudioStream_getChannelCount(st));
    s_frame_bytes = ch * 2;
    atomic_store(&s_r, 0);
    atomic_store(&s_w, 0);
    s_stream = st;
    if (s_resumed) AAudioStream_requestStart(st);
    return true;
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    if (!s_stream || !pcm || bytes <= 0) return 0;
    int room = RING_BYTES - 1 - ring_used();
    if (bytes > room) bytes = room;             /* backpressure: drop the rest */
    int w = atomic_load(&s_w);
    int first = RING_BYTES - w < bytes ? RING_BYTES - w : bytes;
    memcpy(s_ring + w, pcm, (size_t)first);
    memcpy(s_ring, (const u8 *)pcm + first, (size_t)(bytes - first));
    atomic_store(&s_w, (w + bytes) % RING_BYTES);
    return bytes;
}

i32 ls_platform_audio_queued(void) {
    return s_stream ? ring_used() : -1;
}

void ls_platform_audio_close(void) {
    if (!s_stream) return;
    AAudioStream_requestStop(s_stream);
    AAudioStream_close(s_stream);
    s_stream = NULL;
}

static void audio_pause(int pause) {
    if (!s_stream) return;
    if (pause) AAudioStream_requestPause(s_stream);
    else AAudioStream_requestStart(s_stream);
}

/* ---- lifecycle ------------------------------------------------------------ */

static void pad_release(void);

static void keys_release(void) {
    if (s_system) memset(s_system->actions, 0, sizeof(s_system->actions));
    pad_release();
}

static void on_cmd(struct android_app *app, int32_t cmd) {
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONFIG_CHANGED:
        if (app->window) window_setup(app->window);
        break;
    case APP_CMD_TERM_WINDOW:
        s_window = NULL;
        break;
    case APP_CMD_LOST_FOCUS:
        keys_release();
        break;
    case APP_CMD_RESUME:
        s_resumed = 1;
        audio_pause(0);
        break;
    case APP_CMD_PAUSE:
        s_resumed = 0;
        audio_pause(1);
        break;
    default:
        break;
    }
}

/* ---- input ---------------------------------------------------------------- */

/* The engine reads Windows virtual-key codes from system->actions[]. A
 * gamepad fills s_pad, which pad_update (libsys/pad.c, layout there) turns
 * into keys once a frame; a keyboard sets its keys directly. */
enum { DIR_UP, DIR_DOWN, DIR_LEFT, DIR_RIGHT, DIR_COUNT };
static pad_t s_pad;
static int s_hat[DIR_COUNT], s_dpad[DIR_COUNT];
static int s_key_l2, s_key_r2, s_trig_l, s_trig_r;

/* Focus lost: the releases will not arrive. */
static void pad_release(void) {
    memset(&s_pad, 0, sizeof(s_pad));
    memset(s_hat, 0, sizeof(s_hat));
    memset(s_dpad, 0, sizeof(s_dpad));
    s_key_l2 = s_key_r2 = s_trig_l = s_trig_r = 0;
}

static void set_key(int vk, int down) {
    if (s_system && vk > 0 && vk < 256) s_system->actions[vk] = down ? 1 : 0;
}

/* Android key code to virtual key; 0 when the game has no use for it. */
static int key_to_vk(int32_t k) {
    if (k >= AKEYCODE_A && k <= AKEYCODE_Z) return 'A' + (k - AKEYCODE_A);
    if (k >= AKEYCODE_0 && k <= AKEYCODE_9) return '0' + (k - AKEYCODE_0);
    if (k >= AKEYCODE_F1 && k <= AKEYCODE_F12) return 112 + (k - AKEYCODE_F1);
    switch (k) {
    case AKEYCODE_ESCAPE: case AKEYCODE_BACK: return 27;
    case AKEYCODE_ENTER: case AKEYCODE_NUMPAD_ENTER: return 13;
    case AKEYCODE_SPACE: return 32;
    case AKEYCODE_TAB: return 9;
    case AKEYCODE_DEL: return 8;
    case AKEYCODE_SHIFT_LEFT: case AKEYCODE_SHIFT_RIGHT: return 0x10;
    case AKEYCODE_CTRL_LEFT: case AKEYCODE_CTRL_RIGHT: return 0x11;
    case AKEYCODE_PAGE_UP: return 33;
    case AKEYCODE_PAGE_DOWN: return 34;
    case AKEYCODE_GRAVE: return 192;
    default: return 0;
    }
}

/* Android key code to pad button; -1 when it is not one. Arrow keys of a
 * keyboard arrive as D-pad codes too, which is the same thing here. */
static int key_to_pad(int32_t k) {
    switch (k) {
    case AKEYCODE_BUTTON_A: case AKEYCODE_DPAD_CENTER: return PAD_SOUTH;   /* some pads send DPAD_CENTER (23) for A */
    case AKEYCODE_BUTTON_B: return PAD_EAST;
    case AKEYCODE_BUTTON_X: return PAD_WEST;
    case AKEYCODE_BUTTON_Y: return PAD_NORTH;
    case AKEYCODE_BUTTON_L1: return PAD_L1;
    case AKEYCODE_BUTTON_R1: return PAD_R1;
    case AKEYCODE_BUTTON_THUMBL: return PAD_L3;
    case AKEYCODE_BUTTON_THUMBR: return PAD_R3;
    case AKEYCODE_BUTTON_START: return PAD_START;
    case AKEYCODE_BUTTON_SELECT: return PAD_SELECT;
    default: return -1;
    }
}

static int32_t on_key(const AInputEvent *e) {
    int32_t k = AKeyEvent_getKeyCode(e);
    int32_t action = AKeyEvent_getAction(e);
    if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP) return 0;
    int down = action == AKEY_EVENT_ACTION_DOWN;
    /* A held key repeats its DOWN event: the state is already set, and a
     * repeat would set a key a screen cleared when it closed. */
    if (down && AKeyEvent_getRepeatCount(e) > 0) return 1;
    if (k == AKEYCODE_VOLUME_UP || k == AKEYCODE_VOLUME_DOWN || k == AKEYCODE_VOLUME_MUTE) return 0;

    switch (k) {
    case AKEYCODE_DPAD_UP:    s_dpad[DIR_UP] = down;    return 1;
    case AKEYCODE_DPAD_DOWN:  s_dpad[DIR_DOWN] = down;  return 1;
    case AKEYCODE_DPAD_LEFT:  s_dpad[DIR_LEFT] = down;  return 1;
    case AKEYCODE_DPAD_RIGHT: s_dpad[DIR_RIGHT] = down; return 1;
    case AKEYCODE_BUTTON_L2:  s_key_l2 = down; return 1;
    case AKEYCODE_BUTTON_R2:  s_key_r2 = down; return 1;
    default: break;
    }
    int b = key_to_pad(k);
    if (b >= 0) { s_pad.b[b] = (u8)down; return 1; }
    int vk = key_to_vk(k);
    if (!vk) {
        /* Name each unknown button once in logcat, to tell what a pad sends. */
        static unsigned char seen[512];
        if (down && k >= 0 && k < 512 && !seen[k]) {
            seen[k] = 1;
            __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "input: key code %d has no mapping", k);
        }
        return 0;
    }
    set_key(vk, down);
    return 1;
}

static void touch_to_game(float x, float y) {
    if (!s_system || s_win_w <= 0 || s_win_h <= 0) return;
    int bx = (int)(x * s_buf_w / s_win_w), by = (int)(y * s_buf_h / s_win_h);
    int gx = bx - (s_buf_w - s_system->width) / 2, gy = by - (s_buf_h - s_system->height) / 2;
    if (gx < 0) gx = 0;
    if (gy < 0) gy = 0;
    if (gx >= s_system->width) gx = s_system->width - 1;
    if (gy >= s_system->height) gy = s_system->height - 1;
    s_system->motion_x = gx;
    s_system->motion_y = gy;
}

static int32_t on_motion(const AInputEvent *e) {
    int32_t source = AInputEvent_getSource(e);
    int32_t action = AMotionEvent_getAction(e) & AMOTION_EVENT_ACTION_MASK;

    if ((source & AINPUT_SOURCE_JOYSTICK) == AINPUT_SOURCE_JOYSTICK) {
        s_pad.lx = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_X, 0);
        s_pad.ly = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Y, 0);
        float hx = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_X, 0);
        float hy = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_HAT_Y, 0);
        s_hat[DIR_LEFT] = hx < -0.5f;   s_hat[DIR_RIGHT] = hx > 0.5f;
        s_hat[DIR_UP] = hy < -0.5f;     s_hat[DIR_DOWN] = hy > 0.5f;
        /* Most pads put the right stick on Z / RZ, some on RX / RY. */
        float rx = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_Z, 0);
        float ry = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RZ, 0);
        float ax = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RX, 0);
        float ay = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RY, 0);
        if (ax * ax + ay * ay > rx * rx + ry * ry) { rx = ax; ry = ay; }
        s_pad.rx = rx; s_pad.ry = ry;
        float lt = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_LTRIGGER, 0);
        float rt = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_RTRIGGER, 0);
        float brake = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_BRAKE, 0);
        float gas = AMotionEvent_getAxisValue(e, AMOTION_EVENT_AXIS_GAS, 0);
        s_trig_l = (lt > brake ? lt : brake) > 0.5f;
        s_trig_r = (rt > gas ? rt : gas) > 0.5f;
        return 1;
    }

    if ((source & AINPUT_SOURCE_TOUCHSCREEN) == AINPUT_SOURCE_TOUCHSCREEN ||
        (source & AINPUT_SOURCE_MOUSE) == AINPUT_SOURCE_MOUSE) {
        if (!s_system) return 1;
        touch_to_game(AMotionEvent_getX(e, 0), AMotionEvent_getY(e, 0));
        if (action == AMOTION_EVENT_ACTION_DOWN) s_system->mouse_left = 2;
        else if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_CANCEL) s_system->mouse_left = 0;
        return 1;
    }
    return 0;
}

static int32_t on_input(struct android_app *app, AInputEvent *e) {
    (void)app;
    switch (AInputEvent_getType(e)) {
    case AINPUT_EVENT_TYPE_KEY: return on_key(e);
    case AINPUT_EVENT_TYPE_MOTION: return on_motion(e);
    default: return 0;
    }
}

/* Drains the looper. While the app is in the background it blocks, so the
 * game is paused rather than running blind. */
static void drain_events(void) {
    for (;;) {
        int active = s_resumed && s_window;
        int events;
        struct android_poll_source *src = NULL;
        int r = ALooper_pollOnce(active ? 0 : 250, NULL, &events, (void **)&src);
        if (src) src->process(s_app, src);
        if (s_app->destroyRequested) {
            /* The engine keeps its state in globals: leave the process. */
            ls_platform_audio_close();
            _exit(0);
        }
        if (r == ALOOPER_POLL_TIMEOUT && s_resumed && s_window) return;
        if (r == ALOOPER_POLL_ERROR) return;
    }
}

/* ---- system.h ------------------------------------------------------------- */

i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    system->quit = false;
    system->width = width;
    system->height = height;
    system->bpp = (i16)bpp;
    s_system = system;
    s_surface = (u32 *)calloc((size_t)width * height, sizeof(u32));
    if (!s_surface) return 0;
    if (s_window) window_setup(s_window);   /* now that the frame size is known */
    return 1;
}

void ls_update_events(system_t *system) {
    /* The press edge (2) lasts one frame, then the button is held (1). */
    if (system->mouse_left == 2) system->mouse_left = 1;
    drain_events();
    for (int i = 0; i < DIR_COUNT; i++) s_pad.b[PAD_UP + i] = (u8)(s_dpad[i] || s_hat[i]);
    s_pad.b[PAD_L2] = (u8)(s_key_l2 || s_trig_l);
    s_pad.b[PAD_R2] = (u8)(s_key_r2 || s_trig_r);
    pad_update(system, &s_pad, ls_tick());
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u32)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void ls_delay(u32 ms) {
    if (vclock_active()) { vclock_advance(ms); return; }
    if (ms) usleep(ms * 1000u);
}

void ls_set_title(system_t *system, c8 *title) { (void)system; (void)title; }

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!s_surface || !front_buffer) return;
    int n = system->width * system->height;
    memcpy(s_surface, front_buffer, (size_t)n * sizeof(u32));
    envfx_apply_pixels(s_surface, n);
    gamma_apply_pixels(s_surface, n);
}

void ls_flip(system_t *system) {
    if (!s_window || !s_surface) return;
    ANativeWindow_Buffer buf;
    if (ANativeWindow_lock(s_window, &buf, NULL) != 0) return;
    int w = system->width, h = system->height;
    int ox = (buf.width - w) / 2, oy = (buf.height - h) / 2;
    u32 *dst = (u32 *)buf.bits;
    if (ox != 0 || oy != 0) memset(dst, 0, (size_t)buf.stride * buf.height * 4);
    if (ox < 0) ox = 0;
    if (oy < 0) oy = 0;
    int cw = w < buf.width ? w : buf.width, ch = h < buf.height ? h : buf.height;
    for (int y = 0; y < ch; y++)
        memcpy(dst + (size_t)(y + oy) * buf.stride + ox, s_surface + (size_t)y * w, (size_t)cw * 4);
    ANativeWindow_unlockAndPost(s_window);
}

void ls_release(system_t *system) {
    (void)system;
    ls_platform_audio_close();
    free(s_surface);
    s_surface = NULL;
}

/* ---- entry ---------------------------------------------------------------- */

void android_main(struct android_app *app) {
    s_app = app;
    app->onAppCmd = on_cmd;
    app->onInputEvent = on_input;
    log_redirect();

    const char *dir = app->activity->externalDataPath ? app->activity->externalDataPath
                                                      : app->activity->internalDataPath;
    if (!dir || chdir(dir) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "no data folder %s", dir ? dir : "(null)");
        ANativeActivity_finish(app->activity);
        return;
    }
    if (access("DATAS", F_OK) != 0 && access("datas", F_OK) != 0)
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG,
                            "no game data in %s: push the game folder there (platforms/android/README.md)", dir);

    /* The engine draws from its first frame: wait for a window. */
    while (!(s_window && s_resumed)) {
        int events;
        struct android_poll_source *src = NULL;
        ALooper_pollOnce(-1, NULL, &events, (void **)&src);
        if (src) src->process(app, src);
        if (app->destroyRequested) return;
    }

    char *argv[] = { "dke", NULL };
    dke_main(1, argv);
    ANativeActivity_finish(app->activity);
    _exit(0);
}
