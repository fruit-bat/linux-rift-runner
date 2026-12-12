#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "hstx_dvi_sprite.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GAME_SCREEN_W MODE_H_ACTIVE_PIXELS
#define GAME_SCREEN_H MODE_V_ACTIVE_LINES
#define GAME_TEXT_MAX 40

// A line of text that can be drawn at 1 or more times the size of the font
typedef struct {
	TextGrid8_t grid;
	uint32_t scale;
	bool smooth;
	uint8_t s[GAME_TEXT_MAX];
} GameText_t;

// The frame's drawing starts afresh with each begin (gfx_begin). Sprites
// added first are in front, so add the most important first.
void game_spr_begin(void);
// A sprite drawn by a renderer, called for each of its rows now, what it
// draws kept in the frame's draw list (gfx.h)
void game_spr_add(int32_t x, int32_t y, uint32_t w, uint32_t h, void* d1, void* d2, SpriteRenderer r);
void game_spr_end(void);

// The following draw over whatever was added before them, but sprites added
// after draw over them, so add fills first and text last.

// Fills the whole screen
void game_spr_fill(hstx_dvi_pixel_t* p);
void game_spr_hline(int32_t x, int32_t y, uint32_t len, hstx_dvi_pixel_t* p);

// As a scale: twice the size of the font, smoothed, as game_text_set_smooth
#define GAME_TEXT_BIG 0x102

void game_text_set(GameText_t* t, const char* s, uint32_t scale);
// Only shows the first n characters, for typing text out
void game_text_set_n(GameText_t* t, const char* s, uint32_t n, uint32_t scale);
// At twice the size of the font, with the steps in its diagonals smoothed
// rather than every pixel doubled
void game_text_set_smooth(GameText_t* t, const char* s);
int32_t game_text_width(const GameText_t* t);
void game_spr_text(GameText_t* t, int32_t x, int32_t y, hstx_dvi_pixel_t* p);
void game_spr_text_centre(GameText_t* t, int32_t y, hstx_dvi_pixel_t* p);

#ifdef __cplusplus
}
#endif
