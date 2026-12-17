/*
 * checklist.c — the story checklist (not in the original). See checklist.h.
 *
 * Each step names the game state that shows it done:
 *   ITEM  the object is in the inventory (OBnn, any state letter)
 *   ITEMQ the same, once the last step before it with a test is done: the
 *         object is also on a body the player can search earlier (INVENT.CTX)
 *   DEAD  the persona is dead (ST_VIE = VIE_DEAD), and the second one if given
 *   HERO  the hero persona (ST_HERO) has reached that form
 *   NIGHT the rooms load their night files
 *   ROOM  the hero is in that room, once the last step before it with a test
 *         is done (rooms come back, so a room only counts in its place)
 *   NONE  nothing to test: done when a later step is
 * A done step marks every step before it done: the list is the happy path,
 * so a loaded save ticks everything up to the furthest step it shows.
 *
 * DKE_CHECKLIST_TRACE=1 logs each tick and every change of the signals
 * (objects, deaths, hero, night, room), to check the list against a bot run.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsys/common.h"
#include "libsys/graphics/font.h"
#include "state.h"
#include "actor.h"
#include "world.h"
#include "inventory.h"
#include "checklist.h"

enum { NONE, ITEM, ITEMQ, DEAD, HERO, NIGHT, ROOM };

typedef struct {
    u8 chapter;
    u8 kind;
    i16 a, b;            /* ROOM/HERO/DEAD: the room, form or persona; b: second persona */
    const c8 *obj;       /* ITEM: "OBnn" */
    const c8 *text;
} step_t;

#define S_ITEM(c, o, t)     { c, ITEM, 0, 0, o, t }
#define S_ITEMQ(c, o, t)    { c, ITEMQ, 0, 0, o, t }
#define S_DEAD(c, p, t)     { c, DEAD, p, 0, NULL, t }
#define S_DEAD2(c, p, q, t) { c, DEAD, p, q, NULL, t }
#define S_HERO(c, h, t)     { c, HERO, h, 0, NULL, t }
#define S_ROOM(c, r, t)     { c, ROOM, r, 0, NULL, t }
#define S_NIGHT(c, t)       { c, NIGHT, 0, 0, NULL, t }
#define S_NONE(c, t)        { c, NONE, 0, 0, NULL, t }

static const c8 *const CHAPTER[13] = {
    "", "Barracks", "Contaminated", "Escape", "Lower City", "Sewers", "Traitor",
    "The lights go out", "Outside", "Bogdaran", "Explosion", "The Tomb", "Epilogue" };

