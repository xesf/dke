#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "gamma.h"
#include "envfx.h"
#include <windows.h>
#include <xinput.h>
#include <string.h>

#include "../system.h"
#include "../common.h"
#include "../pad.h"
#include "../audio/audio.h"


static HWND window;
static HDC hdc;
static HDC memory_dc;

static u8 *surface = NULL;


static void handle_events(system_t *system, i32 type, i32 key) {
    // VK 'A'..'Z' (P = 80 pauses; the cheat words typed on the pause screen use the rest)
    if (key >= 'A' && key <= 'Z') system->actions[key] = type;
    switch(key) {
        // w
        case 'W':
            system->actions[119] = type;
            break;
        // s
        case 'S':
            system->actions[115] = type;
            break;
        // a
        case 'A':
            system->actions[97] = type;
            break;
        // d
        case 'D':
            system->actions[100] = type;
            break;
        // q
        case 'Q':
            system->actions[113] = type;
            break;
        // e
        case 'E':
            system->actions[101] = type;
            break;
        // r
        case 'R':
            system->actions[114] = type;
            break;
        // t
        case 'T':
            system->actions[116] = type;
            break;
        // l
        case 'L':
            system->actions[108] = type;
            break;
        default:
            break;
    }
}

static void create_window(system_t *system) {
    WNDCLASS wc = {0};
    wc.lpfnWndProc = DefWindowProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = "";
    RegisterClass(&wc);

    window = CreateWindow(
        wc.lpszClassName,
        "",
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        system->width,
        system->height,
        NULL,
        NULL,
        wc.hInstance,
        NULL
    );

    hdc = GetDC(window);
    memory_dc = CreateCompatibleDC(hdc);

    BITMAPINFO bmi = {0};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = system->width;
    bmi.bmiHeader.biHeight = -system->height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = system->bpp * 8;
    bmi.bmiHeader.biCompression = BI_RGB;
    bmi.bmiHeader.biSizeImage = 0;
    bmi.bmiHeader.biXPelsPerMeter = 0;
    bmi.bmiHeader.biYPelsPerMeter = 0;
    bmi.bmiHeader.biClrUsed = 0;
    bmi.bmiHeader.biClrImportant = 0;

    HBITMAP dib = CreateDIBSection(memory_dc, &bmi, DIB_RGB_COLORS, (void**)&surface, NULL, 0);
    SelectObject(memory_dc, dib);

    ShowWindow(window, SW_SHOW);
    ShowCursor(FALSE);              /* _WinMain@16: ShowCursor(0) after win_init_instance */
}


i32 ls_init_instance(system_t *system, i32 width, i32 height, i32 bpp) {
    system->quit = false;
    system->width = width;
    system->height = height;
    system->bpp = bpp;

    surface = (u8 *)malloc(width * height * bpp);

    create_window(system);

    return TRUE;
}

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
    pad_update(system, &p, GetTickCount());
}

void ls_update_events(system_t *system) {
    MSG msg;
    while (PeekMessage(&msg, window, 0, 0, PM_REMOVE)) {
        switch (msg.message) {
            case WM_QUIT:
            case WM_CLOSE:
                system->quit = true;
                break;
            case WM_KEYDOWN:
                handle_events(system, true, msg.wParam);
                break;
            case WM_KEYUP:
                handle_events(system, false, msg.wParam);
                break;
            default:
                break;
        }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    pad_poll(system);
}

inline u32 ls_tick() {
    return GetTickCount();
}

inline void ls_delay(u32 delay) {
    Sleep(delay);
}

void ls_set_title(system_t *system, c8 *title) {
    SetWindowText(window, title);
}

void ls_blit(system_t *system, u32 *front_buffer) {
    memcpy(surface, (u8*)front_buffer, system->width * system->height * system->bpp);
    envfx_apply_pixels((u32 *)surface, system->width * system->height);   /* envfx.h */
    gamma_apply_pixels((u32 *)surface, system->width * system->height);   /* gamma.h */
}

void ls_flip(system_t *system) {
    HDC window_dc = GetDC(window);
    BitBlt(window_dc, 0, 0, system->width, system->height, memory_dc, 0, 0, SRCCOPY);
    ReleaseDC(window, window_dc);
}

void ls_release(system_t *system) {
    free(surface);
}

/* Audio platform stubs — WASAPI not implemented */
b8   ls_platform_audio_open(i32 sr, i32 ch, i32 bd)   { (void)sr; (void)ch; (void)bd; return true; }
i32  ls_platform_audio_push(const i16 *p, i32 n)      { (void)p; return n; }
i32  ls_platform_audio_queued(void)                   { return -1; }
void ls_platform_audio_close(void)                    { }

/* Language ID — mirrors GetSystemDefaultLangID() used in sub_487E30 */
unsigned short ls_platform_get_lang_id(void) {
    return GetSystemDefaultLangID();
}
