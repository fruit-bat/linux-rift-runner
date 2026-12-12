#include "game_input.h"
#include "host.h"

static uint16_t _last_input = 0;

uint16_t game_input_get(void) {
	return (uint16_t)host_buttons();
}

uint16_t game_input_pressed(void) {
	const uint16_t input = game_input_get();
	const uint16_t pressed = input & ~_last_input;
	_last_input = input;
	return pressed;
}

void game_input_hold(void) {
	_last_input = 0xffff;
}
