// See gfx.h. Also what is left of the Pico's sprite renderer
// (hstx_dvi_sprite.h): the calls a renderer makes to draw a row, which add
// runs of colour to the list instead.
#include "gfx.h"
#include "hstx_dvi_sprite.h"
#include "font_inv.h"
#include "host.h"
#include <stdint.h>
#include <string.h>

int32_t gfx_w = GFX_W_MIN;

static GfxList_t _list;
static GfxItem_t* _spans_item;
static uint8_t _glow, _fixed;
// Events since the last frame, kept apart from the list, as they come from
// the game's moves, before or after the frame's drawing starts
static GfxEvent_t _events[GFX_EVENTS];
static uint32_t _events_n;
static uint32_t _rgb332[256];

uint32_t gfx_rgb332(uint8_t p) {
	return _rgb332[p];
}

// Made before main, as pictures are made from them before the drawing starts
__attribute__((constructor)) static void make_colours(void) {
	for (uint32_t p = 0; p < 256; ++p) {
		const uint32_t r = ((p >> 5) & 7) * 255 / 7;
		const uint32_t g = ((p >> 2) & 7) * 255 / 7;
		const uint32_t b = (p & 3) * 255 / 3;
		_rgb332[p] = gfx_rgba(r, g, b, 255);
	}
}

void gfx_begin(void) {
	_list.items_n = 0;
	_list.spans_n = 0;
	_list.chars_n = 0;
	_list.backdrop.top = _list.backdrop.bottom = 0;
	_list.land.n = 0;
	_spans_item = NULL;
	_glow = 0;
	_fixed = 0;
}

void gfx_fx(GfxFx_e kind, float x, float y, uint32_t size, uint32_t rgba) {
	if (_events_n >= GFX_EVENTS) return;
	_events[_events_n++] = (GfxEvent_t){ (uint8_t)kind, (uint8_t)size, 0, x, y, rgba };
}

void gfx_land(const GfxLand_t* land) {
	_list.land = *land;
	if (_list.land.n > GFX_LAND_COLS) _list.land.n = GFX_LAND_COLS;
}

void gfx_fixed(bool fixed) {
	_fixed = fixed;
}

void gfx_backdrop(float scroll, int32_t top, int32_t bottom, uint32_t hills) {
	_list.backdrop.scroll = scroll;
	_list.backdrop.top = (int16_t)top;
	_list.backdrop.bottom = (int16_t)bottom;
	_list.backdrop.hills = hills;
	_list.backdrop.from = INT16_MIN;
	_list.backdrop.to = INT16_MAX;
}

void gfx_backdrop_span(int32_t from, int32_t to) {
	_list.backdrop.from = (int16_t)(from < INT16_MIN ? INT16_MIN : from > INT16_MAX ? INT16_MAX : from);
	_list.backdrop.to = (int16_t)(to < INT16_MIN ? INT16_MIN : to > INT16_MAX ? INT16_MAX : to);
}

void gfx_glow(uint32_t amount) {
	_glow = (uint8_t)(amount > 255 ? 255 : amount);
}

static GfxItem_t* add_item(GfxKind_e kind, bool prio) {
	if (_list.items_n >= GFX_ITEMS) return NULL;
	GfxItem_t* i = &_list.items[_list.items_n++];
	memset(i, 0, sizeof(*i));
	i->kind = (uint8_t)kind;
	i->prio = prio;
	i->glow = _glow;
	i->fixed = _fixed;
	return i;
}

void gfx_spans_begin(bool prio) {
	_spans_item = add_item(GFX_KIND_SPANS, prio);
	if (_spans_item) _spans_item->first = _list.spans_n;
}

void gfx_span(int32_t y, int32_t x0, int32_t x1, uint32_t rgba) {
	if (!_spans_item || y < 0 || y >= GFX_H) return;
	if (x0 < 0) x0 = 0;
	if (x1 > gfx_w) x1 = gfx_w;
	if (x0 >= x1) return;
	// Joined to the last if it carries straight on from it
	if (_spans_item->count) {
		GfxSpan_t* l = &_list.spans[_list.spans_n - 1];
		if (l->y == y && l->x1 == x0 && l->rgba == rgba) {
			l->x1 = (int16_t)x1;
			return;
		}
	}
	if (_list.spans_n >= GFX_SPANS) return;
	GfxSpan_t* s = &_list.spans[_list.spans_n++];
	s->y = (int16_t)y;
	s->x0 = (int16_t)x0;
	s->x1 = (int16_t)x1;
	s->rgba = rgba;
	++_spans_item->count;
}

void gfx_spans_end(void) {
	// Nothing drawn, nothing kept
	if (_spans_item && !_spans_item->count && _spans_item == &_list.items[_list.items_n - 1]) --_list.items_n;
	_spans_item = NULL;
}

void gfx_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgba, bool prio) {
	if (w <= 0 || h <= 0) return;
	gfx_spans_begin(prio);
	for (int32_t r = 0; r < h; ++r) gfx_span(y + r, x, x + w, rgba);
	gfx_spans_end();
}

void gfx_image(const GfxImage_t* image, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t flash) {
	if (!image || x >= gfx_w || y >= GFX_H || x + w <= 0 || y + h <= 0) return;
	GfxItem_t* i = add_item(GFX_KIND_IMAGE, true);
	if (!i) return;
	i->image = image;
	i->x = x;
	i->y = y;
	i->w = w;
	i->h = h;
	i->flash = flash != 0;
	i->rgba = flash;
}

