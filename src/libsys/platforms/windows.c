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

/* ---- full screen (Alt+Enter) ---------------------------------------------
 * A borderless window over the monitor the game is on, the picture scaled to
 * fit and centred on black. Windows 95/98 PCs are too slow to scale it: there
 * the display changes to 640x480, and goes back when the game loses focus. */
#define WINDOW_STYLE (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX)

static b8 s_full;
static RECT s_windowed;                      /* the window's place before */
static i32 s_px, s_py, s_pw = 1, s_ph = 1;   /* the picture in the client area, full screen */

/* Rows y0..y1 of the picture (all of them when it is scaled). */
static void present(HDC dc, const system_t *s, i32 y0, i32 y1) {
    if (s_full && (s_pw != s->width || s_ph != s->height)) {
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchBlt(dc, s_px, s_py, s_pw, s_ph, memory_dc, 0, 0, s->width, s->height, SRCCOPY);
        return;
    }
    i32 x = s_full ? s_px : 0, y = s_full ? s_py : 0;
    BitBlt(dc, x, y + y0, s->width, y1 - y0 + 1, memory_dc, 0, y0, SRCCOPY);
}

void ls_set_fullscreen(system_t *s, b8 on) {
    if (on == s_full) return;
    s_full = on;
    if (on) {
        RECT m;
        GetWindowRect(window, &s_windowed);
#ifdef PLATFORM_WIN9X
        DEVMODE dm;
        memset(&dm, 0, sizeof(dm));
        dm.dmSize = sizeof(dm);
        dm.dmPelsWidth = (DWORD)s->width;
        dm.dmPelsHeight = (DWORD)s->height;
        dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        ChangeDisplaySettings(&dm, CDS_FULLSCREEN);      /* if it cannot, the picture is scaled */
        SetRect(&m, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
#else
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfo(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi)) m = mi.rcMonitor;
        else SetRect(&m, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
#endif
        i32 w = m.right - m.left, h = m.bottom - m.top;
        s_pw = w;
        s_ph = w * s->height / s->width;
        if (s_ph > h) { s_ph = h; s_pw = h * s->width / s->height; }
        s_px = (w - s_pw) / 2;
        s_py = (h - s_ph) / 2;
        SetWindowLong(window, GWL_STYLE, (LONG)(WS_POPUP | WS_VISIBLE));
        SetWindowPos(window, HWND_TOP, m.left, m.top, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
#ifdef PLATFORM_WIN9X
        ChangeDisplaySettings(NULL, 0);
#endif
        SetWindowLong(window, GWL_STYLE, (LONG)(WINDOW_STYLE | WS_VISIBLE));
        SetWindowPos(window, NULL, s_windowed.left, s_windowed.top, s_windowed.right - s_windowed.left,
                     s_windowed.bottom - s_windowed.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_SHOWWINDOW);
    }
    InvalidateRect(window, NULL, FALSE);
}

/* The pointer, in the picture's pixels. */
static void mouse_at(system_t *s, LPARAM lp) {
    i32 x = (i16)LOWORD(lp), y = (i16)HIWORD(lp);
    if (s_full) {
        x = (x - s_px) * s->width / s_pw;
        y = (y - s_py) * s->height / s_ph;
        x = x < 0 ? 0 : x >= s->width ? s->width - 1 : x;
        y = y < 0 ? 0 : y >= s->height ? s->height - 1 : y;
    }
    s->motion_x = x;
    s->motion_y = y;
}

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
#ifdef PLATFORM_WIN9X
            ls_set_fullscreen(s, 0);
#endif
            return 0;
        case WM_SETCURSOR:      /* the game draws its own pointer (WinMain: ShowCursor(0)) */
            if (LOWORD(lp) != HTCLIENT) break;
            SetCursor(NULL);
            return TRUE;
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN:
            if (msg == WM_SYSKEYDOWN && wp == VK_F4) break;    /* Alt+F4 */
            if (msg == WM_SYSKEYDOWN && wp == VK_RETURN) {     /* Alt+Enter */
                if (!(lp & (1L << 30))) ls_set_fullscreen(s, !s_full);    /* not a repeat */
                return 0;
            }
            keys_event(s, &s_keys, (i32)wp, 1);
            return 0;
        case WM_SYSKEYUP:
        case WM_KEYUP:
            if (wp == VK_SNAPSHOT) keys_event(s, &s_keys, VK_SNAPSHOT, 1);   /* sends only its release */
            keys_event(s, &s_keys, (i32)wp, 0);
            return 0;
        case WM_MOUSEMOVE:
            mouse_at(s, lp);
            return 0;
        case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
            mouse_at(s, lp);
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
            if (s_full) {       /* the black around the picture */
                RECT c;
                GetClientRect(w, &c);
                ExcludeClipRect(dc, s_px, s_py, s_px + s_pw, s_py + s_ph);
                FillRect(dc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
                SelectClipRgn(dc, NULL);
            }
            present(dc, s, 0, s->height - 1);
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

    /* The picture is 640x480 and is not scaled in a window: the client area is exactly that. */
    DWORD style = WINDOW_STYLE;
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
        present(hdc, system, s_dirty0, s_dirty1);
#else
    present(hdc, system, 0, system->height - 1);
#endif
}

void ls_release(system_t *system) {
#ifdef PLATFORM_WIN9X
    ls_set_fullscreen(system, 0);               /* the display's own mode */
#endif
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
