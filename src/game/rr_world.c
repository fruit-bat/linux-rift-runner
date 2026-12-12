// Copyright (c) 2024 fruit-bat.

// See rr_world.h.
//
// The land is columns RR_COL_W pixels wide, each with the top of its floor
// and the bottom of its ceiling at its left and right edges, straight between.
// Smooth land slopes from one column to the next; blocky land, buildings and
// fortress walls, steps. Columns are made a little ahead of the screen, into
// a ring. Each frame the columns on the screen are handed to the GPU to draw;
// see Drawing below.

#include "rr_world.h"
#include "rr_enemy.h"
#include "game_pallet.h"
#include "gfx.h"
#include <string.h>

#define RR_COL_SHIFT 4
#define RR_COL_W (1 << RR_COL_SHIFT)
#define RR_RING 128
// Columns made ahead of the left of the screen
#define RR_AHEAD (RR_VIS + 5)
// On the screen, part columns at either end, now and at the widest
#define RR_VIS ((GAME_SCREEN_W >> RR_COL_SHIFT) + 1)
#define RR_VIS_MAX ((GFX_W_MAX >> RR_COL_SHIFT) + 1)
// The bright edge along the top of the floor and bottom of the ceiling
#define RR_RIM 6
// The rows of windows on each floor of a building, of 16
#define RR_WINDOW_ROWS 6
// No floor, or no ceiling, just out of sight
#define RR_FLOOR_NONE (RR_PLAY_BOTTOM + 16)
#define RR_CEIL_NONE (RR_PLAY_TOP - 16)
// Level ground to start on
#define RR_START_COLS 44
// The fewest columns between things on the ground; more where the land is
// blocky, as it is level nearly everywhere, and too many on the same rows
// are more than the renderer can draw
#define RR_PLACE_GAP 3
#define RR_PLACE_GAP_BLOCKY 8

typedef struct {
	const char* name;
	int16_t f_lo, f_hi; // the top of the floor between these
	int16_t c_lo, c_hi; // the bottom of the ceiling between these
	int16_t gap;        // the least room between them
	uint8_t blocky;
	uint8_t windows;
	uint16_t len;       // columns
	hstx_dvi_pixel_t rim, body, dark, window;
	hstx_dvi_pixel_t hill; // 0 for no hills
} RrSectionInfo_t;

static const RrSectionInfo_t _sections[RR_SECTIONS] = {
	[RR_SEC_RIDGES] = { "RIDGES", 272, 424, RR_CEIL_NONE, RR_CEIL_NONE, 0, 0, 0, 150,
		RR_RGB(96, 255, 64), RR_RGB(160, 96, 32), RR_RGB(96, 64, 0), 0, RR_RGB(64, 32, 128) },
	[RR_SEC_CAVERNS] = { "CAVERNS", 312, 424, 64, 152, 160, 0, 0, 150,
		RR_RGB(0, 255, 224), RR_RGB(32, 96, 128), RR_RGB(0, 64, 96), 0, 0 },
	[RR_SEC_DEBRIS] = { "DEBRIS FIELD", 392, 432, RR_CEIL_NONE, RR_CEIL_NONE, 0, 0, 0, 150,
		RR_RGB(224, 224, 224), RR_RGB(128, 128, 128), RR_RGB(64, 64, 64), 0, RR_RGB(0, 32, 96) },
	[RR_SEC_CITY] = { "CITY", 240, 416, RR_CEIL_NONE, RR_CEIL_NONE, 0, 1, 1, 150,
		RR_RGB(255, 160, 0), RR_RGB(32, 32, 128), RR_RGB(32, 32, 96), RR_RGB(255, 255, 96), RR_RGB(64, 0, 96) },
	[RR_SEC_FORTRESS] = { "FORTRESS", 288, 432, 64, 160, 136, 1, 0, 150,
		RR_RGB(255, 64, 192), RR_RGB(96, 32, 128), RR_RGB(64, 0, 96), 0, 0 },
	[RR_SEC_WARSHIP] = { "WARSHIP", RR_FLOOR_NONE, RR_FLOOR_NONE, RR_CEIL_NONE, RR_CEIL_NONE, 0, 0, 0, 0,
		0, 0, 0, 0, RR_RGB(96, 0, 32) },
};

