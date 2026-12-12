// What a scenario (scenario.c) gives the test runner (headless.c)
#pragma once

#include <stdbool.h>
#include <stdint.h>

// The buttons held down at a frame, the game's input bits (rr_input.h)
uint32_t host_input(uint32_t frame);

// Called at the end of each frame, with the number of sprites enabled, for
// keeping track of how the game is going
void host_frame(uint32_t frame, uint32_t sprites);

// The scenario chosen on the command line
extern const char* host_mode;
