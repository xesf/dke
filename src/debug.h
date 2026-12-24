/*
 * debug.h — the in-game debug panel (not in the original).
 *
 * The panel opens with ` (backquote) on the desktop or the left stick press
 * (L3) on a pad. It freezes the game and lists switches for the overlays and
 * the render, plus a few actions (give every item, go to a room). Each switch
 * starts from its DKE_* environment variable, so headless runs keep working.
 */
#ifndef DEBUG_H
#define DEBUG_H

#include "libsys/common.h"

typedef enum {
    DBG_FLOOR,      /* DKE_ZONEDBG:   floor, obstacles, stairs; names over personas */
    DBG_ZONES,      /* script zones with their numbers                              */
    DBG_COLL,       /* the actors' collision circles                                */
    DBG_SCRIPT,     /* script state: room, hero, keys, the action piles             */
    DBG_CHECKLIST,  /* DKE_CHECKLIST: the story checklist (checklist.c)             */
    DBG_FPS,        /* DKE_FPS:       frames per second, game and main menu        */
    DBG_NOSHADOW,   /* DKE_NOSHADOW */
    DBG_NOTEX,      /* DKE_NOTEX    */
    DBG_NOZ,        /* DKE_NOZ      */
    DBG_NOOBJ,      /* DKE_NOOBJ    */
    DBG_NOAUTOCAM,  /* DKE_NOAUTOCAM */
    DBG_UNLOCK,     /* DKE_UNLOCK   */
    DBG_COUNT
} debug_flag_e;

/* Whether a switch is on. */
i32 dbg_on(debug_flag_e f);

/* The virtual key that opens the panel (` / pad L3). */
#define DBG_PANEL_KEY 192

/* DBG_FPS: write the number in the top right corner of the frame. */
void debug_draw_fps(i32 fps);

/* Run the panel (blocks until it closes). */
void debug_panel_run(void);

/* A room the panel asked for, once (-1 = none). */
i32 debug_take_goto(void);

#endif
