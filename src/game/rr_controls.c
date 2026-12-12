// Copyright (c) 2024 fruit-bat.

// See rr_controls.h.

#include <stdio.h>
#include "rr_controls.h"
#include "rr_input.h"
#include "rr_sound.h"
#include "game_input.h"
#include "game_render.h"
#include "game_pallet.h"
#include "host.h"

#define TOP 112
#define LINE 30
// The actions, then putting them all back as they were
#define ROWS (HOST_ACTIONS + 1)
// Five seconds to press something before giving up
#define WAIT_FRAMES 300
#define KEYS_W 13
#define PAD_W 12

static const char* const _names[HOST_ACTIONS] = { "LEFT", "RIGHT", "UP", "DOWN", "FIRE", "BOMB", "START", "POWER" };

// Text has to outlive the screen that shows it, as the renderer keeps
// drawing the last frame until the next screen has been set up
static GameText_t _title, _head, _rows[ROWS], _help[2];

void rr_controls_run(void (*draw_back)(uint32_t frame)) {
	uint32_t row = 0, column = 0;
	bool waiting = false;
	uint32_t waited = 0;
	game_text_set(&_title, "CONTROLS", 3);
	char s[GAME_TEXT_MAX + 1];
	snprintf(s, sizeof(s), "%-5s  %-*s   %-*s ", "", KEYS_W, "KEYS", PAD_W, "PAD/STICK");
	game_text_set(&_head, s, GAME_TEXT_BIG);
	game_input_hold();

	for (uint32_t frame = 0; ; ++frame) {
		rr_wait_for_frame();
		if (waiting) {
			// Taken, cancelled with Escape, or given up on
			if (!host_bind_capturing() || ++waited > WAIT_FRAMES) {
				host_bind_cancel();
				waiting = false;
				game_input_hold();
			}
			// Nothing is pressed in the game while waiting
			game_input_pressed();
		}
		else {
			const uint16_t pressed = game_input_pressed();
			if (pressed & RR_INP_BIT_START) break;
			if (pressed & RR_INP_BIT_D) row = (row + 1) % ROWS;
			if (pressed & RR_INP_BIT_U) row = (row + ROWS - 1) % ROWS;
			if (pressed & (RR_INP_BIT_L | RR_INP_BIT_R)) column ^= 1;
			if (row == HOST_ACTIONS) {
				if (pressed & RR_INP_BIT_F) host_bind_defaults();
			}
			else if (pressed & RR_INP_BIT_F) {
				host_bind_capture(row, column);
				waiting = true;
				waited = 0;
			}
			else if (pressed & RR_INP_BIT_B) {
				host_bind_clear(row, column);
			}
		}

		const bool flash = (frame >> 4) & 1;
		for (uint32_t i = 0; i < HOST_ACTIONS; ++i) {
			char keys[KEYS_W + 1], pad[PAD_W + 1];
			host_bind_text(i, 0, keys, sizeof(keys));
			host_bind_text(i, 1, pad, sizeof(pad));
			if (waiting && i == row) snprintf(column ? pad : keys, column ? sizeof(pad) : sizeof(keys), "?");
			const bool on = i == row && (flash || waiting);
			const char l0 = on && !column ? '<' : ' ', r0 = on && !column ? '>' : ' ';
			const char l1 = on && column ? '<' : ' ', r1 = on && column ? '>' : ' ';
			snprintf(s, sizeof(s), "%-5s %c%-*s%c %c%-*s%c", _names[i], l0, KEYS_W, keys, r0, l1, PAD_W, pad, r1);
			game_text_set(&_rows[i], s, GAME_TEXT_BIG);
		}
		const bool on = row == HOST_ACTIONS && flash;
		snprintf(s, sizeof(s), "%c%s%c", on ? '<' : ' ', "PUT BACK AS THEY WERE", on ? '>' : ' ');
		game_text_set(&_rows[HOST_ACTIONS], s, GAME_TEXT_BIG);
		if (waiting) {
			game_text_set(&_help[0], column ? "PRESS A BUTTON OR MOVE A STICK" : "PRESS A KEY", GAME_TEXT_BIG);
			game_text_set(&_help[1], column ? "OR WAIT TO GIVE UP" : "ESC GIVES UP", GAME_TEXT_BIG);
		}
		else {
			game_text_set(&_help[0], "FIRE ADDS  BOMB CLEARS", GAME_TEXT_BIG);
			game_text_set(&_help[1], "START GOES BACK", GAME_TEXT_BIG);
		}

		game_spr_begin();
		// First, as the text draws straight into the row over what is before it
		if (draw_back) draw_back(frame);
		game_spr_text_centre(&_title, 40, game_pallet_rainbow(frame >> 3));
		// The same width, so lined up
		const int32_t x = (GAME_SCREEN_W - game_text_width(&_rows[0])) >> 1;
		game_spr_text(&_head, x, TOP - LINE, game_pallet(GAME_CYAN));
		for (uint32_t i = 0; i < HOST_ACTIONS; ++i) {
			game_spr_text(&_rows[i], x, TOP + i * LINE, game_pallet(i == row ? GAME_YELLOW : GAME_WHITE));
		}
		game_spr_text_centre(&_rows[HOST_ACTIONS], TOP + HOST_ACTIONS * LINE + 8,
			game_pallet(row == HOST_ACTIONS ? GAME_YELLOW : GAME_WHITE));
		game_spr_text_centre(&_help[0], 396, game_pallet(GAME_CYAN));
		game_spr_text_centre(&_help[1], 418, game_pallet(GAME_CYAN));
		game_spr_end();
	}
	host_bind_cancel();
	game_input_hold();
}
