#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "gamma.h"
#include "envfx.h"
#include <windows.h>
#include <mmsystem.h>
#ifndef PLATFORM_WIN9X             /* Windows 95/98 have no XInput */
#include <xinput.h>
#endif
#include <stdlib.h>
#include <string.h>

#include "../system.h"
#include "../common.h"
#include "../pad.h"
#include "../keys.h"
#include "../vclock.h"
#include "../audio/audio.h"


static HWND window;
static HDC hdc;
static HDC memory_dc;

static u8 *surface = NULL;
#ifdef PLATFORM_WIN9X
#include "../frame_diff.h"
static i32 s_dirty0, s_dirty1 = -1;         /* rows the last ls_blit changed */
#endif

static system_t *s_sys;
static keys_t s_keys;

static LRESULT CALLBACK window_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
    system_t *s = s_sys;
    if (!s) return DefWindowProc(w, msg, wp, lp);
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            s->quit = true;
            return 0;
        case WM_KILLFOCUS:
            keys_release_all(s, &s_keys);
            return 0;
        case WM_SETCURSOR:      /* the game draws its own pointer (WinMain: ShowCursor(0)) */
            if (LOWORD(lp) != HTCLIENT) break;
            SetCursor(NULL);
            return TRUE;
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN:
            if (msg == WM_SYSKEYDOWN && wp == VK_F4) break;    /* Alt+F4 */
            keys_event(s, &s_keys, (i32)wp, 1);
            return 0;
        case WM_SYSKEYUP:
        case WM_KEYUP:
            if (wp == VK_SNAPSHOT) keys_event(s, &s_keys, VK_SNAPSHOT, 1);   /* sends only its release */
            keys_event(s, &s_keys, (i32)wp, 0);
            return 0;
        case WM_MOUSEMOVE:
            s->motion_x = (i16)LOWORD(lp);
            s->motion_y = (i16)HIWORD(lp);
            return 0;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
            s->motion_x = (i16)LOWORD(lp);
            s->motion_y = (i16)HIWORD(lp);
            SetCapture(w);      /* a release outside the window still arrives */
            keys_mouse(s, &s_keys, msg == WM_LBUTTONDOWN ? 0 : msg == WM_RBUTTONDOWN ? 1 : 2, 1);
            return 0;
        case WM_LBUTTONUP: case WM_RBUTTONUP: case WM_MBUTTONUP:
            keys_mouse(s, &s_keys, msg == WM_LBUTTONUP ? 0 : msg == WM_RBUTTONUP ? 1 : 2, 0);
            if (!(wp & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON))) ReleaseCapture();
            return 0;
        case WM_PAINT: {        /* redraw after being covered */
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(w, &ps);
            BitBlt(dc, 0, 0, s->width, s->height, memory_dc, 0, 0, SRCCOPY);
            EndPaint(w, &ps);
            return 0;
        }
        default:
            break;
    }
    return DefWindowProc(w, msg, wp, lp);
}

static void create_window(system_t *system) {
    WNDCLASS wc = {0};
    wc.lpfnWndProc = window_proc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = "DKE";
    RegisterClass(&wc);

    /* The picture is 640x480 and is not scaled: the client area is exactly that. */
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r;
    SetRect(&r, 0, 0, system->width, system->height);
    AdjustWindowRect(&r, style, FALSE);
    window = CreateWindow(wc.lpszClassName, system->title ? system->title : "DKE", style | WS_VISIBLE,
                          CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                          NULL, NULL, wc.hInstance, NULL);

    hdc = GetDC(window);
    memory_dc = CreateCompatibleDC(hdc);

    BITMAPINFO bmi = {0};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = system->width;
    bmi.bmiHeader.biHeight = -system->height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = system->bpp * 8;
    bmi.bmiHeader.biCompression = BI_RGB;
    HBITMAP dib = CreateDIBSection(memory_dc, &bmi, DIB_RGB_COLORS, (void**)&surface, NULL, 0);
    SelectObject(memory_dc, dib);

    ShowWindow(window, SW_SHOW);
}


i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    system->quit = false;
    system->width = width;
    system->height = height;
    system->bpp = bpp;

    timeBeginPeriod(1);         /* 1 ms steps for ls_tick and ls_delay */
    s_sys = system;
    create_window(system);
    return window && surface;
}

#ifdef PLATFORM_WIN9X
static void pad_poll(system_t *system) { (void)system; }
#else
/* XInput pads (Xbox and compatibles; Steam Input presents others as one),
 * loaded at run time so a system without the DLL still starts. The first
 * pad connected is read once a frame into the shared layout (libsys/pad.c). */
