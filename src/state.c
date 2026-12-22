#include <stdlib.h>
#include "state.h"
#include "libsys/common.h"

void state_init(state_t *state) {
    state->game_type    = DKE_UNKNOWN;
    state->audio_enabled = getenv("DKE_NOAUDIO") == NULL;   /* DKE_NOAUDIO: headless runs */
    state->music_enabled = true;      /* win.ini [DKE] MOD=TRUE */
}

void state_release(state_t *state) {
    memory_free(state);
}
