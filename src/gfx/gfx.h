// The frame's draw list: what the game draws each frame, kept for the GPU
// renderer (src/platform/render_gpu.c) to draw. Positions are in the game's
// pixels, 480 high and gfx_w wide, which follows the shape of the window;
// colours are RGBA, red in the low byte (gfx_rgba).
//
// Drawn in the order the Pico's renderer had: sprites (prio) added earlier
// are in front of those added later; things that drew straight into the row
// (text, lines, fills) go over whatever was added before them. So: anything
// not prio added before the first prio item is at the back, then the prio
// items, last added at the back, then the rest of the not prio, in order.
#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GFX_H 480
// The narrowest and widest the game is, 4:3 to 2.4:1
#define GFX_W_MIN 640
#define GFX_W_MAX 1152

// The game's width now. Only changed between frames, while the game waits.
extern int32_t gfx_w;

#define GFX_ITEMS 2048
#define GFX_SPANS 98304
#define GFX_CHARS 8192
#define GFX_EVENTS 256

typedef enum {
	GFX_KIND_SPANS = 0, // runs of colour, a row each
	GFX_KIND_IMAGE,     // a picture, drawn any size
	GFX_KIND_TEXT,      // characters of the 8x8 font
} GfxKind_e;

typedef struct {
	int16_t y, x0, x1; // x1 not included
	uint32_t rgba;
} GfxSpan_t;

// A picture made once, kept by the renderer the first time it is drawn.
// Its pixels must last as long as the program. With a name, it is drawn from
// the vector art of that name (assets/art/<name>.svg) if there is one, at the
// screen's own resolution, turned and flipped as asked; else from its pixels.
typedef struct {
	uint16_t w, h;
	const uint32_t* rgba; // w * h of them, a row at a time
	const char* name;
	float turn;           // degrees clockwise, about the middle
	uint8_t flip_x, flip_y;
	uint16_t draw_w, draw_h; // the size it is drawn, in game pixels, if known
} GfxImage_t;

// Pictures the renderer should make ready before they are first drawn, so
// none is made in the middle of play. They must last as long as the program.
void gfx_image_ready(const GfxImage_t* image);
uint32_t gfx_images_ready(const GfxImage_t* const** images);

typedef struct {
	uint8_t kind;
	uint8_t prio;
	uint8_t scale;  // text: times the size of the font
	uint8_t smooth; // text: at twice the size, smoothed
	uint8_t glow;   // how much it glows, 0 to 255, see gfx_glow
	uint8_t fixed;  // not shaken, see gfx_fixed
	uint8_t pad[2];
	uint32_t first, count; // spans or characters
	int32_t x, y, w, h;    // images and text
	uint32_t rgba;         // text: the colour; images: the flash colour, if flash
	uint32_t flash;        // images: drawn all in rgba
	const GfxImage_t* image;
} GfxItem_t;

// What is behind everything: stars in layers, and hills in layers in front
// of them, each going by slower the further away it is
typedef struct {
	float scroll;        // how far the land has gone by, in pixels
	int16_t top, bottom; // the rows it fills; none if top >= bottom
	uint32_t hills;      // the colour of the nearest hills, alpha 0 for none
	int16_t from, to;    // the hills only between these x on the screen, faded in at each end
} GfxBackdrop_t;

// The land, as columns GFX_LAND_W wide, each with the top of its floor and
// the bottom of its ceiling at its left and right edges, straight between,
// drawn by the GPU in true colour behind everything but the backdrop
#define GFX_LAND_COLS 80
#define GFX_LAND_W 16
#define GFX_LAND_SECTIONS 8

typedef struct {
	int16_t fl, fr, cl, cr; // beyond top or bottom for none
	uint8_t section;
	uint8_t windows;        // lit windows in the floor, if level
	uint16_t pad;
} GfxLandCol_t;

typedef struct {
	uint32_t rim, body, dark, window;
} GfxLandColours_t;

typedef struct {
	int16_t n;           // columns, 0 for no land
	int16_t x0;          // the screen x of the first column's left edge
	int32_t c0;          // which column in the world the first is
	int16_t top, bottom; // the rows it is drawn in
	int16_t rim;         // how deep the bright edge is
	int16_t pad;
	GfxLandCol_t col[GFX_LAND_COLS];
	GfxLandColours_t colours[GFX_LAND_SECTIONS];
} GfxLand_t;

// Particles and shaking, which only the PC has, so play is the same without
typedef enum {
	GFX_FX_EXPLODE = 0, // size 0 (small) to 3 (huge): sparks, embers, smoke and a ring
	GFX_FX_SMOKE,       // a puff of smoke, as from a rocket
	GFX_FX_SPARKS,      // a few sparks, from a hit
	GFX_FX_SHAKE,       // the screen shaken, size 0 to 3
} GfxFx_e;

typedef struct {
	uint8_t kind, size;
	uint16_t pad;
	float x, y; // on the screen, in game pixels
	uint32_t rgba;
} GfxEvent_t;

typedef struct {
	int32_t w; // the game's width when it was made
	GfxBackdrop_t backdrop;
	GfxLand_t land;
	uint32_t events_n; // since the last frame
	GfxEvent_t events[GFX_EVENTS];
	uint32_t items_n, spans_n, chars_n;
	GfxItem_t items[GFX_ITEMS];
	GfxSpan_t spans[GFX_SPANS];
	uint8_t chars[GFX_CHARS];
} GfxList_t;

static inline uint32_t gfx_rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
	return (r & 0xff) | ((g & 0xff) << 8) | ((b & 0xff) << 16) | ((a & 0xff) << 24);
}

// A Pico pixel, RGB 3-3-2, as RGBA
uint32_t gfx_rgb332(uint8_t p);

// Starts a frame's list afresh. What is in it stays shown until the next.
void gfx_begin(void);

// The backdrop for the frame, see GfxBackdrop_t. Without one it is black.
void gfx_backdrop(float scroll, int32_t top, int32_t bottom, uint32_t hills);
// After gfx_backdrop: the hills only between x from and to on the screen
void gfx_backdrop_span(int32_t from, int32_t to);

// The land for the frame, see GfxLand_t. Without it there is none.
void gfx_land(const GfxLand_t* land);

// Particles or shaking, see GfxFx_e, at x, y on the screen. rgba 0 for the
// usual colours.
void gfx_fx(GfxFx_e kind, float x, float y, uint32_t size, uint32_t rgba);

// Whether what is added from now on stays still when the screen shakes, as
// the score and the power bar do. Not, at the start of each frame.
void gfx_fixed(bool fixed);

// How much what is added from now on glows, 0 (not at all, as at the start
// of each frame) to 255: lit up, with a halo of light round it
void gfx_glow(uint32_t amount);

// Runs of colour, added between these
void gfx_spans_begin(bool prio);
void gfx_span(int32_t y, int32_t x0, int32_t x1, uint32_t rgba);
void gfx_spans_end(void);

void gfx_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgba, bool prio);
// flash: drawn all in that colour, or 0 for as it is
void gfx_image(const GfxImage_t* image, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t flash);
void gfx_text(const uint8_t* s, uint32_t n, int32_t x, int32_t y, uint32_t scale, bool smooth, uint32_t rgba);

// The list as it is now
const GfxList_t* gfx_list(void);

// A character of the font, n pixels square, a byte of coverage each: 8 as
// it is, or 16, 32 or 64 smoothed and with soft edges
void gfx_glyph(uint32_t c, uint32_t n, uint8_t* alpha);

#ifdef __cplusplus
}
#endif
