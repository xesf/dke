#ifndef DKE_SCREENSHOT_H
#define DKE_SCREENSHOT_H

#include "libsys/common.h"

/* PrintScreen (VK 44; F12 on macOS): write the frame to SCnnnnn.PCX in the
 * game folder, the first number that is free (0x40A2B0, 0x407159). Call once
 * a frame, before ls_blit. */
void screenshot_tick(void);

#endif /* DKE_SCREENSHOT_H */
