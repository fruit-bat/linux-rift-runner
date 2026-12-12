#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The input bits held now, from the front end (host.h): the keyboard, a pad,
// or a scenario
uint16_t game_input_get(void);

// Bits that have gone down since the last call. Call it once a frame.
uint16_t game_input_pressed(void);

// Bits held now don't count as pressed until let go, as when a screen is
// opened or left, so the button that did it does nothing on the next
void game_input_hold(void);

#ifdef __cplusplus
}
#endif