static const step_t STEPS[] = {
    S_HERO(1, 1, "Get dressed"),
    S_ITEM(1, "OB38", "Take the sword from the rack"),
    S_ROOM(1, 6, "Past Muldar: Dhorkan's orders"),
    S_ROOM(1, 10, "Cross the platform to the upper square"),
    S_ROOM(1, 27, "Take your post: the guard opens the gate"),
    S_HERO(1, 2, "The Council, the assassin, the poison"),

    S_DEAD(2, 56, "Kill Dulnys"),
    S_NONE(2, "Talk to Thanandar until he is done"),
    S_ITEM(2, "OB91", "The chest by the bed"),
    S_ITEM(2, "OB86", "The gas canister"),
    S_ITEM(2, "OB22", "Father's: the empty flask"),
    S_NONE(2, "Talk to Rylsadhar: Kalhi arrives"),
    S_ITEM(2, "OB81", "The document under the bed"),
    S_ROOM(2, 28, "The archive: talk to Sesekhan"),
    S_ITEM(2, "OB03", "Read it, use the mechanism: the plate"),
    S_ITEM(2, "OB24", "Fill the flask at the stohll barrel"),
    S_ROOM(2, 7, "Weapons room: the battle-ax"),   /* Dulnys carries an OB26 too */
    S_NONE(2, "Gourd in hand: Phedoria, twice"),

    S_ROOM(3, 5, "Balcony, then Bogdaran: talk to him"),
    S_ITEM(3, "OB16", "His key from the shelves"),
    S_ITEM(3, "OB01", "The chest: his old uniform"),
    S_DEAD(3, 42, "Prison: kill the jailer"),
    S_ITEM(3, "OB89", "Search him: the cell keys"),
    S_NONE(3, "Open Kalhi's cell, give her the uniform"),
    S_ROOM(3, 14, "Walk her up: the bluff, the lift down"),

    S_ROOM(4, 15, "Danrys: see Armal Sadak"),
    S_ROOM(4, 18, "Armal's boat: Malrot throws you out"),
    S_NONE(4, "Danrys: the password; Armal: Yong"),
    S_NONE(4, "Stake the jailer's weapon, win Yong"),

    S_ROOM(5, 30, "Jump into the water past the barrier"),
    S_DEAD2(5, 75, 94, "Kill the two Konkalites"),
    S_ROOM(5, 31, "Climb to the Konkalite hall"),
    S_DEAD2(5, 23, 24, "Kill Sordos and Thanandar"),
    S_ITEM(5, "OB15", "Search them: Sordos's key"),
    S_ITEM(5, "OB49", "His chest: the proof against Dhorkan"),
    S_ITEM(5, "OB09", "The handle in the barrel"),
    S_DEAD2(5, 78, 80, "Kill the two door guards"),

    S_ITEMQ(6, "OB06", "Danrys: the flame-thrower"),
    S_ROOM(6, 6, "The proof to Phedoria: Dhorkan flees"),
    S_ITEM(6, "OB93", "The stiletto in his drawer"),
    S_ROOM(6, 46, "The wall passage: your father"),
    S_DEAD(6, 68, "By Armal's: kill the Malrot"),
    S_ITEM(6, "OB32", "Kalhi: the thunderbolt"),
    S_ROOM(6, 21, "Sun God's temple: Thanandar"),
    S_ROOM(6, 22, "The crypt: Zed and the Heart"),
    S_ITEMQ(6, "OB58", "Zed's saber and thunderbolt"),

    S_ITEM(7, "OB02", "Lory: the bow of the crystal key"),
    S_NIGHT(7, "Night falls (temple square)"),
    S_DEAD(7, 32, "Builders' tower: the guard in blue"),
    S_ITEM(7, "OB70", "The diagram on the workbench"),
    S_ITEM(7, "OB12", "Bandor: crystal part 2"),
    S_DEAD(7, 11, "By Armal's: kill Dhorkan"),
    S_ITEMQ(7, "OB18", "His body: part 1 and the map"),
    S_ROOM(7, 13, "The plate opens the bunker"),
    S_ITEM(7, "OB41", "The object from Before"),
    S_ITEM(7, "OB23", "The thunderbolt from Before"),
    S_DEAD(7, 93, "Barracks prison: kill the guard"),
    S_DEAD(7, 76, "Open the cell: kill the Konkalite"),
    S_ITEM(7, "OB19", "Dark mode, hit the bed: part 4"),

    S_NONE(9, "Danrys: ask Bogdaran"),
    S_ROOM(9, 5, "Bogdaran: show him the object"),
    S_NONE(9, "Feint one blow, give him the object"),
    S_ROOM(9, 16, "Tavern backstage: Delia"),
    S_DEAD(9, 90, "Kill the creature (Maor)"),
    S_ITEM(9, "OB40", "Bogdaran oils the object"),

    S_ITEM(10, "OB75", "Inventory: build the crystal key"),
    S_DEAD2(10, 53, 54, "Corridor: the two dark guards"),
    S_ROOM(10, 26, "The key opens the bedroom wall"),
    S_ITEM(10, "OB52", "The parchments"),
    S_ITEM(10, "OB96", "Dark mode, hit the table: the key"),
    S_ROOM(10, 51, "The well: object in, run"),
    S_ITEM(10, "OB51", "The pump blade in the fountain"),
    S_ROOM(10, 40, "Blade on the axle, Dark, jump"),

    S_ROOM(11, 42, "Across the labyrinth: the big door"),
    S_ROOM(11, 44, "Dials 1, 2, 4, 6, then the lever"),
    S_ROOM(11, 43, "Duck the blades (Space)"),
    S_NONE(11, "Levers: left down, right up"),

    S_ROOM(12, 52, "Thanandar explodes: the credits"),
};
#define NSTEPS ((i32)(sizeof(STEPS) / sizeof(STEPS[0])))

static u8 s_done[NSTEPS];
static i32 s_trace = -1;

/* What the trace compares from frame to frame. */
static c8 s_seen[64][5];
static i32 s_nseen, s_vie[100], s_hero = -1, s_room = -1, s_night = -1, s_base;

void checklist_reset(void) {
    memset(s_done, 0, sizeof(s_done));
    s_base = 0;
}

static i32 vie(i32 id) { return *lieu_state_slot(0x190 + id * 4); }

static i32 has_obj(const c8 *obj) {
    c8 names[64][8];
    i32 n = inv_list(names, 64);
    for (i32 i = 0; i < n; i++)
        if (!strncmp(names[i], obj, 4) && !(names[i][4] >= '0' && names[i][4] <= '9')) return 1;
    return 0;
}

