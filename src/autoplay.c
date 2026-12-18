/*
 * autoplay.c — headless playthrough bot (DKE_AUTOPLAY=1).
 *
 * Not part of the original game. It drives the player through the level
 * scripts to find blockers. In each room it stands in every script zone,
 * faces each of 8 headings and presses the action key, then uses every held
 * item there. A try after which a script variable takes a value it never
 * had counts as progress and re-opens every try in every room. Zones that
 * send the player to another room are remembered as exits and only taken
 * when the room has nothing left to try, toward the room with the most
 * untried work. Dialogue is advanced, fights are fought with the
 * alternate control scheme, and the hero cannot die (DKE_AUTOPLAY_MORTAL=1
 * to allow it).
 *
 * Log lines start with "auto:". "auto: STUCK" means no reachable room has
 * a try left.
 *
 * Pair with DKE_FASTCLOCK=<ms> (virtual clock), DKE_NOAUDIO=1, DKE_NOMOVIE=1.
 *
 * Plan mode (DKE_AUTOPLAY_PLAN=<file>) does not search: it plays a list of
 * steps, one per line, teleporting into each zone (see tools/story.plan):
 *   <room> <zone> any        press action facing each of 8 headings until a
 *                            script variable changes
 *   <room> <zone> z<n>       face the centre of zone n, press action
 *   <room> <zone> h<hex>     face BAM heading <hex>, press action
 *   <room> <zone> use:OBnnX  use the held item OBnnX there
 *   <room> <zone> exit       press action (all headings) until the room changes
 *   <room> 0 wait:<ms>       let the scripts run
 *   <room> <zone> stand:<ms> stand in the zone (no key) for <ms>
 *   <room> 0 fight:<id>      go to persona <id>, draw, strike until it is dead
 *   <room> 0 strike:<id>     go to persona <id>, draw, strike once (a feint: Bogdaran)
 *   <room> <z> lift:<ms>     teleport into zone z and wait <ms>, even while a scene holds the hero
 *   <room> 0 save:<slot>     save the game to SAVE<slot> (resume: DKE_LOADGAME=<slot>
 *                            DKE_AUTOPLAY_FROM=<plan line after it>)
 *   <room> 0 hold:OBnnX      put the item in hand (inventory Space, no use event)
 *   <room> <zone> talk:<id>  stand by persona <id> inside its zone <zone>, face it, press action
 *   <room> 0 inv             open the inventory screen (I) once: it combines the crystal key
 *   <room> 0 mode:<0|1>      Tab until the walk set is Dark (0) or Light (1), as ST_SPECIAL_MODE
 * DKE_AUTOPLAY_QUIT=1 quits 3 s after the plan completes or fails.
 * '#' starts a comment. A step that changes nothing after a few tries stops
 * the plan ("auto: PLAN step n FAILED").
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "autoplay.h"
#include "autoplay_graph.h"
#include "actor.h"
#include "entity.h"
#include "state.h"
#include "lieu_cb.h"
#include "lieu_action.h"
#include "dialogue.h"
#include "cjr.h"
#include "inventory.h"
#include "menu/screens.h"
#include "nav_grid.h"
#include "scene.h"
#include "libsys/common.h"

extern i32 g_control_scheme;                 /* combat_player.c */

#define ST_BYTES   0xFA0
#define ST_SLOTS   (ST_BYTES / 4)
#define HEADINGS   8
#define MAX_ITEMS  64
#define TRIES      (HEADINGS + MAX_ITEMS)
#define ZONES      41
#define ROOMS      100
#define SEEN       12

enum { PH_IDLE, PH_WALK, PH_MOVE, PH_PRESS, PH_WAIT };

static i32 s_on = -1;
static i32 s_level = -1;
static i32 s_phase = PH_IDLE;
static u32 s_t_phase, s_t_enter, s_t_free;
static i32 s_zone, s_head, s_item, s_is_exit; /* current try */
static u8  s_tried[ROOMS][ZONES][TRIES];
static i8  s_exit[ROOMS][ZONES];             /* target room, 0 = not an exit (known) */
static u8  s_exit_known[ROOMS][ZONES];
static u8  s_exit_seeded[ROOMS][ZONES];      /* from the level script: stays an exit even when it refuses now */
static u8  s_room_zone[ROOMS][ZONES];        /* zone seen in that room */
static i32 s_visits[ROOMS];
static u8  s_unreach[ROOMS][ZONES];      /* walk gave up this epoch */
static i32 s_last_room = -1, s_last_zone = -1;
static u32 s_t_last_try;
static u8  s_volatile[ST_SLOTS];
static i32 s_seen[ST_SLOTS][SEEN];
static u8  s_nseen[ST_SLOTS];
static i32 s_snap[ST_SLOTS], s_idle[ST_SLOTS];
static i32 s_stuck_logged;
static i32 s_progress_total;
static u32 s_t_busy;
static c8  s_items[MAX_ITEMS][8];
static i32 s_nitems;

i32 autoplay_active(void) {
    if (s_on < 0) {
        s_on = getenv("DKE_AUTOPLAY") != NULL;
        if (s_on) {
#ifdef _WIN32
            _putenv("DKE_AUTOADV=1");
#else
            setenv("DKE_AUTOADV", "1", 0);
#endif
            g_control_scheme = 1;            /* Ctrl alone fights */
        }
    }
    return s_on;
}

static u32 now(void) { return state ? state->current_game_time : 0; }
static void snap(i32 *dst) { memcpy(dst, lieu_state_slot(0), ST_BYTES); }

/* Only a value a slot never held counts as progress. */
static i32 seen_add(i32 i, i32 v) {
    for (i32 k = 0; k < s_nseen[i]; k++) if (s_seen[i][k] == v) return 0;
    if (s_nseen[i] >= SEEN) { s_volatile[i] = 1; return 0; }
    s_seen[i][s_nseen[i]++] = v;
    return 1;
}

/* Slots that change while the bot does nothing are timers / counters. */
static void learn_volatile(void) {
    const i32 *cur = lieu_state_slot(0);
    for (i32 i = 0; i < ST_SLOTS; i++)
        if (cur[i] != s_idle[i]) { s_volatile[i] = 1; seen_add(i, cur[i]); }
    snap(s_idle);
}

static i32 changed_since(const i32 *base, i32 *first) {
    const i32 *cur = lieu_state_slot(0);
    i32 n = 0;
    for (i32 i = 0; i < ST_SLOTS; i++) {
        if (s_volatile[i] || cur[i] == base[i]) continue;
        if (i == 0x0C / 4 || i == 0x04 / 4) continue;          /* action / up-down keys */
        if (!seen_add(i, cur[i])) continue;
        if (!n && first) *first = i * 4;
        n++;
    }
    return n;
}

/* ignore:<persona> (plan): an opponent the bot leaves alone in this room (Thanandar in the Tomb,
 * whom only the levers stop). */
static i32 s_ignore_persona = -1;

/* The opponent the current fight step names (-1 none), set every tick before enemy(). */
static i32 s_want_persona = -1;

/* The drawn opponent to fight: the one the plan's fight step names if it is drawn, else the
 * nearest. Two Konkalites in the sewers (30): the first slot can hold the one across the water,
 * out of reach, while the other one stands by the hero. */
