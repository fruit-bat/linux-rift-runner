// What is left of the Pico's sprite renderer: the shape of a renderer, and
// the calls renderers make to draw a row. On the PC a renderer is called for
// each row as its sprite is added (game_spr_add), and what it draws is kept
// as runs of colour in the frame's draw list (gfx.h).
#pragma once

#include "hstx_dvi_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	uint8_t d[8];
} Tile8x8p2_t;

// Range of characters covered by a TextGrid8_t font (8 bytes per glyph)
#define TEXT_GRID8_FIRST_CHAR 32
#define TEXT_GRID8_LAST_CHAR 126

typedef struct {
	uint16_t w;
	uint8_t *s;
	uint8_t *font;
} TextGrid8_t;

typedef uint8_t SpriteId;

// Draws row of a sprite at x. r is not used on the PC.
typedef void (*SpriteRenderer)(
	const void* d1,
	const void* d2,
	hstx_dvi_row_t* r,
	const int32_t x,
	const int32_t row,
	const SpriteId spriteId
);

typedef struct {
	int16_t x0, x1; // x1 is not included
	hstx_dvi_pixel_t p;
} SpriteSpan_t;

// A run of one colour on the row being drawn, from x0 up to but not including x1
void sprite_render_span(hstx_dvi_row_t* r, int32_t x0, int32_t x1, const hstx_dvi_pixel_t p, const SpriteId spriteId);
void sprite_render_spans(hstx_dvi_row_t* r, const SpriteSpan_t* spans, uint32_t n, const SpriteId spriteId);

// An 8 pixel wide tile of one colour, d1 the tile and d2 the colour
void sprite_renderer_sprite_8x8_p1(const void* d1, const void* d2, hstx_dvi_row_t* r, const int32_t x, const int32_t row, const SpriteId spriteId);

// Starts the drawing
void hstx_dvi_sprite_init_all(void);

// Hands over what has been drawn and waits for the next frame
void hstx_dvi_sprite_wait_for_frame(void);

#ifdef __cplusplus
}
#endif
