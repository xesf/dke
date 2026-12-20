#pragma once

/*
 * pad.h — one gamepad layout for every platform.
 *
 * A platform fills a pad_t with the buttons by position and the sticks as
 * -1..1, and calls pad_update once a frame. pad_update turns them into the
 * keys and mouse state the engine reads (system_t.actions, motion_x/y,
 * mouse_left), by context: menu or screen, play, weapon drawn.
 *
 *   Left stick       move; pushed all the way forward, run. After L3 it walks
 *                    the way it points on screen instead (saved setting)
 *   D-pad            move (tank controls), menu selection
 *   South (A/Cross)  Space + Enter: action, OK
 *   East (B/Circle)  C: draw or sheathe; Esc (back) in menus and screens
 *   West (X/Square)  Tab: Light / Dark mode; page switch in the inventory
 *   North (Y/Tri.)   I: inventory
 *   L1 + face button hotkey items 1-4 (South, East, West, North)
 *   R1 + face button hotkey items 5-8
 *   L2               Shift: run, sidestep
 *   R2               Ctrl: attack, with a direction
 *   Right stick      weapon drawn: strike (up forward, left / right to the
 *                    sides, down parries); otherwise the mouse pointer
 *   L3, Select + L2  switch the left stick: tank / screen-relative
 *   R3               left click
 *   Start            Esc: menu
 *   Select           P: pause, on release
 *   Select + Start   ` : debug panel
 *
 * Writes go out only when an output changes, so a key a screen cleared stays
 * cleared until the button is pressed again, and a keyboard on the same
 * device keeps working.
 */

#include "common.h"
#include "system.h"

enum {
    PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH,
    PAD_L1, PAD_R1, PAD_L2, PAD_R2, PAD_L3, PAD_R3,
    PAD_START, PAD_SELECT,
    PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT,
    PAD_BUTTONS
};

typedef struct {
    u8 b[PAD_BUTTONS];
    float lx, ly, rx, ry;   /* -1..1, y down */
} pad_t;

void pad_update(system_t *s, const pad_t *p, u32 now_ms);