static entity_t *enemy(void) {
    entity_t *c[2] = { g_companion_entity, g_secondary_companion_entity }, *best = NULL;
    f64 bd = 0;
    entity_t *p = g_player_entity;
    for (i32 i = 0; i < 2; i++) {
        if (!(c[i] && EDESC(c[i]) && E32(c[i], 0xB0) != s_ignore_persona && E32(c[i], 0xD60) &&
              *(i32 *)(EDESC(c[i]) + 0x84) > 0 && E32(c[i], 0x70) > 0))
            continue;
        if (E32(c[i], 0xB0) == s_want_persona) return c[i];
        f64 dx = 0, dz = 0;
        if (p && EROOT(p) && EROOT(c[i])) {
            dx = (f64)EROOT(c[i])->pos[0] - EROOT(p)->pos[0];
            dz = (f64)EROOT(c[i])->pos[2] - EROOT(p)->pos[2];
        }
        if (!best || dx * dx + dz * dz < bd) { best = c[i]; bd = dx * dx + dz * dz; }
    }
    return best;
}

static void teleport_one(entity_t *p, i32 x, i32 z, i32 head) {
    nav_snap_to_walkable(&x, &z);
    EROOT(p)->pos[0] = x;
    EROOT(p)->pos[2] = z;
    EROOT(p)->pos[1] = actor_floor_height(x, z, p);
    EROOT(p)->rot[2] = head;
    /* A looping clip with flag 0x2000 puts the actor back where it started (+0xE88/+0xE90, sub_41CCB7). */
    E32(p, 0xE88) = x; E32(p, 0xE8C) = EROOT(p)->pos[1]; E32(p, 0xE90) = z;
    E32(p, 0xCEC) = 0;
    E32(p, 0xCF4) = 0;
}

/* escort:<persona> (plan): a persona that follows the hero comes along when the bot teleports
 * him, and drops the walk it had going. A follower left 600 behind walks after the hero around
 * the obstacles (waypoints, +0xCBC = 3); a permanent join that lands then (JOINDREPERM) takes
 * the walk update's facing branch, and sub_428714 never clears a state-3 walk there: the
 * follower's next clip waits for the walk for good. That is the tavern's creature scene (16):
 * Delia's SP10DIA51 on pile 1 never started. A player does not leave Delia 600 behind. */
static i32 s_escort = -1;

static void teleport(entity_t *p, i32 x, i32 z, i32 head) {
    teleport_one(p, x, z, head);
    if (p != g_player_entity || s_escort < 0) return;
    entity_t *f = actor_find(s_escort);
    if (!f || !EROOT(f) || !EDESC(f) || EDESC(f)[0x96] || E32(f, 0xD60)) return;
    E32(f, 0xCBC) = 0; E32(f, 0xD14) = 0; E32(f, 0xC44) = 0; E32(f, 0xCDC) = 1;
    teleport_one(f, x + 30000, z, head);
}

static i32 room_ok(i32 r) { return r > 0 && r < ROOMS; }
static i32 s_route[64], s_nroute = -1;
static i32 route_goal(void);

/* Seed the exits the level script is known to have (zone n runs trigger n). Zones whose trigger
 * can reach several rooms are left to be learned. */
static void seed_exits(i32 r) {
    if (!room_ok(r)) return;
    route_goal();
    for (u32 i = 0; i < sizeof k_zone_exits / sizeof k_zone_exits[0]; i++) {
        i32 z = k_zone_exits[i][1];
        if (k_zone_exits[i][0] != r || z <= 0 || z >= ZONES || s_exit_known[r][z]) continue;
        i32 n = 0;
        for (u32 j = 0; j < sizeof k_zone_exits / sizeof k_zone_exits[0]; j++)
            n += k_zone_exits[j][0] == r && k_zone_exits[j][1] == z;
        i32 tgt = k_zone_exits[i][2];
        if (n != 1) {                           /* several targets: seed the one the route wants */
            tgt = 0;
            for (u32 j = 0; j < sizeof k_zone_exits / sizeof k_zone_exits[0]; j++)
                if (k_zone_exits[j][0] == r && k_zone_exits[j][1] == z)
                    for (i32 k = 0; k < s_nroute; k++)
                        if (s_route[k] == k_zone_exits[j][2] && !tgt) tgt = k_zone_exits[j][2];
            if (!tgt) continue;
        }
        s_exit_known[r][z] = 1;
        s_exit_seeded[r][z] = 1;
        s_exit[r][z] = (i8)tgt;
    }
}

/* DKE_AUTOPLAY_ROUTE="2,8,10,20": rooms in story order. A room counts as done once its tries are
 * exhausted; exits toward the first undone route room are preferred. */
static i32 s_budget[ROOMS];                   /* per-room try budget from "room:n", -1 = default */
static u8  s_done[ROOMS];
static i32 route_goal(void) {
    if (s_nroute < 0) {
        s_nroute = 0;
        for (i32 i = 0; i < ROOMS; i++) s_budget[i] = -1;
        const c8 *e = getenv("DKE_AUTOPLAY_ROUTE");
        while (e && *e && s_nroute < 64) {
            s_route[s_nroute++] = atoi(e);
            const c8 *col = strchr(e, ':'), *com = strchr(e, ',');
            if (col && (!com || col < com) && room_ok(atoi(e))) s_budget[atoi(e)] = atoi(col + 1);
            const c8 *c = strchr(e, ',');
            e = c ? c + 1 : NULL;
        }
    }
    for (i32 i = 0; i < s_nroute; i++)
        if (room_ok(s_route[i]) && !s_done[s_route[i]]) return s_route[i];
    return 0;
}

/* Untried work left in room r (zones seen there so far). */
static i32 room_left(i32 r) {
    if (!room_ok(r)) return 0;
    if (!s_visits[r]) return 1000;                       /* never entered */
    i32 n = 0;
    for (i32 z = 1; z < ZONES; z++) {
        if (!s_room_zone[r][z] || (s_exit_known[r][z] && s_exit[r][z])) continue;
        for (i32 k = 0; k < HEADINGS + s_nitems; k++) n += !s_tried[r][z][k];
    }
    return n;
}

/* Next untried (zone, heading-or-item) in this room, exits excluded. */
static i32 s_px, s_pz, s_tries_here;
/* First room to enter from `from` to reach `goal` over the static exit graph (0 if none). */
static i32 next_hop(i32 from, i32 goal) {
    enum { N = 128 };
    i32 first[N] = {0}, q[N], h = 0, t = 0;
    u8 seen[N] = {0};
    if (from == goal || from >= N || goal >= N) return 0;
    seen[from] = 1; q[t++] = from;
    while (h < t) {
        i32 a = q[h++];
        for (u32 i = 0; i < sizeof k_room_edges / sizeof k_room_edges[0]; i++) {
            if (k_room_edges[i][0] != a) continue;
            i32 b = k_room_edges[i][1];
            if (seen[b]) continue;
            seen[b] = 1; first[b] = a == from ? b : first[a];
            if (b == goal) return first[b];
            q[t++] = b;
        }
    }
    return 0;
}
static i32 on_route(i32 r) {
    route_goal();
    for (i32 i = 0; i < s_nroute; i++) if (s_route[i] == r) return 1;
    return s_nroute == 0;
}
/* Off-route room while following a route: poke only the nearest untried zone (the way back is
 * usually where you arrive), one heading, no items. */