typedef struct {
	int16_t fl, fr, cl, cr;
	uint8_t section;
} RrCol_t;

static RrCol_t _col[RR_RING];
static int32_t _cam = 0;
// The next column to make
static int32_t _gen = 0;
static uint32_t _gen_section = 0;
static int32_t _gen_left = 0;
static uint32_t _loop = 0;
static bool _boss_held = false;
static int32_t _floor = 400, _ceil = RR_CEIL_NONE;
static int32_t _f_slope = 0, _c_slope = 0;
static int32_t _f_run = 0, _c_run = 0;
static int32_t _place_wait = 0, _place_wait_c = 0;


// ----------------------------------------------------------------------------
// Making the land

static int32_t pick(int32_t lo, int32_t hi, int32_t step) {
	if (hi <= lo) return lo;
	return lo + (int32_t)(game_rand() % (uint32_t)((hi - lo) / step + 1)) * step;
}

// Walks smoothly between lo and hi, sloping a run of columns at a time
static int32_t walk(int32_t v, int32_t lo, int32_t hi, int32_t* slope, int32_t* run) {
	if (v < lo) return v + 16 > lo ? lo : v + 16;
	if (v > hi) return v - 16 < hi ? hi : v - 16;
	if (*run <= 0) {
		static const int8_t slopes[8] = { -16, -16, -8, 0, 0, 8, 16, 16 };
		*slope = slopes[game_rand() & 7];
		*run = *slope ? 1 + game_rand() % 4 : 2 + game_rand() % 5;
	}
	--*run;
	const int32_t n = v + *slope;
	if (n < lo || n > hi) {
		*slope = -*slope;
		return v;
	}
	return n;
}

static void next_section(void) {
	if (_gen_section == RR_SEC_WARSHIP) {
		_gen_section = 0;
		++_loop;
	}
	else {
		++_gen_section;
	}
	_gen_left = _sections[_gen_section].len;
	_boss_held = _gen_section == RR_SEC_WARSHIP;
	_f_run = _c_run = 0;
}

static void make_column(void) {
	const RrSectionInfo_t* s = &_sections[_gen_section];
	RrCol_t* c = &_col[_gen & (RR_RING - 1)];
	const RrCol_t* p = &_col[(_gen - 1) & (RR_RING - 1)];
	c->section = _gen_section;
	if (_gen < RR_START_COLS) {
		c->fl = c->fr = _floor = 424;
		c->cl = c->cr = _ceil = RR_CEIL_NONE;
	}
	else if (s->blocky) {
		if (_f_run <= 0) {
			_floor = pick(s->f_lo, s->f_hi, 16);
			_f_run = 2 + game_rand() % 4;
		}
		--_f_run;
		if (_c_run <= 0) {
			_ceil = s->c_hi > RR_CEIL_NONE ? pick(s->c_lo, s->c_hi, 16) : RR_CEIL_NONE;
			_c_run = 2 + game_rand() % 4;
		}
		--_c_run;
		if (_floor - _ceil < s->gap) _ceil = _floor - s->gap;
		c->fl = c->fr = _floor;
		c->cl = c->cr = _ceil;
	}
	else {
		c->fl = _floor;
		c->cl = _ceil;
		_floor = walk(_floor, s->f_lo, s->f_hi, &_f_slope, &_f_run);
		_ceil = walk(_ceil, s->c_lo, s->c_hi, &_c_slope, &_c_run);
		if (_floor - _ceil < s->gap) _ceil = _floor - s->gap;
		c->fr = _floor;
		c->cr = _ceil;
	}

	// Things on the ground, where it is level for two columns
	if (_place_wait) --_place_wait;
	if (_place_wait_c) --_place_wait_c;
	if (_gen > RR_START_COLS) {
		const int32_t x = _gen << RR_COL_SHIFT;
		if (!_place_wait && c->fl == c->fr && p->fl == p->fr && p->fr == c->fl && c->fl < RR_PLAY_BOTTOM - 8) {
			if (rr_enemy_place(x, c->fl, false, _gen_section)) _place_wait = s->blocky ? RR_PLACE_GAP_BLOCKY : RR_PLACE_GAP;
		}
		if (!_place_wait_c && c->cl == c->cr && p->cl == p->cr && p->cr == c->cl && c->cl > RR_PLAY_TOP + 8) {
			if (rr_enemy_place(x, c->cl, true, _gen_section)) _place_wait_c = s->blocky ? RR_PLACE_GAP_BLOCKY : RR_PLACE_GAP;
		}
	}

	++_gen;
	if (!_boss_held && --_gen_left <= 0) next_section();
}

