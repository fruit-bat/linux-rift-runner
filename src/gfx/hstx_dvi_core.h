// What the game takes from the Pico's DVI display: its size and its pixels,
// RGB 3-3-2 in a byte. The drawing itself is gfx.h's.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The width follows the window, see gfx.h
extern int32_t gfx_w;
#define MODE_H_ACTIVE_PIXELS gfx_w
#define MODE_V_ACTIVE_LINES  480

typedef uint8_t hstx_dvi_pixel_t;

// Only there for the renderers' signature: nothing is drawn into it
typedef struct hstx_dvi_row hstx_dvi_row_t;

#define HSTX_DVI_PIXEL_RGB(R, G, B) \
	(((R) & 0b11100000) | (((G) >> 3) & 0b00011100) | (((B) >> 6) & 0b00000011))

static inline hstx_dvi_pixel_t hstx_dvi_pixel_dim(const hstx_dvi_pixel_t p) {
	return ((p & 0b11000000) >> 1) | ((p & 0b00011000) >> 1) | ((p & 0b00000010) >> 1);
}

#ifdef __cplusplus
}
#endif
