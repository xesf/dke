/*
 * language.c — the language of the game (see language.h).
 */
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libsys/common.h"
#include "libsys/file_system.h"
#include "libsys/graphics/font.h"
#include "state.h"
#include "game_init.h"
#include "gamecfg.h"
#include "dialogue.h"
#include "language.h"

extern state_t *state;

i32 g_language_version;

#define ENTRY_MAX 32

typedef struct {
    i32 id;              /* whose files it uses, 0..6 */
    c8  dir[32];         /* its folder in LANG, "" for the game's own files */
    c8  name[32];
} entry_t;

static entry_t s_list[ENTRY_MAX];
static i32 s_count, s_cur;

/* Fan translations are told apart by the first lines of the first room
 * (L01D03 "Arkhan... You're up..."). */
static const struct { const c8 *text, *name; } KNOWN[] = {
    { "You're up...",      NULL },             /* the English texts */
    { "Wstales...",        "Polski" },
    { "Ty jsi jiz vstal",  "Cesky" },          /* the game font has no C with a caron */
    { "Levantaste-te",     "Portugu\352s" },
    { "Kw ]mnZg...",       "Iommfde" },        /* Russian: its font has the letters in other places */
};

static void folder_of(const c8 *dir, c8 *out, i32 cap) {
    const c8 *root = state->game_path ? state->game_path : ".";
    if (dir[0]) snprintf(out, (size_t)cap, "%s/LANG/%.31s", root, dir);
    else        snprintf(out, (size_t)cap, "%s", root);
}

/* The texts of language `id` are in the game (dir "") or in LANG/dir. */
static b8 has_texts(const c8 *dir, i32 id) {
    c8 root[400], p[512];
    if (id < 0 || id >= LANGUAGE_COUNT) return 0;
    folder_of(dir, root, (i32)sizeof(root));
    snprintf(p, sizeof(p), "%s/datas/dialogue/%s/COMMON.TXT", root, dlg_lang_code(id));
    return ls_exists(p);
}

/* 1 when the texts are the known ones of a language, *name set for a fan
 * translation. */
static b8 recognise(const c8 *dir, i32 id, const c8 **name) {
    static c8 buf[4096];
    c8 root[400], p[512];
    folder_of(dir, root, (i32)sizeof(root));
    snprintf(p, sizeof(p), "%s/datas/dialogue/%s/NWDIAL01.TXT", root, dlg_lang_code(id));
    FILE *f = ls_open(p, "rb");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    ls_close(f);
    buf[n] = 0;
    for (i32 i = 0; i < (i32)(sizeof(KNOWN) / sizeof(KNOWN[0])); i++)
        if (strstr(buf, KNOWN[i].text)) { *name = KNOWN[i].name; return 1; }
    return 0;
}

static void add(const c8 *dir, i32 id) {
    static const c8 *const names[LANGUAGE_COUNT] = {
        "Fran\347ais", "English (UK)", "English", "Deutsch", "Italiano", "Espa\361ol", "Japanese" };
    if (s_count >= ENTRY_MAX) return;
    entry_t *e = &s_list[s_count++];
    e->id = id;
    snprintf(e->dir, sizeof(e->dir), "%s", dir);
    const c8 *fan = NULL;
    b8 known = recognise(dir, id, &fan);
    if (fan) snprintf(e->name, sizeof(e->name), "%s", fan);
    else if (dir[0]) {                         /* unknown: the name of its folder */
        snprintf(e->name, sizeof(e->name), "%s", dir);
        e->name[0] = (c8)toupper((u8)e->name[0]);
    }
    else if (!known && (id == 1 || id == 2)) snprintf(e->name, sizeof(e->name), "Fan translation");
    else snprintf(e->name, sizeof(e->name), "%s", names[id]);
}

static int by_name(const void *a, const void *b) {
    return strcmp((const c8 *)a, (const c8 *)b);
}

static void scan(void) {
    s_count = 0;
    for (i32 id = 0; id < LANGUAGE_COUNT; id++) if (has_texts("", id)) add("", id);

    static c8 dirs[ENTRY_MAX][32];
    c8 root[400];
    i32 n = 0;
    snprintf(root, sizeof(root), "%s/LANG", state->game_path ? state->game_path : ".");
    DIR *d = opendir(root);
    if (!d) return;
    struct dirent *e;
    while (n < ENTRY_MAX && (e = readdir(d))) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof(dirs[0])) continue;
        memset(dirs[n], 0, sizeof(dirs[0]));
        strcpy(dirs[n++], e->d_name);
    }
    closedir(d);
    qsort(dirs, (size_t)n, sizeof(dirs[0]), by_name);
    static const i32 order[LANGUAGE_COUNT] = { 2, 1, 0, 3, 4, 5, 6 };
    for (i32 i = 0; i < n; i++)
        for (i32 k = 0; k < LANGUAGE_COUNT; k++)
            if (has_texts(dirs[i], order[k])) { add(dirs[i], order[k]); break; }
}

static i32 find(const c8 *dir, i32 id) {
    for (i32 i = 0; i < s_count; i++)
        if (!strcmp(s_list[i].dir, dir) && (dir[0] || s_list[i].id == id)) return i;
    return -1;
}

/* 0x460F8E (ls_main, game on the hard disk): the first language whose
 * DIALOG>xx.CHK exists. The setup program leaves the one it installed. */
static i32 marker_language(void) {
    for (i32 id = 0; id < LANGUAGE_COUNT; id++) {
        c8 p[512];
        snprintf(p, sizeof(p), "%s/dialog/%s.CHK", state->game_path ? state->game_path : ".", dlg_lang_code(id));
        if (ls_exists(p) && find("", id) >= 0) return id;
    }
    return -1;
}

static void use(i32 i) {
    s_cur = i;
    state->language_id = s_list[i].id;
    c8 dir[400];
    folder_of(s_list[i].dir, dir, (i32)sizeof(dir));
    ls_set_overlay(state->game_path ? state->game_path : ".", s_list[i].dir[0] ? dir : NULL);
    g_language_version++;
}

void language_init(void) {
    ls_set_overlay(NULL, NULL);
    scan();
    if (!s_count) {
        if (state->language_id < 0 || state->language_id >= LANGUAGE_COUNT) state->language_id = 2;
        return;
    }
    i32 i = g_gamecfg.translation[0] ? find(g_gamecfg.translation, 0) : -1;
    if (i < 0) i = find("", g_gamecfg.language);
    if (i < 0) i = find("", marker_language());
    if (i < 0) i = find("", state->language_id);                   /* DKE.CFG */
    if (i < 0) i = find("", 2);
    use(i < 0 ? 0 : i);
    print("language: %d (%s) %s\n", state->language_id, s_list[s_cur].name, s_list[s_cur].dir);
}

b8 language_step(i32 d) {
    if (s_count < 2) return 0;
    use((s_cur + d + s_count) % s_count);
    init_font_reload();                 /* a translation can bring its own letters */
    game_init_reload_font();
    g_gamecfg.language = state->language_id;
    memset(g_gamecfg.translation, 0, sizeof(g_gamecfg.translation));
    snprintf(g_gamecfg.translation, sizeof(g_gamecfg.translation), "%s", s_list[s_cur].dir);
    gamecfg_save();                     /* now: a phone may stop the game without an exit */
    return 1;
}

const c8 *language_name(void) { return s_count ? s_list[s_cur].name : "-"; }
