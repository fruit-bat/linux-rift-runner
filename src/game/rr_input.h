// Copyright (c) 2024 fruit-bat.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "game_input.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RR_INP_BIT_L 1
#define RR_INP_BIT_R 2
#define RR_INP_BIT_U 4
#define RR_INP_BIT_D 8
#define RR_INP_BIT_F 16      // fire; held, charges the beam
#define RR_INP_BIT_B 32      // bomb
#define RR_INP_BIT_START 64  // settings between games, pause in a game: on a pad only
#define RR_INP_BIT_POWER 128 // takes the power up lit on the bar: on a pad only

static inline bool is_rr_input_play(const uint16_t input) {
	return (input & (RR_INP_BIT_F | RR_INP_BIT_B)) != 0;
}

#ifdef __cplusplus
}
#endif