typedef DWORD (WINAPI *xinput_get_state_fn)(DWORD, XINPUT_STATE *);
static xinput_get_state_fn s_xinput_get_state;

static void pad_poll(system_t *system) {
    static int loaded;
    if (!loaded) {
        static const char *dlls[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
        loaded = 1;
        for (int i = 0; i < 3 && !s_xinput_get_state; i++) {
            HMODULE m = LoadLibraryA(dlls[i]);
            if (m) s_xinput_get_state = (xinput_get_state_fn)(void (*)(void))GetProcAddress(m, "XInputGetState");
        }
    }
    pad_t p;
    memset(&p, 0, sizeof(p));
    XINPUT_STATE st;
    for (DWORD i = 0; s_xinput_get_state && i < 4; i++) {
        memset(&st, 0, sizeof(st));
        if (s_xinput_get_state(i, &st) != ERROR_SUCCESS) continue;
        const XINPUT_GAMEPAD *g = &st.Gamepad;
        WORD b = g->wButtons;
        p.b[PAD_SOUTH]  = (b & XINPUT_GAMEPAD_A) != 0;
        p.b[PAD_EAST]   = (b & XINPUT_GAMEPAD_B) != 0;
        p.b[PAD_WEST]   = (b & XINPUT_GAMEPAD_X) != 0;
        p.b[PAD_NORTH]  = (b & XINPUT_GAMEPAD_Y) != 0;
        p.b[PAD_L1]     = (b & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
        p.b[PAD_R1]     = (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
        p.b[PAD_L2]     = g->bLeftTrigger > 128;
        p.b[PAD_R2]     = g->bRightTrigger > 128;
        p.b[PAD_L3]     = (b & XINPUT_GAMEPAD_LEFT_THUMB) != 0;
        p.b[PAD_R3]     = (b & XINPUT_GAMEPAD_RIGHT_THUMB) != 0;
        p.b[PAD_START]  = (b & XINPUT_GAMEPAD_START) != 0;
        p.b[PAD_SELECT] = (b & XINPUT_GAMEPAD_BACK) != 0;
        p.b[PAD_UP]     = (b & XINPUT_GAMEPAD_DPAD_UP) != 0;
        p.b[PAD_DOWN]   = (b & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
        p.b[PAD_LEFT]   = (b & XINPUT_GAMEPAD_DPAD_LEFT) != 0;
        p.b[PAD_RIGHT]  = (b & XINPUT_GAMEPAD_DPAD_RIGHT) != 0;
        p.lx = g->sThumbLX / 32768.0f;
        p.ly = -g->sThumbLY / 32768.0f;             /* up is positive here */
        p.rx = g->sThumbRX / 32768.0f;
        p.ry = -g->sThumbRY / 32768.0f;
        break;
    }
    pad_update(system, &p, ls_tick());
}
#endif

void ls_update_events(system_t *system) {
    s_sys = system;
    keys_frame(system, &s_keys);
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) system->quit = true;
        DispatchMessage(&msg);
    }
    pad_poll(system);
}

u32 ls_tick(void) {
    if (vclock_active()) return vclock_tick();
    return timeGetTime();
}

void ls_delay(u32 delay) {
    if (vclock_active()) { vclock_advance(delay); return; }
    Sleep(delay);
}

void ls_set_title(system_t *system, c8 *title) {
    (void)system;
    SetWindowText(window, title);
}

void ls_blit(system_t *system, u32 *front_buffer) {
    if (!surface || !front_buffer) return;
#ifdef PLATFORM_WIN9X
    /* The colour order differs from the engine's: keep the corrected frame
     * apart and convert only what changed. */
    static u32 *shown;
    static frame_diff_t diff;
    if (!shown) shown = (u32 *)calloc((size_t)system->width * system->height, sizeof(u32));
    if (!shown) return;
    frame_diff_update(&diff, shown, front_buffer, system->width, system->height);
    s_dirty0 = system->height;
    s_dirty1 = -1;
    for (i32 y = 0; y < system->height; y++) {
        i32 a = diff.x0[y], len = diff.x1[y] - a + 1;
        if (len <= 0) continue;
        u32 *out = (u32 *)surface + y * system->width + a;
        memcpy(out, shown + y * system->width + a, (size_t)len * sizeof(u32));
        pixels_swap_rb(out, len);
        if (y < s_dirty0) s_dirty0 = y;
        s_dirty1 = y;
    }
#else
    i32 n = system->width * system->height;
    memcpy(surface, front_buffer, (size_t)n * system->bpp);
    envfx_apply_pixels((u32 *)surface, n);   /* envfx.h */
    gamma_apply_pixels((u32 *)surface, n);   /* gamma.h */
    pixels_swap_rb((u32 *)surface, n);
#endif
}

void ls_flip(system_t *system) {
    GdiFlush();
#ifdef PLATFORM_WIN9X
    if (s_dirty1 >= s_dirty0)
        BitBlt(hdc, 0, s_dirty0, system->width, s_dirty1 - s_dirty0 + 1, memory_dc, 0, s_dirty0, SRCCOPY);
#else
    BitBlt(hdc, 0, 0, system->width, system->height, memory_dc, 0, 0, SRCCOPY);
#endif
}

void ls_release(system_t *system) {
    (void)system;                            /* the DIB section owns the pixels */
    s_sys = NULL;
    timeEndPeriod(1);
}

/* ---- audio: waveOut -------------------------------------------------------
 * One buffer per push, as macos.m does with its AudioQueue: a push copies,
 * queues and returns; finished buffers are freed on the next call. */
static HWAVEOUT s_wave;
static CRITICAL_SECTION s_wave_cs;
static i32 s_wave_cs_ready, s_wave_bytes;    /* bytes queued and not yet played */
typedef struct wave_buf { WAVEHDR h; struct wave_buf *next; } wave_buf_t;
static wave_buf_t *s_wave_head, *s_wave_tail;

static void wave_reap(void) {                /* lock held; buffers finish in order */
    while (s_wave_head && (s_wave_head->h.dwFlags & WHDR_DONE)) {
        wave_buf_t *b = s_wave_head;
        s_wave_head = b->next;
        if (!s_wave_head) s_wave_tail = NULL;
        s_wave_bytes -= (i32)b->h.dwBufferLength;
        waveOutUnprepareHeader(s_wave, &b->h, sizeof(b->h));
        free(b);
    }
}

b8 ls_platform_audio_open(i32 sample_rate, i32 channels, i32 bit_depth) {
    if (!s_wave_cs_ready) { InitializeCriticalSection(&s_wave_cs); s_wave_cs_ready = 1; }
    if (s_wave) return true;
    WAVEFORMATEX f = {0};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = (WORD)channels;
    f.nSamplesPerSec = (DWORD)sample_rate;
    f.wBitsPerSample = (WORD)bit_depth;
    f.nBlockAlign = (WORD)(channels * bit_depth / 8);
    f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    MMRESULT r = waveOutOpen(&s_wave, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL);
    if (r != MMSYSERR_NOERROR) {
        print("audio: waveOutOpen failed (%u), no sound\n", (u32)r);
        s_wave = NULL;
    }
    return true;                             /* without a device the game runs silent */
}

i32 ls_platform_audio_push(const i16 *pcm, i32 bytes) {
    if (!s_wave) return bytes;
    if (!pcm || bytes <= 0) return 0;
    wave_buf_t *b = (wave_buf_t *)calloc(1, sizeof(*b) + (size_t)bytes);
    if (!b) return 0;
    b->h.lpData = (LPSTR)(b + 1);
    b->h.dwBufferLength = (DWORD)bytes;
    memcpy(b->h.lpData, pcm, (size_t)bytes);
    EnterCriticalSection(&s_wave_cs);
    wave_reap();
    b8 ok = waveOutPrepareHeader(s_wave, &b->h, sizeof(b->h)) == MMSYSERR_NOERROR;
    if (ok && waveOutWrite(s_wave, &b->h, sizeof(b->h)) != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(s_wave, &b->h, sizeof(b->h));
        ok = false;
    }
    if (ok) {
        if (s_wave_tail) s_wave_tail->next = b; else s_wave_head = b;
        s_wave_tail = b;
        s_wave_bytes += bytes;
    }
    LeaveCriticalSection(&s_wave_cs);
    if (!ok) free(b);
    return ok ? bytes : 0;
}

i32 ls_platform_audio_queued(void) {
    if (!s_wave) return -1;
    EnterCriticalSection(&s_wave_cs);
    wave_reap();
    i32 n = s_wave_bytes;
    LeaveCriticalSection(&s_wave_cs);
    return n;
}

void ls_platform_audio_close(void) {
    if (!s_wave) return;
    EnterCriticalSection(&s_wave_cs);
    waveOutReset(s_wave);                    /* marks every buffer done */
    wave_reap();
    waveOutClose(s_wave);
    s_wave = NULL;
    LeaveCriticalSection(&s_wave_cs);
}

/* Language ID — mirrors GetSystemDefaultLangID() used in sub_487E30 */
unsigned short ls_platform_get_lang_id(void) {
    return GetSystemDefaultLangID();
}
