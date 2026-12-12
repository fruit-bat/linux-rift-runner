// See game_render.h. On the PC, sprites are kept in the frame's draw list
// (gfx.h) as they are added.
#include "game_render.h"
#include "gfx.h"
#include <string.h>

extern int32_t gfx_capture_y;

void game_spr_begin(void) {
	gfx_begin();
}

void game_spr_add(int32_t x, int32_t y, uint32_t w, uint32_t h, void* d1, void* d2, SpriteRenderer r) {
	if (x >= GAME_SCREEN_W || x + (int32_t)w <= 0) return;
	int32_t r0 = y < 0 ? -y : 0;
	int32_t r1 = y + (int32_t)h > GAME_SCREEN_H ? GAME_SCREEN_H - y : (int32_t)h;
	if (r0 >= r1) return;
	gfx_spans_begin(true);
	for (int32_t row = r0; row < r1; ++row) {
		gfx_capture_y = y + row;
		r(d1, d2, NULL, x, row, 0);
	}
	gfx_spans_end();
}

void game_spr_end(void) {
}

void game_spr_fill(hstx_dvi_pixel_t* p) {
	gfx_rect(0, 0, GAME_SCREEN_W, GAME_SCREEN_H, gfx_rgb332(*p), false);
}

void game_spr_hline(int32_t x, int32_t y, uint32_t len, hstx_dvi_pixel_t* p) {
	gfx_rect(x, y, (int32_t)len, 1, gfx_rgb332(*p), false);
}

void game_text_set_n(GameText_t* t, const char* s, uint32_t n, uint32_t scale) {
	uint32_t len = strlen(s);
	if (len > GAME_TEXT_MAX) len = GAME_TEXT_MAX;
	for (uint32_t i = 0; i < len; ++i) {
		t->s[i] = i < n ? s[i] : ' ';
	}
	t->grid.w = len;
	t->grid.s = t->s;
	t->grid.font = NULL;
	t->smooth = false;
	if (scale == GAME_TEXT_BIG) {
		t->scale = 2;
		t->smooth = true;
	}
	else {
		t->scale = scale ? scale : 1;
	}
}

void game_text_set_smooth(GameText_t* t, const char* s) {
	game_text_set(t, s, GAME_TEXT_BIG);
}

void game_text_set(GameText_t* t, const char* s, uint32_t scale) {
	game_text_set_n(t, s, GAME_TEXT_MAX, scale);
}

int32_t game_text_width(const GameText_t* t) {
	return t->grid.w * 8 * t->scale;
}

void game_spr_text(GameText_t* t, int32_t x, int32_t y, hstx_dvi_pixel_t* p) {
	if (!t->grid.w) return;
	gfx_text(t->s, t->grid.w, x, y, t->scale, t->smooth, gfx_rgb332(*p));
}

void game_spr_text_centre(GameText_t* t, int32_t y, hstx_dvi_pixel_t* p) {
	game_spr_text(t, ((GAME_SCREEN_W - game_text_width(t)) >> 1) & ~3, y, p);
}
