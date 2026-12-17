/*
 * checklist.h — the story checklist (not in the original).
 *
 * The happy path of docs/CHECKLIST.md as a list of steps, each ticked from
 * the game state: an object in the inventory, a persona dead, the hero's
 * form, night, or the room. The debug panel's "Story checklist" switch
 * shows the current chapter's steps over the game.
 */
#ifndef CHECKLIST_H
#define CHECKLIST_H

#include "libsys/common.h"

/* Once a frame: tick the steps the game state shows done. */
void checklist_tick(void);

/* A new game or a loaded save: forget the ticks (they come back from the
 * state at once). */
void checklist_reset(void);

/* Draw the current chapter's steps on the frame buffer. */
void checklist_draw(u32 *fb, i32 fw, i32 fh);

#endif