void rr_world_init(void) {
	_cam = 0;
	_gen = 0;
	_loop = 0;
	_gen_section = RR_SEC_RIDGES;
	_gen_left = _sections[_gen_section].len + RR_START_COLS;
	_boss_held = false;
	_floor = 424;
	_ceil = RR_CEIL_NONE;
	_f_run = _c_run = 0;
	_f_slope = _c_slope = 0;
	_place_wait = _place_wait_c = 0;
	memset(_col, 0, sizeof(_col));
	for (uint32_t i = 0; i < RR_RING; ++i) {
		_col[i].fl = _col[i].fr = RR_FLOOR_NONE;
		_col[i].cl = _col[i].cr = RR_CEIL_NONE;
	}
	while (_gen < RR_AHEAD) make_column();

}

void rr_world_scroll(int32_t dx) {
	_cam += dx;
	const int32_t want = ((_cam >> RR_FP) >> RR_COL_SHIFT) + RR_AHEAD;
	while (_gen < want) make_column();
}

int32_t rr_world_camera(void) {
	return _cam;
}

int32_t rr_world_sx(int32_t x) {
	return (x - _cam) >> RR_FP;
}

static int32_t fx_wrap(int32_t x) {
	return x;
}

static const GameFxView_t _fx_view = { rr_world_sx, fx_wrap, RR_PLAY_TOP, RR_PLAY_BOTTOM, NULL };

const GameFxView_t* rr_world_fx_view(void) {
	return &_fx_view;
}

// The column, or NULL if it has not been made or has gone
static const RrCol_t* column(int32_t c) {
	if (c >= _gen || c < _gen - RR_RING || c < 0) return NULL;
	return &_col[c & (RR_RING - 1)];
}

int32_t rr_world_floor(int32_t px) {
	const RrCol_t* c = column(px >> RR_COL_SHIFT);
	if (!c) return RR_FLOOR_NONE;
	const int32_t f = px & (RR_COL_W - 1);
	return c->fl + (c->fr - c->fl) * (2 * f + 1) / (2 * RR_COL_W);
}

int32_t rr_world_ceil(int32_t px) {
	const RrCol_t* c = column(px >> RR_COL_SHIFT);
	if (!c) return RR_CEIL_NONE;
	const int32_t f = px & (RR_COL_W - 1);
	return c->cl + (c->cr - c->cl) * (2 * f + 1) / (2 * RR_COL_W);
}

int32_t rr_world_floor_min(int32_t px0, int32_t px1) {
	int32_t m = RR_FLOOR_NONE;
	for (int32_t x = px0; x <= px1; x += 4) {
		const int32_t f = rr_world_floor(x);
		if (f < m) m = f;
	}
	return m;
}

int32_t rr_world_ceil_max(int32_t px0, int32_t px1) {
	int32_t m = RR_CEIL_NONE;
	for (int32_t x = px0; x <= px1; x += 4) {
		const int32_t c = rr_world_ceil(x);
		if (c > m) m = c;
	}
	return m;
}

uint32_t rr_world_section(int32_t px) {
	const RrCol_t* c = column(px >> RR_COL_SHIFT);
	return c ? c->section : RR_SEC_RIDGES;
}

const char* rr_world_section_name(uint32_t section) {
	return _sections[section < RR_SECTIONS ? section : 0].name;
}

uint32_t rr_world_loop(void) {
	return _loop;
}

void rr_world_release_boss(void) {
	if (_boss_held) {
		_boss_held = false;
		next_section();
	}
}

void rr_world_jump(uint32_t section) {
	_gen_section = section < RR_SECTIONS ? section : 0;
	_gen_left = _sections[_gen_section].len;
	_boss_held = _gen_section == RR_SEC_WARSHIP;
	_f_run = _c_run = 0;
}