void gfx_text(const uint8_t* s, uint32_t n, int32_t x, int32_t y, uint32_t scale, bool smooth, uint32_t rgba) {
	if (!n || _list.chars_n + n > GFX_CHARS) return;
	GfxItem_t* i = add_item(GFX_KIND_TEXT, false);
	if (!i) return;
	i->first = _list.chars_n;
	i->count = n;
	memcpy(&_list.chars[_list.chars_n], s, n);
	_list.chars_n += n;
	i->x = x;
	i->y = y;
	i->scale = (uint8_t)(scale ? scale : 1);
	i->smooth = smooth;
	i->rgba = rgba;
}

#define READY 256
static const GfxImage_t* _ready[READY];
static uint32_t _ready_n;

void gfx_image_ready(const GfxImage_t* image) {
	if (_ready_n < READY) _ready[_ready_n++] = image;
}

uint32_t gfx_images_ready(const GfxImage_t* const** images) {
	*images = _ready;
	return _ready_n;
}

const GfxList_t* gfx_list(void) {
	return &_list;
}

// ----------------------------------------------------------------------------
// The font

#define GLYPH_BIG 128

// Scale2x, from n by n to 2n by 2n, a byte a pixel: each pixel becomes 4,
// and a corner of the 4 takes the colour of the two pixels beside it if they
// match each other and not the other two
static void scale2x(const uint8_t* in, int32_t n, uint8_t* out) {
#define PX(x, y) ((x) < 0 || (x) >= n || (y) < 0 || (y) >= n ? 0 : in[(y) * n + (x)])
	for (int32_t y = 0; y < n; ++y) {
		for (int32_t x = 0; x < n; ++x) {
			const uint8_t e = PX(x, y), b = PX(x, y - 1), h = PX(x, y + 1), d = PX(x - 1, y), f = PX(x + 1, y);
			uint8_t e0 = e, e1 = e, e2 = e, e3 = e;
			if (b != h && d != f) {
				e0 = d == b ? d : e;
				e1 = b == f ? f : e;
				e2 = d == h ? d : e;
				e3 = h == f ? f : e;
			}
			uint8_t* o = &out[(2 * y) * 2 * n + 2 * x];
			o[0] = e0;
			o[1] = e1;
			o[2 * n] = e2;
			o[2 * n + 1] = e3;
		}
	}
#undef PX
}

void gfx_glyph(uint32_t c, uint32_t n, uint8_t* alpha) {
	if (c < TEXT_GRID8_FIRST_CHAR || c > TEXT_GRID8_LAST_CHAR) c = ' ';
	const uint8_t* g = (const uint8_t*)&font_8x8[(c - TEXT_GRID8_FIRST_CHAR) << 3];
	static uint8_t a[GLYPH_BIG * GLYPH_BIG], b[GLYPH_BIG * GLYPH_BIG];
	for (int32_t y = 0; y < 8; ++y) {
		for (int32_t x = 0; x < 8; ++x) a[y * 8 + x] = (g[y] >> (7 - x)) & 1;
	}
	if (n <= 8) {
		for (int32_t i = 0; i < 64; ++i) alpha[i] = a[i] ? 255 : 0;
		return;
	}
	// Smoothed up to 128 square, then each pixel of n the share of its
	// square of those that are on
	for (int32_t m = 8; m < GLYPH_BIG; m *= 2) {
		scale2x(a, m, b);
		memcpy(a, b, (size_t)(4 * m * m));
	}
	if (n > GLYPH_BIG) n = GLYPH_BIG;
	const int32_t f = GLYPH_BIG / (int32_t)n;
	for (int32_t y = 0; y < (int32_t)n; ++y) {
		for (int32_t x = 0; x < (int32_t)n; ++x) {
			uint32_t on = 0;
			for (int32_t v = 0; v < f; ++v) {
				for (int32_t u = 0; u < f; ++u) on += a[(y * f + v) * GLYPH_BIG + x * f + u];
			}
			alpha[y * n + x] = (uint8_t)((on * 255 + (uint32_t)(f * f) / 2) / (uint32_t)(f * f));
		}
	}
}

// ----------------------------------------------------------------------------
// The Pico renderer's calls. game_spr_add sets the row before each call.

int32_t gfx_capture_y;

void sprite_render_span(hstx_dvi_row_t* r, int32_t x0, int32_t x1, const hstx_dvi_pixel_t p, const SpriteId spriteId) {
	(void)r;
	(void)spriteId;
	gfx_span(gfx_capture_y, x0, x1, _rgb332[p]);
}

void sprite_render_spans(hstx_dvi_row_t* r, const SpriteSpan_t* spans, uint32_t n, const SpriteId spriteId) {
	(void)r;
	(void)spriteId;
	for (uint32_t i = 0; i < n; ++i) gfx_span(gfx_capture_y, spans[i].x0, spans[i].x1, _rgb332[spans[i].p]);
}

void sprite_renderer_sprite_8x8_p1(const void* d1, const void* d2, hstx_dvi_row_t* r, const int32_t x, const int32_t row, const SpriteId spriteId) {
	(void)r;
	(void)spriteId;
	const uint8_t d = ((const Tile8x8p2_t*)d1)->d[row & 7];
	const uint32_t c = _rgb332[((const hstx_dvi_pixel_t*)d2)[0]];
	for (int32_t b = 0; b < 8; ++b) {
		if (d & (0x80 >> b)) gfx_span(gfx_capture_y, x + b, x + b + 1, c);
	}
}

void hstx_dvi_sprite_init_all(void) {
	gfx_begin();
}

void hstx_dvi_sprite_wait_for_frame(void) {
	_list.w = gfx_w;
	memcpy(_list.events, _events, _events_n * sizeof(GfxEvent_t));
	_list.events_n = _events_n;
	_events_n = 0;
	host_frame_done(&_list);
	// Only handed over once, even if the list is shown again
	_list.events_n = 0;
}
