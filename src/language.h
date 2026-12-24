#pragma once

/*
 * language.h — the language of the texts, menu pictures and voices.
 *
 * state->language_id is the original's number (language_list @ 0x4B52C0):
 * 0 FR, 1 GB, 2 US, 3 DE, 4 IT, 5 SP, 6 JP. It comes from the choice
 * made in the sound menu (port), which DKEGAME.CFG keeps, else as in the
 * original from DIALOG>xx.CHK, else from DKE.CFG.
 *
 * Port: fan translations. The original only reads its own seven languages,
 * so they replace the US or GB files. They work that way here too, and also
 * side by side: LANG/<any name>/ holds the files of one translation as it
 * was released (DATAS/DIALOGUE/US/...). While it is chosen, a file found
 * there is read instead of the game's own (ls_set_overlay).
 */

#include "libsys/common.h"

#define LANGUAGE_COUNT 7

/* Goes up with every change: texts and pictures kept in memory from an
 * older number are out of date. */
extern i32 g_language_version;

/* At startup, after both settings files: the first of those that is
 * installed, else English, else any. */
void language_init(void);

/* The next installed language or translation in direction d (1 or -1), saved
 * as the player's choice. Returns 1 when it changed. */
b8 language_step(i32 d);

/* Its name in the language itself, in the game font's code page (1252). */
const c8 *language_name(void);