static i32 next_try_near(void) {
    i32 r = s_level, bz = 0;
    i64 bd = 1LL << 60;
    for (i32 z = 1; z < ZONES; z++) {
        i32 cx, cz, sx, sz, act;
        if (!lieu_zone_get(z, &cx, &cz, &sx, &sz, &act)) continue;
        s_room_zone[r][z] = 1;
        if ((s_exit_known[r][z] && s_exit[r][z]) || s_unreach[r][z] || s_tried[r][z][0]) continue;
        i64 d = (i64)(cx - s_px) * (cx - s_px) + (i64)(cz - s_pz) * (cz - s_pz);
        if (d < bd) { bd = d; bz = z; }
    }
    if (!bz) return 0;
    s_zone = bz; s_head = 0; s_item = -1; s_is_exit = 0;
    s_tried[r][bz][0] = 1;
    return 1;
}
static i32 hop_exit_known(void) {
    i32 goal = route_goal(), h = goal ? next_hop(s_level, goal) : 0;
    for (i32 z = 1; h && z < ZONES; z++)
        if (s_exit_known[s_level][z] && s_exit[s_level][z] == h && !s_unreach[s_level][z]) return 1;
    return 0;
}
static i32 next_try(void) {
    if (!on_route(s_level) && hop_exit_known()) return 0;     /* off route: leave as soon as the way is known */
    if (!on_route(s_level)) return next_try_near();
    i32 r = s_level;
    for (i32 pass = 0; pass < 2; pass++) {
        for (i32 z = 1; z < ZONES; z++) {
            i32 cx, cz, sx, sz, act;
            if (!lieu_zone_get(z, &cx, &cz, &sx, &sz, &act)) continue;
            s_room_zone[r][z] = 1;
            if (s_exit_known[r][z] && s_exit[r][z]) continue;
            if (s_unreach[r][z]) continue;
            i32 lo = pass == 0 ? 0 : HEADINGS, hi = pass == 0 ? HEADINGS : HEADINGS + s_nitems;
            for (i32 k = lo; k < hi; k++) {
                if (s_tried[r][z][k]) continue;
                s_zone = z;
                s_head = k < HEADINGS ? k : 0;
                s_item = k < HEADINGS ? -1 : k - HEADINGS;
                s_is_exit = 0;
                s_tried[r][z][k] = 1;
                return 1;
            }
        }
    }
    return 0;
}

/* Room exhausted: take the exit toward the room with the most work left
 * (one hop; ties go to the least visited). */
static i32 pick_exit(void) {
    i32 r = s_level, best = -1, best_left = 0, best_vis = 1 << 30, goal = route_goal();
    for (i32 z = 1; z < ZONES; z++) {
        i32 cx, cz, sx, sz, act;
        if (!s_exit_known[r][z] || !s_exit[r][z] || s_unreach[r][z]) continue;
        if (!lieu_zone_get(z, &cx, &cz, &sx, &sz, &act)) continue;
        i32 t = s_exit[r][z], left = room_left(t);
        if (goal && t == goal) { left += 100000; }
        else if (goal && t == next_hop(r, goal)) { left += 50000; }
        if (left > best_left || (left == best_left && s_visits[t] < best_vis)) {
            best = z; best_left = left; best_vis = s_visits[t];
        }
    }
    if (best < 0) {
        for (i32 z = 1; z < ZONES; z++)
            if (s_exit_known[r][z] && s_exit[r][z]) {
                i32 cx, cz, sx, sz, act;
                print("auto: pick_exit L%d zone %d -> %d unreach=%d zone_get=%d\n", r, z, s_exit[r][z], s_unreach[r][z], lieu_zone_get(z, &cx, &cz, &sx, &sz, &act));
            }
        return 0;
    }
    /* Nothing left anywhere next door: wander to the least visited room. */
    s_zone = best; s_head = 0; s_item = -1; s_is_exit = 1;
    return 1;
}

/* First zone containing (x,z), as lieu_detect_zone tests them. */
static i32 zone_at(i32 x, i32 z) {
    for (i32 i = 1; i < ZONES; i++) {
        i32 cx, cz, sx, sz, act;
        if (!lieu_zone_get(i, &cx, &cz, &sx, &sz, &act)) continue;
        if (abs(x - cx) <= sx / 2 && abs(z - cz) <= sz / 2) return i;
    }
    return -1;
}
/* A fixed zone that acts when the hero walks in (a room exit), not one that follows a persona. */
static i32 walk_in_zone_at(i32 x, i32 z) {
    for (i32 i = 1; i < ZONES; i++) {
        i32 cx, cz, sx, sz, act;
        if (lieu_zone_get(i, &cx, &cz, &sx, &sz, &act) != 1 || !act) continue;
        if (abs(x - cx) <= sx / 2 && abs(z - cz) <= sz / 2) return i;
    }
    return 0;
}
static i32 s_cur_zone = -1;

/* ---- walking: BFS over the nav grid, steering with the arrow keys ---- */
#define NG NAV_GRID_SIZE
static i16 s_path[NG * NG][2];
static i32 s_plen, s_pi;
static i32 s_lastx, s_lastz;
static u32 s_t_moved, s_t_walk;