// ----------------------------------------------------------------------------
// Drawing
//
// On the PC the land is drawn by the GPU (gfx_land): it is handed the columns
// on the screen and the sections' colours, and works out every pixel itself.
// The hills behind are the GPU's backdrop (rr_world_draw_back).

void rr_world_draw_terrain(void) {
	static GfxLand_t land;
	static bool coloured = false;
	if (!coloured) {
		for (uint32_t i = 0; i < RR_SECTIONS && i < GFX_LAND_SECTIONS; ++i) {
			const RrSectionInfo_t* s = &_sections[i];
			land.colours[i] = (GfxLandColours_t){ gfx_rgb332(s->rim), gfx_rgb332(s->body), gfx_rgb332(s->dark), gfx_rgb332(s->window) };
		}
		coloured = true;
	}
	const int32_t cam = _cam >> RR_FP;
	const int32_t c0 = cam >> RR_COL_SHIFT;
	land.x0 = (int16_t)-(cam & (RR_COL_W - 1));
	land.c0 = c0;
	land.top = RR_PLAY_TOP;
	land.bottom = RR_PLAY_BOTTOM;
	land.rim = RR_RIM;
	uint32_t n = RR_VIS;
	if (n > GFX_LAND_COLS) n = GFX_LAND_COLS;
	bool any = false;
	// A section without land of its own (the warship's) is drawn, where the
	// land before it runs down into it, in that land's colours
	const RrCol_t* before = column(c0 - 1);
	uint8_t carry = before ? before->section : RR_SEC_RIDGES;
	for (uint32_t i = 0; i < n; ++i) {
		const RrCol_t* c = column(c0 + (int32_t)i);
		GfxLandCol_t* g = &land.col[i];
		if (!c) {
			*g = (GfxLandCol_t){ RR_FLOOR_NONE, RR_FLOOR_NONE, RR_CEIL_NONE, RR_CEIL_NONE, 0, 0, 0 };
			continue;
		}
		uint8_t sec = c->section;
		if (_sections[sec].body) carry = sec;
		else sec = carry;
		*g = (GfxLandCol_t){ c->fl, c->fr, c->cl, c->cr, sec, _sections[sec].windows, 0 };
		any |= c->fl < RR_PLAY_BOTTOM || c->fr < RR_PLAY_BOTTOM || c->cl >= RR_PLAY_TOP || c->cr >= RR_PLAY_TOP;
	}
	land.n = any ? (int16_t)n : 0;
	gfx_land(&land);
}

// On the PC the stars and hills are the GPU's backdrop (gfx.h), drawn
// at the screen's own resolution and scrolling smoothly
void rr_world_draw_stars(uint32_t scroll) {
	gfx_backdrop((float)scroll, 0, GAME_SCREEN_H, 0);
}

// The hills are behind the land of sections that have them, and only there:
// where a section with hills meets one without, they start or stop at the
// join, so they come in with the land rather than all at once
void rr_world_draw_back(void) {
	const int32_t cam = _cam >> RR_FP;
	const RrSectionInfo_t* l = &_sections[rr_world_section(cam)];
	const RrSectionInfo_t* r = &_sections[rr_world_section(cam + GAME_SCREEN_W - 1)];
	const RrSectionInfo_t* s = &_sections[rr_world_section(cam + (GAME_SCREEN_W >> 1))];
	int32_t from = INT16_MIN, to = INT16_MAX;
	if (!l->hill != !r->hill) {
		// One join on the screen: find it
		int32_t x = (cam & ~(RR_COL_W - 1)) + RR_COL_W;
		while (x < cam + GAME_SCREEN_W && !_sections[rr_world_section(x)].hill == !l->hill) x += RR_COL_W;
		if (l->hill) to = x - cam;
		else from = x - cam;
		s = l->hill ? l : r;
	}
	else if (l->hill && !s->hill) s = l;
	gfx_backdrop((float)_cam / (1 << RR_FP), RR_PLAY_TOP, RR_PLAY_BOTTOM, s->hill ? gfx_rgb332(s->hill) : 0);
	gfx_backdrop_span(from, to);
}