static i32 holds(const step_t *s, i32 prev_done) {
    switch (s->kind) {
    case ITEM:  return has_obj(s->obj);
    case ITEMQ: return prev_done && has_obj(s->obj);
    case DEAD:  return vie(s->a) == 2 && (!s->b || vie(s->b) == 2);
    case HERO:  return *lieu_state_slot(0x194) >= s->a && *lieu_state_slot(0x194) < 4;
    case NIGHT: return g_light_char == 'N';
    case ROOM:  return prev_done && state && state->current_level_id == s->a;
    default:    return 0;
    }
}

static void trace_signals(void) {
    i32 room = state ? state->current_level_id : -1;
    i32 hero = *lieu_state_slot(0x194), night = g_light_char == 'N';
    c8 names[64][8];
    i32 n = inv_list(names, 64);
    if (!s_base) {                          /* a new game or a load: the state as it is now */
        s_base = 1;
        s_nseen = 0;
        for (i32 id = 4; id < 100; id++) s_vie[id] = vie(id);
        print("chk: start in room %d, hero %d, night %d, %d objects\n", room, hero, night, n);
    }
    if (room != s_room) print("chk: room %d\n", room);
    if (hero != s_hero) print("chk: hero %d\n", hero);
    if (night != s_night) print("chk: night %d\n", night);
    s_room = room; s_hero = hero; s_night = night;
    for (i32 id = 4; id < 100; id++) {
        i32 v = vie(id);
        if (v == 2 && s_vie[id] != 2) print("chk: dead %d (room %d)\n", id, room);
        s_vie[id] = v;
    }
    for (i32 i = 0; i < n; i++) {
        i32 k = 0;
        while (k < s_nseen && strncmp(s_seen[k], names[i], 4)) k++;
        if (k < s_nseen || s_nseen >= 64) continue;
        memcpy(s_seen[s_nseen++], names[i], 4);
        print("chk: object %s (room %d)\n", names[i], room);
    }
}

void checklist_tick(void) {
    if (!state || state->current_level_id <= 0) return;
    if (s_trace < 0) s_trace = getenv("DKE_CHECKLIST_TRACE") ? 1 : 0;
    if (s_trace) trace_signals();
    for (i32 k = 0; k < NSTEPS; k++) {
        i32 p = k - 1;
        while (p >= 0 && STEPS[p].kind == NONE) p--;
        if (s_done[k] || !holds(&STEPS[k], p < 0 || s_done[p])) continue;
        for (i32 j = 0; j <= k; j++) {
            if (s_trace && !s_done[j])
                print("chk: step %d done%s: %s (room %d)\n", j + 1, j < k ? " (by a later one)" : "",
                      STEPS[j].text, state->current_level_id);
            s_done[j] = 1;
        }
    }
}

static void darken(u32 *fb, i32 fw, i32 fh, i32 x0, i32 y0, i32 w, i32 h) {
    for (i32 y = y0; y < y0 + h && y < fh; y++)
        for (i32 x = x0; x < x0 + w && x < fw; x++)
            if (x >= 0 && y >= 0) fb[y * fw + x] = 0xFF000000u | ((fb[y * fw + x] >> 2) & 0x3F3F3F);
}

void checklist_draw(u32 *fb, i32 fw, i32 fh) {
    i32 next = 0, ndone = 0;
    while (next < NSTEPS && s_done[next]) next++;
    for (i32 k = 0; k < NSTEPS; k++) ndone += s_done[k];
    i32 ch = next < NSTEPS ? STEPS[next].chapter : STEPS[NSTEPS - 1].chapter;
    i32 first = 0, count = 0;
    while (first < NSTEPS && STEPS[first].chapter != ch) first++;
    while (first + count < NSTEPS && STEPS[first + count].chapter == ch) count++;

    const i32 w = 300, lh = 15, x0 = fw - w - 4, y0 = 4;
    darken(fb, fw, fh, x0, y0, w, 8 + (count + 1) * lh);
    c8 line[96];
    if (next < NSTEPS) snprintf(line, sizeof(line), "%d. %s  (%d/%d)", ch, CHAPTER[ch], ndone, NSTEPS);
    else snprintf(line, sizeof(line), "All done  (%d/%d)", ndone, NSTEPS);
    draw_text_at(font_handle, x0 + 6, y0 + 4, line, 0xFFFFE060u);
    for (i32 i = 0; i < count; i++) {
        i32 k = first + i;
        snprintf(line, sizeof(line), "%c %s", s_done[k] ? '+' : k == next ? '>' : '-', STEPS[k].text);
        u32 col = s_done[k] ? 0xFF80C080u : k == next ? 0xFF60FFFFu : 0xFFFFFFFFu;
        draw_text_at(font_handle, x0 + 6, y0 + 4 + (i + 1) * lh, line, col);
    }
}
