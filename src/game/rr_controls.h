// Copyright (c) 2024 fruit-bat.

// The settings' CONTROLS page: the keys, and the pad or joystick buttons and
// sticks, for each of the game's input bits (host.h). Up and down pick one,
// left and right go between keys and pad, fire adds the next one pressed,
// bomb clears them, start goes back.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// draw_back adds what goes behind, or NULL
void rr_controls_run(void (*draw_back)(uint32_t frame));

#ifdef __cplusplus
}
#endif