static i32 cell_of(i32 x, i32 z, i32 *cx, i32 *cz) {
    if (g_nav.cell_width <= 0 || g_nav.cell_height <= 0) return 0;
    *cx = (x - g_nav.world_x_origin) / g_nav.cell_width;
    *cz = (z - g_nav.world_y_origin) / g_nav.cell_height;
    return *cx >= 0 && *cx < NG && *cz >= 0 && *cz < NG;
}
static i32 s_avoid_target = -1;
static i32 s_clear;                            /* 1: keep one free cell away from walls (door posts snag the hero) */
static i32 raw_free(i32 cx, i32 cz) {
    return cx >= 0 && cx < NG && cz >= 0 && cz < NG && g_nav.grid[cz * NG + cx] == NAV_FREE;
}
static i32 cell_free(i32 cx, i32 cz) {
    if (!raw_free(cx, cz)) return 0;
    if (s_clear)
        for (i32 j = -s_clear; j <= s_clear; j++)
            for (i32 i = -s_clear; i <= s_clear; i++)
                if (!raw_free(cx + i, cz + j)) return 0;
    /* Do not cross a known exit on the way to something else. */
    i32 wx = g_nav.world_x_origin + cx * g_nav.cell_width + g_nav.cell_width / 2;
    i32 wz = g_nav.world_y_origin + cz * g_nav.cell_height + g_nav.cell_height / 2;
    i32 z = zone_at(wx, wz);
    if (z > 0 && z != s_avoid_target && room_ok(s_level) && s_exit_known[s_level][z] && s_exit[s_level][z]) return 0;
    return 1;
}
/* Path of cell centres from (px,pz) to the free cell nearest (tx,tz). */
static i32 plan1(i32 px, i32 pz, i32 tx, i32 tz, i32 *miss) {
    static i16 prev[NG * NG];
    static i32 q[NG * NG];
    i32 sx, sz, gx, gz;
    s_plen = s_pi = 0;
    if (!cell_of(px, pz, &sx, &sz) || !cell_of(tx, tz, &gx, &gz)) return 0;
    for (i32 i = 0; i < NG * NG; i++) prev[i] = -2;
    i32 head = 0, tail = 0, best = sz * NG + sx, bestd = 1 << 30;
    prev[best] = -1;
    q[tail++] = best;
    while (head < tail) {
        i32 c = q[head++], cx = c % NG, cz = c / NG;
        i32 d = (cx - gx) * (cx - gx) + (cz - gz) * (cz - gz);
        if (d < bestd) { bestd = d; best = c; }
        if (!d) break;
        static const i32 dx[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, dz[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
        for (i32 k = 0; k < 8; k++) {
            i32 nx = cx + dx[k], nz = cz + dz[k];
            if (!cell_free(nx, nz) || prev[nz * NG + nx] != -2) continue;
            if (k >= 4 && (!cell_free(cx + dx[k], cz) || !cell_free(cx, cz + dz[k]))) continue;
            prev[nz * NG + nx] = (i16)c;
            q[tail++] = nz * NG + nx;
        }
    }
    i32 n = 0;
    for (i32 c = best; c >= 0 && n < NG * NG; c = prev[c]) n++;
    s_plen = n;
    i32 i = n - 1;
    for (i32 c = best; c >= 0 && i >= 0; c = prev[c], i--) {
        s_path[i][0] = (i16)(c % NG);
        s_path[i][1] = (i16)(c / NG);
    }
    s_pi = 1;                                    /* [0] is the start cell */
    *miss = bestd;
    return 1;
}
static i32 plan(i32 px, i32 pz, i32 tx, i32 tz) {
    i32 miss = 1 << 30;
    i32 ok = 0;
    for (s_clear = 5; s_clear >= 0; s_clear -= (s_clear > 2 ? 2 : 1)) {   /* 5, 3, 2, 1, 0 cells of clearance */
        ok = plan1(px, pz, tx, tz, &miss);
        if (ok && miss <= 2) break;
    }
    s_clear = 0;
    return ok;
}

/* One frame of walking toward (tx,tz): 1 arrived, -1 gave up, 0 walking. */
static i32 walk(system_t *sys, entity_t *p, i32 tx, i32 tz, i32 hx, i32 hz, u32 t) {
    i32 x = EROOT(p)->pos[0], z = EROOT(p)->pos[2];
    if (abs(x - tx) <= hx && abs(z - tz) <= hz) return 1;
    if (getenv("DKE_AUTOPLAY_DBG")) {
        static u32 dt;
        if (t - dt > 500) {
            dt = t;
            print("auto: walk pos (%d,%d) rot %04X -> (%d,%d) cEC=%d cF4=%d d04=%d d60=%d lock=%d\n", x, z, EROOT(p)->rot[2] & 0xFFFF, tx, tz,
                  E32(p, 0xCEC), E32(p, 0xCF4), E32(p, 0xD04), E32(p, 0xD60), g_player_movement_locked);
        }
    }
    if (abs(x - s_lastx) + abs(z - s_lastz) > 150) { s_lastx = x; s_lastz = z; s_t_moved = t; }
    static u32 esc_until, esc_n;
    if (t - s_t_moved > 1200 && t >= esc_until && esc_n < 6) { esc_until = t + 1300; esc_n++; s_t_moved += 1300; }  /* sidestep a snag */
    if (t > esc_until + 3000) esc_n = 0;
    if (t - s_t_moved > 2500 || t - s_t_walk > 40000) return -1;
    i32 wx = tx, wz = tz;
    while (s_pi < s_plen) {
        wx = g_nav.world_x_origin + s_path[s_pi][0] * g_nav.cell_width + g_nav.cell_width / 2;
        wz = g_nav.world_y_origin + s_path[s_pi][1] * g_nav.cell_height + g_nav.cell_height / 2;
        if (abs(x - wx) < g_nav.cell_width * 2 / 3 && abs(z - wz) < g_nav.cell_height * 2 / 3) { s_pi++; continue; }
        break;
    }
    if (s_pi >= s_plen) { wx = tx; wz = tz; }
    f64 dx = (f64)(wx - x), dz = (f64)(wz - z);
    i32 want = (i32)(-atan2(dx, dz) * 65536.0 / (2.0 * 3.14159265358979)) & 0xFFFF;
    if (t < esc_until) want = (want + (esc_n & 1 ? 0x3000 : -0x3000)) & 0xFFFF;
    i32 d = (want - (EROOT(p)->rot[2] & 0xFFFF)) & 0xFFFF;
    if (d > 0x8000) d -= 0x10000;
    if (abs(d) > 0x1800) EROOT(p)->rot[2] = want;  /* big turns: face at once, keys are slow */
    else if (abs(d) > 0x400) sys->actions[d > 0 ? 39 : 37] = 1;
    sys->actions[38] = 1;                        /* Up: walk */
    return 0;
}

static void reopen_all(void) {
    memset(s_unreach, 0, sizeof(s_unreach));
    memset(s_tried, 0, sizeof(s_tried));
    s_stuck_logged = 0;
}


/* ---- plan mode (DKE_AUTOPLAY_PLAN) ----------------------------------- */
enum { HOW_ANY, HOW_ZONE, HOW_HEAD, HOW_USE, HOW_EXIT, HOW_WAIT, HOW_STAND, HOW_TALK, HOW_HOLD, HOW_SAVE, HOW_FIGHT, HOW_LIFT, HOW_MODE, HOW_STRIKE, HOW_INV, HOW_IGNORE, HOW_PRESS, HOW_ESCORT };
typedef struct { i32 room, zone, how, arg, line; c8 item[8]; } plan_step_t;
static plan_step_t s_plan[1024];
static u32 s_push0;                              /* g_lieu_action_pushes at the press */
static i32 s_nplan = -1, s_pstep, s_pphase, s_ptry, s_pdone;
static u32 s_pt;
static i32 s_pbase[ST_SLOTS];
static u8  s_pmask[ST_SLOTS];

static i32 plan_load(void) {
    if (s_nplan >= 0) return s_nplan > 0;
    s_nplan = 0;
    const c8 *path = getenv("DKE_AUTOPLAY_PLAN");
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f) { if (path) print("auto: PLAN cannot open %s\n", path); return 0; }
    c8 line[256], how[64];
    i32 from = getenv("DKE_AUTOPLAY_FROM") ? atoi(getenv("DKE_AUTOPLAY_FROM")) : 0;   /* first plan line */
    i32 ln = 0;
    while (fgets(line, sizeof line, f) && s_nplan < (i32)(sizeof s_plan / sizeof s_plan[0])) {
        ln++;
        c8 *h = strchr(line, '#');
        if (h) *h = 0;
        plan_step_t st = { 0 };
        if (sscanf(line, "%d %d %63s", &st.room, &st.zone, how) != 3) continue;
        st.line = ln;
        if (!strcmp(how, "any")) st.how = HOW_ANY;
        else if (!strcmp(how, "exit")) st.how = HOW_EXIT;
        else if (!strncmp(how, "fight:", 6)) { st.how = HOW_FIGHT; st.arg = atoi(how + 6); }
        else if (!strncmp(how, "strike:", 7)) { st.how = HOW_STRIKE; st.arg = atoi(how + 7); }
        else if (!strncmp(how, "lift:", 5)) { st.how = HOW_LIFT; st.arg = atoi(how + 5); }
        else if (!strncmp(how, "save:", 5)) { st.how = HOW_SAVE; st.arg = atoi(how + 5); }
        else if (!strcmp(how, "inv")) st.how = HOW_INV;
        else if (!strncmp(how, "ignore:", 7)) { st.how = HOW_IGNORE; st.arg = atoi(how + 7); }
        else if (!strncmp(how, "escort:", 7)) { st.how = HOW_ESCORT; st.arg = atoi(how + 7); }
        else if (!strncmp(how, "mode:", 5)) { st.how = HOW_MODE; st.arg = atoi(how + 5); }
        else if (!strncmp(how, "hold:", 5)) { st.how = HOW_HOLD; snprintf(st.item, sizeof st.item, "%s", how + 5); }
        else if (how[0] == 'z') { st.how = HOW_ZONE; st.arg = atoi(how + 1); }
        else if (how[0] == 'h') { st.how = HOW_HEAD; st.arg = (i32)strtol(how + 1, NULL, 16); }
        else if (how[0] == 'p') { st.how = HOW_PRESS; st.arg = (i32)strtol(how + 1, NULL, 16); }
        else if (!strncmp(how, "use:", 4)) { st.how = HOW_USE; snprintf(st.item, sizeof st.item, "%s", how + 4); }
        else if (!strncmp(how, "wait:", 5)) { st.how = HOW_WAIT; st.arg = atoi(how + 5); }
        else if (!strncmp(how, "stand:", 6)) { st.how = HOW_STAND; st.arg = atoi(how + 6); }
        else if (!strncmp(how, "talk:", 5)) { st.how = HOW_TALK; st.arg = atoi(how + 5); }
        else { print("auto: PLAN line %d: unknown '%s'\n", ln, how); continue; }
        if (ln < from) continue;
        s_plan[s_nplan++] = st;
    }
    fclose(f);
    print("auto: PLAN %d steps from %s\n", s_nplan, path);
    return s_nplan > 0;
}

static i32 plan_changed(i32 *first) {
    const i32 *cur = lieu_state_slot(0);
    i32 n = 0;
    for (i32 i = 0; i < ST_SLOTS; i++) {
        if (s_pmask[i] || cur[i] == s_pbase[i]) continue;
        if (i == 0x0C / 4 || i == 0x04 / 4) continue;          /* action / up-down keys */
        if (!n && first) *first = i * 4;
        n++;
    }
    return n;
}

static i32 bam_to(entity_t *p, i32 x, i32 z) {
    f64 dx = (f64)(x - EROOT(p)->pos[0]), dz = (f64)(z - EROOT(p)->pos[2]);
    return (i32)(-atan2(dx, dz) * 65536.0 / (2.0 * 3.14159265358979)) & 0xFFFF;
}

static void plan_next(const c8 *what, i32 n, i32 first) {
    plan_step_t *st = &s_plan[s_pstep];
    print("auto: PLAN step %d (line %d, L%d zone %d) %s", s_pstep + 1, st->line, st->room, st->zone, what);
    if (n) print(" (%d vars, first 0x%X)", n, first);
    print("\n");
    s_pstep++; s_pphase = 0; s_ptry = 0;
}

static void plan_fail(const c8 *why) {
    plan_step_t *st = &s_plan[s_pstep];
    print("auto: PLAN step %d (line %d, L%d zone %d) FAILED: %s\n", s_pstep + 1, st->line, st->room, st->zone, why);
    print("auto:   active zones:");
    for (i32 i = 1; i < ZONES; i++) {
        i32 cx, cz, sx, sz, act;
        if (lieu_zone_get(i, &cx, &cz, &sx, &sz, &act)) print(" %d", i);
    }
    print("\n");
    s_pdone = 1;
}

/* A strike is Ctrl+Up (default controls); 600 ms of every 900 ms, like DKE_AUTOATTACK. */
static void strike_keys(system_t *sys, u32 t) {
    if (t % 900 >= 600) return;
    sys->actions[0x11] = 1;
    sys->actions[38] = 1;
}

/* fight:<id>, run before the bot's sheathe: stay beside the persona, weapon drawn, striking. */
/* Step next to an opponent that is out of reach (the fight bot does not walk). Not into a zone
 * that acts on entry (a room exit), or the hero leaves mid-fight: try the four sides of the
 * opponent, starting from the hero's. An opponent whose hit points have not moved for 8 s is
 * out of reach as well (behind a pillar, say): then the next side is tried. */
static void close_in(entity_t *p, entity_t *who, u32 t) {
    static entity_t *s_who;
    static i32 s_hp, s_side;
    static u32 s_since;
    if (lieu_player_blocked()) return;
    i32 hp = EDESC(who) ? *(i32 *)(EDESC(who) + 0x84) : 0;
    if (who != s_who || hp != s_hp) { s_who = who; s_hp = hp; s_since = t; }
    f64 dx = (f64)(EROOT(p)->pos[0] - EROOT(who)->pos[0]), dz = (f64)(EROOT(p)->pos[2] - EROOT(who)->pos[2]);
    f64 d = sqrt(dx * dx + dz * dz);
    i32 stuck = t - s_since > 8000;
    if (d <= 45000.0 && !stuck) return;
    if (d < 1.0) { dx = 0; dz = 1; d = 1; }
    if (stuck) { s_side++; s_since = t; }
    else s_side = 0;
    /* A side counts only if the spot is walkable there: the snap to the nav grid can move it
     * out of reach again, and the hero would then be teleported back and forth every frame. */
    for (i32 k = 0; k < 4; k++) {
        i32 sd = (k + s_side) & 3;
        f64 ux = sd == 0 ? dx / d : sd == 1 ? -dz / d : sd == 2 ? dz / d : -dx / d;
        f64 uz = sd == 0 ? dz / d : sd == 1 ? dx / d : sd == 2 ? -dx / d : -dz / d;
        i32 x = EROOT(who)->pos[0] + (i32)(ux * 30000.0), z = EROOT(who)->pos[2] + (i32)(uz * 30000.0);
        nav_snap_to_walkable(&x, &z);
        f64 ex = (f64)(x - EROOT(who)->pos[0]), ez = (f64)(z - EROOT(who)->pos[2]);
        if (walk_in_zone_at(x, z) || ex * ex + ez * ez > 45000.0 * 45000.0) continue;
        teleport(p, x, z, EROOT(p)->rot[2]);
        return;
    }
}

static i32 plan_fight(system_t *sys, entity_t *p, u32 t) {
    if (s_nplan <= 0 || s_pdone || s_pstep >= s_nplan) return 0;
    plan_step_t *st = &s_plan[s_pstep];
    if ((st->how != HOW_FIGHT && st->how != HOW_STRIKE) || s_pphase != 1 || s_level != st->room) return 0;
    static u32 s_swing;                          /* strike: one press of the attack keys, once drawn */
    if (st->how == HOW_STRIKE && s_swing && t - s_swing > 1500) {
        s_swing = 0;
        plan_next(g_player_strike ? "struck" : "swung", 0, 0); s_pt = t; return 0;
    }
    if (*lieu_state_slot(0x190 + st->arg * 4) == 2) { plan_next("killed", 0, 0); s_pt = t; return 0; }   /* ST_VIE == VIE_DEAD (3.. are other states) */
    if (t - s_pt > 180000) { plan_fail("still alive after 3 min"); return 0; }
    entity_t *who = actor_find(st->arg);
    if (!who || !EROOT(who)) { plan_fail("persona not placed"); return 0; }
    close_in(p, who, t);
    EROOT(p)->rot[2] = bam_to(p, EROOT(who)->pos[0], EROOT(who)->pos[2]);
    if (!E32(p, 0xD60)) { if ((t / 100) & 1) sys->actions[0x43] = 1; }      /* draw */
    else if (st->how == HOW_STRIKE) {
        if (!s_swing) s_swing = t;
        if (t - s_swing < 300) { sys->actions[0x11] = 1; sys->actions[38] = 1; }
    } else strike_keys(sys, t);
    return 1;
}

static void plan_tick(system_t *sys, entity_t *p, u32 t) {
    if (s_pdone) return;
    if (s_pstep >= s_nplan) {
        print("auto: PLAN complete in level %d\n", s_level);
        s_pdone = 1;
        c8 names[64][8], line[64 * 8 + 1] = "";
        i32 n = inv_list(names, 64);
        for (i32 i = 0; i < n; i++) { strcat(line, " "); strcat(line, names[i]); }
        print("auto: inventory%s\n", line);
        return;
    }
    plan_step_t *st = &s_plan[s_pstep];
    if (s_pphase > 0 && s_level != st->room) { plan_next("left the room", 0, 0); s_pt = t; return; }
    if (s_level != st->room) {
        /* 20 s of the hero free: fights and scenes on the way (27's guards, then SC03 to 24)
         * do not count. */
        if (t - s_pt > 20000 && s_t_free && t - s_t_free > 20000) plan_fail("in the wrong room");
        return;
    }
    i32 cx = 0, cz = 0, sx = 0, sz = 0, act = 0;   /* set only while s_pphase <= 1: read below in any phase */
    if (s_pphase <= 1 && st->zone > 0 && !lieu_zone_get(st->zone, &cx, &cz, &sx, &sz, &act)) {   /* a press may remove it */
        /* Two presses on one zone (Zed's body: a look, then the search): the skip taps during
         * the first one's long scene can make the second press too, and the zone goes. */
        if (s_pstep > 0 && s_plan[s_pstep - 1].room == st->room && s_plan[s_pstep - 1].zone == st->zone) {
            plan_next("already done by the press before", 0, 0); s_pt = t; return;
        }
        if (t - s_pt > 10000) plan_fail("zone not active");
        return;
    }
    /* Act only on an empty pile 0. A press that changes the room while a hold-for-duration clip is
     * at the pile's head resets the pile under it, and its busy flag (dword_4B5418) stays set, as in
     * the original, so that pile's next clip never starts. A player is slower than the bot. */
    static u32 s_pile_wait;
    if (s_pphase <= 1 && st->how != HOW_LIFT && lieu_action_count(0) > 0) {
        if (!s_pile_wait) s_pile_wait = t;
        if (t - s_pile_wait < 5000) return;
    } else s_pile_wait = 0;
    /* A persona in the middle of a scene (Danrys switching off his grinding wheel) answers no
     * talk: wait for the scripts to let go (ST_SCRIPT_BUSY), as a player would. */
    static u32 s_busy_wait;
    if (s_pphase <= 1 && st->how == HOW_TALK && *lieu_state_slot(0x30)) {
        if (!s_busy_wait) s_busy_wait = t;
        if (t - s_busy_wait < 15000) return;
    } else s_busy_wait = 0;
    switch (s_pphase) {
    case 0:                                      /* settle, then teleport */
        if (t - s_pt < 300) return;
        /* Entry scripts can free the hero for a moment between two scenes: the first step in a room
         * waits for it to settle. */
        if (st->how != HOW_LIFT && (s_pstep == 0 || s_plan[s_pstep - 1].room != st->room) &&
            (t - s_t_enter < 2000 || !s_t_free || t - s_t_free < 2500)) return;
        if (st->how == HOW_WAIT) { s_pphase = 9; s_pt = t; return; }
        if (st->how == HOW_ESCORT) { s_escort = st->arg; plan_next("escorted", 0, 0); s_pt = t; return; }
        if (st->how == HOW_INV) {                /* I, released next tick; the screen closes itself */
            static i32 s_pressed;
            if (s_pressed) { s_pressed = 0; plan_next("inventory opened", 0, 0); s_pt = t; return; }
            if (lieu_player_blocked() || g_player_movement_locked) return;
            sys->actions[105] = 1; s_pressed = 1;
            return;
        }
        if (st->how == HOW_MODE) {               /* Tab (sheathed only), one press per 400 ms */
            if (g_special_mode_active == st->arg) { plan_next("mode set", 0, 0); s_pt = t; return; }
            if (t - s_pt > 30000) { plan_fail("Tab did not switch the walk set"); return; }
            if (lieu_player_blocked()) return;
            if (E32(p, 0xD60)) { if ((t / 100) & 1) sys->actions[0x43] = 1; return; }   /* sheathe */
            if ((t / 200) & 1) sys->actions[9] = 1;
            return;
        }
        if (st->how == HOW_SAVE) {
            plan_next(files_save_slot(st->arg) ? "saved" : "save FAILED", 0, 0);
            s_pt = t;
            return;
        }
        if (st->how == HOW_TALK) {               /* a persona's zone rides on it: stand beside it */
            entity_t *who = actor_find(st->arg);
            if (!who || !EROOT(who)) { plan_fail("persona not placed"); return; }
            /* The scripts run the trigger of the first zone holding the hero, so the spot must be
             * in the persona's own zone and in no lower one (a doorway exit, say). */
            i32 wx = EROOT(who)->pos[0], wz = EROOT(who)->pos[2], found = 0;
            for (i32 r = 36000; r <= 76000 && !found; r += 20000)
                for (i32 k = 0; k < 16 && !found; k++) {
                    f64 a = k * (2.0 * 3.14159265358979 / 16);
                    i32 x = wx + (i32)(sin(a) * r), z = wz + (i32)(cos(a) * r);
                    nav_snap_to_walkable(&x, &z);
                    if (zone_at(x, z) == st->zone) { cx = x; cz = z; found = 1; }
                }
            if (!found) { plan_fail("no free spot in the persona's zone"); return; }
        } else if (st->zone > 0) {
            /* Same rule for a fixed zone: a persona's zone can sit over it (Rylsadhar by the door). */
            i32 x = cx, z = cz;
            nav_snap_to_walkable(&x, &z);
            if (zone_at(x, z) != st->zone) {
                for (i32 k = 0; k < 64; k++) {
                    x = cx + (k % 8 - 4) * sx / 8 + sx / 16;
                    z = cz + (k / 8 - 4) * sz / 8 + sz / 16;
                    nav_snap_to_walkable(&x, &z);
                    if (zone_at(x, z) == st->zone) { cx = x; cz = z; break; }
                }
            }
        }
        if (st->zone > 0) teleport(p, cx, cz, EROOT(p)->rot[2]);   /* zone 0: stay put */
        snap(s_pbase);
        s_pphase = (st->how == HOW_STAND || st->how == HOW_LIFT) ? 9 : 1; s_pt = t;
        return;
    case 1: {                                    /* learn what changes by itself, face, press */
        if (t - s_pt < 400) return;
        const i32 *cur = lieu_state_slot(0);
        for (i32 i = 0; i < ST_SLOTS; i++) s_pmask[i] |= cur[i] != s_pbase[i];
        i32 head = s_ptry * (0x10000 / HEADINGS);
        if (st->how == HOW_ZONE) {
            i32 zx, zz;
            if (lieu_zone_get(st->arg, &zx, &zz, &sx, &sz, &act)) head = bam_to(p, zx, zz);
        } else if (st->how == HOW_HEAD || st->how == HOW_PRESS) head = st->arg;
        else if (st->how == HOW_TALK) {
            entity_t *who = actor_find(st->arg);
            if (who && EROOT(who)) head = bam_to(p, EROOT(who)->pos[0], EROOT(who)->pos[2]);
        }
        EROOT(p)->rot[2] = head;
        snap(s_pbase);
        if (st->how == HOW_FIGHT || st->how == HOW_STRIKE) { s_pt = t; return; }   /* plan_fight takes it from here */
        if (st->how == HOW_HOLD) { inv_use_by_name(st->item, 0);   /* in hand, no "use" event */ }
        else if (st->how == HOW_USE) {
            c8 a, b, letter = 0; i32 id = 0;
            if (sscanf(st->item, "%c%c%02d%c", &a, &b, &id, &letter) >= 3) {
                g_used_object = id;
                g_used_variant = letter ? letter - 'A' : 0;
            }
        } else sys->actions[32] = 1;
        s_push0 = g_lieu_action_pushes;
        s_pphase = 2; s_pt = t;
        return;
    }
    case 2: {                                    /* wait for the scripts to answer */
        if (t - s_pt < (st->how == HOW_EXIT ? 800u : 1500u)) return;
        i32 first = -1, n = plan_changed(&first);
        if (n && st->how != HOW_EXIT) { plan_next("done", n, first); return; }
        /* p<hex>: a press whose script keeps its state in DLL globals (the Tomb's levers): one
         * that queued actions is done. */
        if (st->how == HOW_PRESS && g_lieu_action_pushes != s_push0) { plan_next("pressed", 0, 0); return; }
        if (st->how == HOW_HOLD && *lieu_state_slot(0x19C) == atoi(st->item + 2))   /* ST_PLAYER_WEAPON */ { plan_next("in hand", 0, 0); return; }
        s_ptry++;
        i32 max = (st->how == HOW_ANY || st->how == HOW_EXIT) ? HEADINGS : 3;
        if (s_ptry >= max) { plan_fail(st->how == HOW_EXIT ? "the room did not change" : "no script variable changed"); return; }
        s_pphase = st->how == HOW_TALK ? 0 : 1; s_pt = t;   /* a persona may have walked off: find it again */
        return;
    }
    case 9:
        if (t - s_pt >= (u32)st->arg) plan_next("waited", 0, 0);
        return;
    }
}

void autoplay_tick(system_t *sys) {
    if (!autoplay_active() || !sys) return;
    entity_t *p = g_player_entity;
    if (!p || !EROOT(p) || !EDESC(p) || !state) return;
    u32 t = now();
    /* DKE_AUTOPLAY_QUIT=1: leave 3 s after the plan completes or fails (long unattended runs). */
    if (s_pdone && getenv("DKE_AUTOPLAY_QUIT")) {
        static u32 s_done_at;
        if (!s_done_at) s_done_at = t;
        if (t - s_done_at > 3000) { print("auto: quit\n"); fflush(stdout); exit(0); }
    }
    /* The bot's keys are for the default controls (sub_451BF9): Ctrl+Up strikes. The other scheme
     * (sub_4342C7) swings only at an opponent in reach. */
    g_control_scheme = 0;

    sys->actions[32] = 0;
    sys->actions[0x11] = 0;
    sys->actions[0x43] = 0;
    sys->actions[9] = 0;                         /* Tab (mode: steps) */
    sys->actions[105] = 0;                       /* I (inv steps) */
    sys->actions[37] = sys->actions[38] = sys->actions[39] = sys->actions[40] = 0;

    if (state->current_level_id != s_level) {
        i32 to = state->current_level_id;
        /* A room change within 3 s of standing in a zone: that zone is an exit. */
        if (room_ok(s_last_room) && s_cur_zone > 0) {
            if (s_exit_known[s_last_room][s_cur_zone] && s_exit[s_last_room][s_cur_zone] != to)
                print("auto: exit table says L%d zone %d -> %d, went to %d\n", s_last_room, s_cur_zone, s_exit[s_last_room][s_cur_zone], to);
            s_exit_known[s_last_room][s_cur_zone] = 1;
            s_exit[s_last_room][s_cur_zone] = (i8)to;
        }
        print("auto: entered level %d from %d (progress so far %d, hero %d, dark %d, hp %d)\n", to, s_level, s_progress_total, *lieu_state_slot(ST_HERO), scene_score_get(), g_player_entity && EDESC(g_player_entity) ? *(i32 *)(EDESC(g_player_entity) + 0x84) : -1);
        s_level = to;
        s_ignore_persona = -1;
        seed_exits(to);
        s_tries_here = 0;
        if (room_ok(to)) s_visits[to]++;
        memset(s_volatile, 0, sizeof(s_volatile));
        snap(s_idle);
        s_phase = PH_IDLE;
        s_t_phase = s_t_enter = t;
        s_last_zone = -1;
        s_cur_zone = -1;
        s_pt = t;
    }
    if (!room_ok(s_level)) return;
    s_last_room = s_level;
    {
        i32 z = zone_at(EROOT(p)->pos[0], EROOT(p)->pos[2]);
        if (z > 0) s_cur_zone = z;
        else if (!lieu_player_blocked()) s_cur_zone = -1;      /* keep it through the exit script */
    }

    if (!getenv("DKE_AUTOPLAY_MORTAL") && *(i32 *)(EDESC(p) + 0x84) < 400)
        *(i32 *)(EDESC(p) + 0x84) = 1000;

    /* ignore: takes effect before the fight below, which would otherwise never let go. */
    if (plan_load() && s_pstep < s_nplan && s_plan[s_pstep].how == HOW_IGNORE && s_plan[s_pstep].room == s_level) {
        s_ignore_persona = s_plan[s_pstep].arg;
        plan_next("left alone", 0, 0);
        s_pt = t;
    }
    s_want_persona = (plan_load() && s_pstep < s_nplan && s_plan[s_pstep].how == HOW_FIGHT && s_plan[s_pstep].room == s_level)
                     ? s_plan[s_pstep].arg : -1;
    entity_t *en = enemy();
    if (en && getenv("DKE_AUTOPLAY_DBG")) {
        static u32 s_dbg;
        if (t - s_dbg > 2000) {
            s_dbg = t;
            print("auto: fighting persona %d hp %d at (%d,%d), hero (%d,%d) hp %d, step %d\n", E32(en, 0xB0),
                  *(i32 *)(EDESC(en) + 0x84), EROOT(en)->pos[0] / 600, EROOT(en)->pos[2] / 600,
                  EROOT(p)->pos[0] / 600, EROOT(p)->pos[2] / 600, *(i32 *)(EDESC(p) + 0x84), s_pstep);
        }
    }
    if (en) {                                    /* fight: draw, hold attack */
        /* A stand step that brings on the opponent the next step fights is over once that
         * opponent draws. The plan does not tick during a fight, and the hero, kept from closing
         * in while it lasts, would face a jailer waiting on guard for good (lieu04, when he draws
         * within the 2 s). Other stands outlast a fight on purpose (Dulnys, then Thanandar comes
         * in: lieu24). */
        if (plan_load() && s_pstep + 1 < s_nplan && s_plan[s_pstep].how == HOW_STAND && s_plan[s_pstep].room == s_level &&
            s_plan[s_pstep + 1].how == HOW_FIGHT && s_plan[s_pstep + 1].arg == E32(en, 0xB0)) {
            plan_next("the opponent came", 0, 0);
            s_pt = t;
        }
        /* Not while a plan step keeps the hero away on purpose (the jailer's scene, lieu04). */
        if (!(plan_load() && s_pstep < s_nplan && (s_plan[s_pstep].how == HOW_LIFT || s_plan[s_pstep].how == HOW_STAND)))
            close_in(p, en, t);
        if (!E32(p, 0xD60)) { if ((t / 100) & 1) sys->actions[0x43] = 1; }
        else {
            EROOT(p)->rot[2] = bam_to(p, EROOT(en)->pos[0], EROOT(en)->pos[2]);
            strike_keys(sys, t);
        }
        s_t_phase = t;
        s_t_free = 0;
        return;
    }
    if (dlg_is_active() || cjr_active() || g_player_movement_locked || lieu_player_blocked()) {
        if (!s_t_busy) s_t_busy = t;
        s_t_free = 0;
        if (t - s_t_busy > 20000 && ((t / 500) & 1)) sys->actions[32] = 1;
        static u32 s_t_report;
        if (t - s_t_busy > 30000 && t - s_t_report > 30000) {
            s_t_report = t;
            print("auto: WAITING %us in level %d: dlg=%d cjr=%d locked=%d blocked=%d\n", (t - s_t_busy) / 1000, s_level,
                  dlg_is_active(), cjr_active(), g_player_movement_locked, lieu_player_blocked());
            print("auto:   hero at (%d, %d) walking=%d\n", EROOT(p)->pos[0] / 600, EROOT(p)->pos[2] / 600, E32(p, 0xCBC));
            lieu_action_dump_heads();
            entity_t *cs[2] = { g_companion_entity, g_secondary_companion_entity };
            for (i32 k = 0; k < 2; k++)
                if (cs[k] && EROOT(cs[k]))
                    print("auto:   persona %d at (%d, %d): walk %d join %d stance %d\n", E32(cs[k], 0xB0),
                          EROOT(cs[k])->pos[0] / 600, EROOT(cs[k])->pos[2] / 600, E32(cs[k], 0xCBC), E32(cs[k], 0xCB4), E32(cs[k], 0xD60));
        }
        s_t_phase = t;
        if (plan_load() && s_pstep < s_nplan && s_plan[s_pstep].how == HOW_LIFT) plan_tick(sys, p, t);
        return;
    }
    s_t_busy = 0;
    if (!s_t_free) s_t_free = t;
    if (plan_fight(sys, p, t)) return;
    if (E32(p, 0xD60)) { if ((t / 100) & 1) sys->actions[0x43] = 1; return; }  /* sheathe */
    if (plan_load()) { plan_tick(sys, p, t); return; }

    switch (s_phase) {
    case PH_IDLE:
        if (t - s_t_phase < 300) return;
        learn_volatile();
        s_nitems = inv_list(s_items, MAX_ITEMS);
        s_px = EROOT(p)->pos[0]; s_pz = EROOT(p)->pos[2];
        seed_exits(s_level);
        i32 budget = getenv("DKE_AUTOPLAY_BUDGET") ? atoi(getenv("DKE_AUTOPLAY_BUDGET")) : 40;
        route_goal();
        if (room_ok(s_level) && s_nroute > 0 && s_budget[s_level] >= 0) budget = s_budget[s_level];
        i32 have = (s_nroute > 0 && on_route(s_level) && s_tries_here >= budget) ? 0 : next_try();
        s_tries_here += have;
        if (!have && on_route(s_level)) s_done[s_level] = 1;
        if (!have && !pick_exit()) {
            if (!s_stuck_logged) {
                s_stuck_logged = 1;
                print("auto: STUCK in level %d (no try or exit left, %d items)\n", s_level, s_nitems);
            }
            return;
        }
        if (getenv("DKE_AUTOPLAY_TELEPORT")) {
            i32 cx, cz, sx, sz, act;
            lieu_zone_get(s_zone, &cx, &cz, &sx, &sz, &act);
            teleport(p, cx, cz, s_head * (0x10000 / HEADINGS));
            s_last_room = s_level; s_last_zone = s_zone; s_t_last_try = t;
            snap(s_snap);
            s_phase = PH_MOVE;
        } else {
            i32 cx, cz, sx, sz, act;
            lieu_zone_get(s_zone, &cx, &cz, &sx, &sz, &act);
            s_avoid_target = s_zone;
            plan(EROOT(p)->pos[0], EROOT(p)->pos[2], cx, cz);
            s_lastx = EROOT(p)->pos[0]; s_lastz = EROOT(p)->pos[2];
            s_t_moved = s_t_walk = t;
            s_last_room = s_level; s_last_zone = s_zone; s_t_last_try = t;
            s_phase = PH_WALK;
        }
        s_t_phase = t;
        return;
    case PH_WALK: {
        i32 cx, cz, sx, sz, act;
        if (!lieu_zone_get(s_zone, &cx, &cz, &sx, &sz, &act)) { s_phase = PH_IDLE; return; }
        s_t_last_try = t;
        i32 hx = sx / 2 > 300 ? sx / 2 - 200 : sx / 2, hz = sz / 2 > 300 ? sz / 2 - 200 : sz / 2;
        i32 r = walk(sys, p, cx, cz, hx, hz, t);
        if (r < 0) {
            s_unreach[s_level][s_zone] = 1;
            i32 cx, cz, sx, sz, act, pcx = -1, pcz = -1;
            lieu_zone_get(s_zone, &cx, &cz, &sx, &sz, &act);
            cell_of(EROOT(p)->pos[0], EROOT(p)->pos[2], &pcx, &pcz);
            print("auto: L%d zone %d unreachable from (%d,%d) cell (%d,%d)=%d, zone at (%d,%d) path %d/%d, grid origin (%d,%d) cell %dx%d\n",
                  s_level, s_zone, EROOT(p)->pos[0], EROOT(p)->pos[2], pcx, pcz,
                  (pcx >= 0 && pcx < NG && pcz >= 0 && pcz < NG) ? g_nav.grid[pcz * NG + pcx] : -1, cx, cz, s_pi, s_plen,
                  g_nav.world_x_origin, g_nav.world_y_origin, g_nav.cell_width, g_nav.cell_height);
            if (getenv("DKE_AUTOPLAY_DBG") && pcx >= 0)
                for (i32 dz = -5; dz <= 5; dz++) {
                    c8 row[32]; i32 k = 0;
                    for (i32 dx = -8; dx <= 8; dx++) {
                        i32 x = pcx + dx, z = pcz + dz;
                        row[k++] = (x < 0 || x >= NG || z < 0 || z >= NG) ? ' ' :
                            (dx == 0 && dz == 0) ? '@' : " .#B"[g_nav.grid[z * NG + x] == NAV_FREE ? 1 : g_nav.grid[z * NG + x] == NAV_WALL ? 2 : 3];
                    }
                    row[k] = 0;
                    print("auto:   %s\n", row);
                }
            s_phase = PH_IDLE;
        } else if (r > 0) {
            EROOT(p)->rot[2] = s_head * (0x10000 / HEADINGS);
            snap(s_snap);
            s_phase = PH_MOVE;
            s_t_phase = t;
        }
        return;
    }
    case PH_MOVE:
        if (t - s_t_phase < 400) return;
        if (s_is_exit) {                         /* stand in the exit, turn and use it (door exits need the action key) */
            static u32 tl;
            if (t - tl > 600) {
                tl = t;
                EROOT(p)->rot[2] = ((t / 600) % HEADINGS) * (0x10000 / HEADINGS);
                sys->actions[32] = 1;
            }
            if (t - s_t_phase > 6000) {
                if (s_exit_seeded[s_level][s_zone]) {   /* the script says exit: story not ready, do more first */
                    s_tries_here = -60;
                    s_done[s_level] = 0;
                    reopen_all();
                } else {
                    s_exit_known[s_level][s_zone] = 1;
                    s_exit[s_level][s_zone] = 0;     /* did not leave: not an exit (now) */
                }
                s_phase = PH_IDLE;
            }
            return;
        }
        if (s_item >= 0) {
            c8 a, b; i32 id = 0; c8 letter = 0;
            if (sscanf(s_items[s_item], "%c%c%02d%c", &a, &b, &id, &letter) >= 3) {
                g_used_object = id;
                g_used_variant = letter ? letter - 'A' : 0;
            }
        } else {
            sys->actions[32] = 1;
        }
        s_phase = PH_PRESS;
        s_t_phase = t;
        return;
    case PH_PRESS:
        s_phase = PH_WAIT;
        s_t_phase = t;
        return;
    case PH_WAIT: {
        if (t - s_t_phase < 1500) return;
        i32 first = -1, n = changed_since(s_snap, &first);
        if (n) {
            s_progress_total++;
            print("auto: progress L%d zone %d %s%s -> %d vars (first 0x%X)\n", s_level, s_zone,
                  s_item >= 0 ? "item " : "head ", s_item >= 0 ? s_items[s_item] : "", n, first);
            reopen_all();
        }
        snap(s_idle);
        s_phase = PH_IDLE;
        s_t_phase = t;
        return;
    }
    }
}
