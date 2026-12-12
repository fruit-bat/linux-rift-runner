// Copyright (c) 2024 fruit-bat.

// See rr_art.h.

#include "rr_art.h"
#include "game_render.h"
#include "gfx.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Room for all the game's pictures
#define RR_ART_RUN_POOL 6144
#define RR_ART_ROW_POOL 1024

static RrRun_t _runs[RR_ART_RUN_POOL];
static uint16_t _rows[RR_ART_ROW_POOL];
static uint32_t _runs_used = 0;
static uint32_t _rows_used = 0;

void rr_art_make(RrArt_t* a, const char* const* rows, uint32_t h, const char* key,
	const hstx_dvi_pixel_t* pixels, uint32_t scale, bool flip) {
	if (h > RR_ART_MAX_H) h = RR_ART_MAX_H;
	a->scale = scale < 1 ? 1 : scale > 8 ? 8 : scale;
	a->h = h;
	a->w = 0;
	if (_rows_used + h + 1 > RR_ART_ROW_POOL) {
		printf("rr_art: out of rows\n");
		a->h = 0;
		a->row = _rows;
		a->run = _runs;
		return;
	}
	uint16_t* row = &_rows[_rows_used];
	_rows_used += h + 1;
	RrRun_t* run = &_runs[_runs_used];
	uint32_t n = 0;
	for (uint32_t r = 0; r < h; ++r) {
		row[r] = n;
		const char* s = rows[flip ? h - 1 - r : r];
		const uint32_t len = strlen(s);
		if (len > a->w) a->w = len > 255 ? 255 : len;
		uint32_t in_row = 0;
		for (uint32_t x = 0; x < len && x < 255; ) {
			const char* k = strchr(key, s[x]);
			if (!s[x] || !k) {
				++x;
				continue;
			}
			uint32_t e = x + 1;
			while (e < len && e < 255 && s[e] == s[x]) ++e;
			if (in_row < RR_ART_MAX_RUNS && _runs_used + n < RR_ART_RUN_POOL) {
				run[n].x0 = x;
				run[n].x1 = e;
				run[n].p = pixels[k - key];
				++n;
				++in_row;
			}
			x = e;
		}
	}
	row[h] = n;
	_runs_used += n;
	a->row = row;
	a->run = run;
	// And as a picture for the GPU, at its own size
	uint32_t* px = calloc((size_t)a->w * h + 1, sizeof(uint32_t));
	for (uint32_t r = 0; r < h; ++r) {
		for (uint32_t i = row[r]; i < row[r + 1]; ++i) {
			const uint32_t c = gfx_rgb332(run[i].p);
			for (uint32_t x = run[i].x0; x < run[i].x1; ++x) px[r * a->w + x] = c;
		}
	}
	a->image.w = a->w;
	a->image.h = (uint16_t)h;
	a->image.rgba = px;
}

#define RR_ART_NAMED 160
static const RrArt_t* _named[RR_ART_NAMED];
static uint32_t _named_n;

void rr_art_name(RrArt_t* a, const char* name, float turn, bool flip_x, bool flip_y) {
	a->image.name = name;
	a->image.turn = turn;
	a->image.flip_x = flip_x;
	a->image.flip_y = flip_y;
	a->image.draw_w = (uint16_t)rr_art_w(a);
	a->image.draw_h = (uint16_t)rr_art_h(a);
	gfx_image_ready(&a->image);
	if (_named_n < RR_ART_NAMED) _named[_named_n++] = a;
}

uint32_t rr_art_named(const RrArt_t** out, uint32_t max) {
	const uint32_t n = _named_n < max ? _named_n : max;
	for (uint32_t i = 0; i < n; ++i) out[i] = _named[i];
	return n;
}

void rr_art_draw(const RrArt_t* a, int32_t sx, int32_t sy) {
	gfx_image(&a->image, sx, sy, rr_art_w(a), rr_art_h(a), 0);
}

void rr_art_draw_flash(const RrArt_t* a, int32_t sx, int32_t sy, hstx_dvi_pixel_t flash) {
	gfx_image(&a->image, sx, sy, rr_art_w(a), rr_art_h(a), gfx_rgb332(flash));
}

void rr_spr_rect(int32_t x, int32_t y, uint32_t w, uint32_t h, hstx_dvi_pixel_t p) {
	gfx_rect(x, y, (int32_t)w, (int32_t)h, gfx_rgb332(p), true);
}
