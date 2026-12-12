// See render_gpu.h.
//
// Everything is drawn as quads from one atlas texture: the pictures, put in
// the first time each is drawn; the font; and a white texel for runs of
// colour. The game is 480 pixels high and as wide as the window's shape
// makes it (gfx_w). The scene is drawn at a whole number of times that, at
// least as big as the window (or with whole-number scaling, as big as fits),
// then onto the window. First in it is the backdrop, stars and hills worked
// out for every pixel by the GPU.
//
// What glows is drawn into a second target as well, which is shrunk to half
// the game's size and blurred, then shrunk again to a quarter and blurred,
// and again to an eighth, for a near halo, a far one and a wide one. All are added to the
// scene, with the look of a CRT
// on top if wanted, into the final picture, which goes to the window.
#include "render_gpu.h"
#include <SDL3_image/SDL_image.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_TRUETYPE_TABLES_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "art.h"
#include "font_ttf.h"

#include "sprite_vert.h"
#include "sprite_frag.h"
#include "screen_vert.h"
#include "present_frag.h"
#include "down_frag.h"
#include "blur_frag.h"
#include "composite_frag.h"
#include "backdrop_frag.h"
#include "land_frag.h"

#define ATLAS 2048
// The most quads in a frame
#define QUADS 131072
#define IMAGES 1024
#define SCENE_FORMAT SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM
#define BLOOM_FORMAT SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT
// The characters of the font
// How much the bigger text glows
#define TEXT_GLOW 96
#define TEXT_FIRST 32
#define TEXT_LAST 126

typedef struct {
	float x, y, u, v;
	uint32_t col, par;
} Vertex;

typedef struct {
	const GfxImage_t* image;
	int16_t x, y;   // in the atlas
	int16_t w, h;   // there
} Placed;

typedef struct {
	int32_t x, y, w, h;
	size_t at; // in _staging
} Upload;

static SDL_GPUDevice* _dev;
static SDL_GPUGraphicsPipeline* _sprite_pipe;
static SDL_GPUGraphicsPipeline* _present_pipe;
static SDL_GPUGraphicsPipeline* _down_pipe;
static SDL_GPUGraphicsPipeline* _blur_pipe;
static SDL_GPUGraphicsPipeline* _composite_pipe;
static SDL_GPUGraphicsPipeline* _backdrop_pipe;
static SDL_GPUGraphicsPipeline* _land_pipe;
static SDL_GPUTexture* _atlas;
// The scene, what glows in it, and the final picture, all _scene_k times
// the game's size, _scene_w by 480
static SDL_GPUTexture* _scene;
static SDL_GPUTexture* _glow;
static SDL_GPUTexture* _final;
static uint32_t _scene_k, _scene_w;
// The near, far and wide halos, a half, a quarter and an eighth of the game's
// size, and a texture each to blur through
static SDL_GPUTexture* _near[2];
static SDL_GPUTexture* _far[2];
static SDL_GPUTexture* _wide[2];
static uint32_t _near_w, _far_w, _wide_w;
#define NEAR_H (GFX_H / 2)
#define FAR_H (GFX_H / 4)
#define WIDE_H (GFX_H / 8)
// The width of the list last built, and its backdrop, with the hills'
// colour going over gently to the next section's
static int32_t _built_w = GFX_W_MIN;
static GfxBackdrop_t _backdrop;
static GfxLand_t _land;
static float _hill_rgb[3];
static bool _hills_on;
static bool _whole = true;
static uint32_t _frame;
static float _glowing = 0.4f;
static bool _crt = false;
static SDL_GPUSampler* _nearest;
static SDL_GPUSampler* _linear;
static SDL_GPUBuffer* _vbuf;
static SDL_GPUBuffer* _ibuf;
static SDL_GPUTransferBuffer* _vtransfer;

static Vertex _verts[QUADS * 4];
static uint32_t _quads;

// The atlas, filled a shelf at a time
static int32_t _shelf_x, _shelf_y, _shelf_h;
static Placed _placed[IMAGES];
static uint32_t _placed_n;
static Upload _uploads[IMAGES + 256];
static uint32_t _uploads_n;
static uint32_t* _staging;
static size_t _staging_n, _staging_max;

// Where the white texel and the characters of the font are
static float _white_u, _white_v;
// Where each character is in the atlas: 8 pixels square as it is, then 16,
// 32 and 64 with soft edges, for bigger text, filtered as it is drawn
#define GLYPHS 4
static int16_t _glyph[GLYPHS][128][2];

static bool place(int32_t w, int32_t h, int32_t* x, int32_t* y) {
	if (w + 1 > ATLAS || h + 1 > ATLAS) return false;
	if (_shelf_x + w + 1 > ATLAS) {
		_shelf_x = 0;
		_shelf_y += _shelf_h;
		_shelf_h = 0;
	}
	if (_shelf_y + h + 1 > ATLAS) return false;
	*x = _shelf_x;
	*y = _shelf_y;
	_shelf_x += w + 1;
	if (h + 1 > _shelf_h) _shelf_h = h + 1;
	return true;
}

// Puts pixels in the atlas, sent to the GPU with the next frame
static bool add_pixels(const uint32_t* px, int32_t w, int32_t h, int32_t* x, int32_t* y) {
	if (_uploads_n >= sizeof(_uploads) / sizeof(_uploads[0]) || !place(w, h, x, y)) {
		fprintf(stderr, "rift-runner: the atlas is full\n");
		return false;
	}
	const size_t n = (size_t)w * h;
	if (_staging_n + n > _staging_max) {
		_staging_max = (_staging_n + n) * 2;
		_staging = realloc(_staging, _staging_max * sizeof(uint32_t));
	}
	memcpy(&_staging[_staging_n], px, n * sizeof(uint32_t));
	_uploads[_uploads_n++] = (Upload){ *x, *y, w, h, _staging_n };
	_staging_n += n;
	return true;
}

// The vector art of that name, or NULL
static const char* find_svg(const char* name, size_t* n) {
	if (!name) return NULL;
	for (int i = 0; _art[i].name; ++i) {
		if (!strcmp(_art[i].name, name)) {
			*n = _art[i].size;
			return (const char*)_art[i].svg;
		}
	}
	return NULL;
}

// The picture's vector art drawn w by h pixels into the atlas, turned and
// flipped by wrapping it all in a transform about its viewBox
static bool add_vector(const GfxImage_t* im, const char* svg, size_t n, int32_t w, int32_t h, int32_t* x, int32_t* y) {
	float vx = 0, vy = 0, vw = im->w, vh = im->h;
	const char* vb = strstr(svg, "viewBox=\"");
	if (vb) sscanf(vb + 9, "%f %f %f %f", &vx, &vy, &vw, &vh);
	const char* open = strstr(svg, "<svg");
	const char* open_end = open ? strchr(open, '>') : NULL;
	const char* close = strstr(svg, "</svg>");
	if (!open_end || !close || close < open_end) return false;
	char t[256];
	snprintf(t, sizeof(t), "<g transform=\"translate(%g %g) scale(%d %d) rotate(%g %g %g)\">",
		im->flip_x ? 2 * vx + vw : 0, im->flip_y ? 2 * vy + vh : 0, im->flip_x ? -1 : 1, im->flip_y ? -1 : 1,
		im->turn, vx + vw / 2, vy + vh / 2);
	const size_t head = (size_t)(open_end + 1 - svg), mid = (size_t)(close - open_end - 1);
	char* buf = malloc(n + sizeof(t) + 8);
	size_t at = 0;
	memcpy(buf, svg, head);
	at += head;
	memcpy(buf + at, t, strlen(t));
	at += strlen(t);
	memcpy(buf + at, open_end + 1, mid);
	at += mid;
	memcpy(buf + at, "</g>", 4);
	at += 4;
	memcpy(buf + at, close, n - (size_t)(close - svg));
	at += n - (size_t)(close - svg);
	SDL_IOStream* io = SDL_IOFromConstMem(buf, at);
	SDL_Surface* s = io ? IMG_LoadSizedSVG_IO(io, w, h) : NULL;
	if (io) SDL_CloseIO(io);
	free(buf);
	if (!s) {
		fprintf(stderr, "rift-runner: art %s: %s\n", im->name, SDL_GetError());
		return false;
	}
	SDL_Surface* c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_ABGR8888);
	SDL_DestroySurface(s);
	if (!c) return false;
	uint32_t* px = malloc((size_t)c->w * c->h * sizeof(uint32_t));
	for (int r = 0; r < c->h; ++r) memcpy(px + (size_t)r * c->w, (const uint8_t*)c->pixels + (size_t)r * c->pitch, (size_t)c->w * 4);
	const bool ok = add_pixels(px, c->w, c->h, x, y);
	free(px);
	SDL_DestroySurface(c);
	return ok;
}

// The scene's pixels to a game pixel, which the vector art is drawn for
static uint32_t _art_k = 2;
static void reset_atlas(void);
static void make_ready(void);
static uint32_t scene_k(int32_t w);

// A picture drawn w by h game pixels: from its vector art at the scene's
// resolution if it has some, else from its own pixels
static const Placed* find_image(const GfxImage_t* image, int32_t w, int32_t h) {
	for (uint32_t i = 0; i < _placed_n; ++i) {
		if (_placed[i].image == image) return &_placed[i];
	}
	if (_placed_n >= IMAGES || !image->w || !image->h) return NULL;
	int32_t x, y;
	size_t n;
	const char* svg = find_svg(image->name, &n);
	const int32_t pw = w * (int32_t)_art_k, ph = h * (int32_t)_art_k;
	if (svg && add_vector(image, svg, n, pw, ph, &x, &y)) {
		_placed[_placed_n] = (Placed){ image, (int16_t)x, (int16_t)y, (int16_t)pw, (int16_t)ph };
		return &_placed[_placed_n++];
	}
	if (!add_pixels(image->rgba, image->w, image->h, &x, &y)) return NULL;
	_placed[_placed_n] = (Placed){ image, (int16_t)x, (int16_t)y, (int16_t)image->w, (int16_t)image->h };
	return &_placed[_placed_n++];
}

// The vector font for the bigger text, DejaVu Sans Bold
static FT_Library _ft;
static FT_Face _face;
static float _cap;	// a capital's height, in font units

static void font_open(void) {
	if (FT_Init_FreeType(&_ft) || FT_New_Memory_Face(_ft, font_ttf, sizeof(font_ttf), 0, &_face)) {
		SDL_Log("The font won't open: the bigger text is the 8x8 font made smooth");
		_face = 0;
		return;
	}
	const TT_OS2* os2 = FT_Get_Sfnt_Table(_face, FT_SFNT_OS2);
	_cap = os2 && os2->sCapHeight > 0 ? os2->sCapHeight : 0.7f * _face->units_per_EM;
}

// Character c n pixels square from the vector font, as the 8x8 font has it:
// a capital 3/4 of the cell high standing on the line 13/16 down (room above
// for the soft edge and round letters' tops), the ink in the middle and
// squeezed if wider than 3/4 of the cell. False if the font hasn't got it.
static bool font_glyph(uint32_t c, int32_t n, uint8_t* alpha) {
	if (!_face) return false;
	const FT_UInt gi = FT_Get_Char_Index(_face, c);
	memset(alpha, 0, (size_t)(n * n));
	if (c == ' ') return true;
	if (!gi) return false;
	const float px = 0.75f * n * _face->units_per_EM / _cap;
	FT_Set_Char_Size(_face, 0, (FT_F26Dot6)(px * 64.0f), 72, 72);
	FT_Set_Transform(_face, 0, 0);
	if (FT_Load_Glyph(_face, gi, FT_LOAD_NO_HINTING)) return false;
	const float w = _face->glyph->metrics.width / 64.0f, most = 0.75f * n;
	FT_Matrix m = { 0x10000, 0, 0, 0x10000 };
	if (w > most) m.xx = (FT_Fixed)(65536.0f * most / w);
	FT_Set_Transform(_face, &m, 0);
	if (FT_Load_Glyph(_face, gi, FT_LOAD_NO_HINTING | FT_LOAD_RENDER)) return false;
	const FT_GlyphSlot g = _face->glyph;
	const int32_t x0 = (n - (int32_t)g->bitmap.width) / 2, y0 = (13 * n) / 16 - g->bitmap_top;
	for (int32_t y = 0; y < (int32_t)g->bitmap.rows; ++y) {
		if (y0 + y < 0 || y0 + y >= n) continue;
		for (int32_t x = 0; x < (int32_t)g->bitmap.width; ++x) {
			if (x0 + x < 0 || x0 + x >= n) continue;
			alpha[(y0 + y) * n + x0 + x] = g->bitmap.buffer[y * g->bitmap.pitch + x];
		}
	}
	return true;
}

static void make_font(void) {
	static uint32_t px[64 * 64];
	static uint8_t alpha[64 * 64];
	for (uint32_t c = TEXT_FIRST; c <= TEXT_LAST; ++c) {
		for (int32_t k = 0; k < GLYPHS; ++k) {
			const int32_t n = 8 << k;
			if (!k || !font_glyph(c, n, alpha)) gfx_glyph(c, (uint32_t)n, alpha);
			for (int32_t i = 0; i < n * n; ++i) px[i] = 0x00ffffffu | (uint32_t)alpha[i] << 24;
			int32_t ax, ay;
			if (!add_pixels(px, n, n, &ax, &ay)) return;
			_glyph[k][c][0] = (int16_t)ax;
			_glyph[k][c][1] = (int16_t)ay;
		}
	}
}

// ----------------------------------------------------------------------------
// Building the quads

static void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, uint32_t col, uint32_t par) {
	if (_quads >= QUADS) return;
	Vertex* v = &_verts[_quads++ * 4];
	v[0] = (Vertex){ x0, y0, u0, v0, col, par };
	v[1] = (Vertex){ x1, y0, u1, v0, col, par };
	v[2] = (Vertex){ x0, y1, u0, v1, col, par };
	v[3] = (Vertex){ x1, y1, u1, v1, col, par };
}

static void build_item(const GfxList_t* list, const GfxItem_t* it) {
	const float a = 1.0f / ATLAS;
	// The vertex's par: flash in x, glow in y, not shaken in z
	const uint32_t glow = ((uint32_t)it->glow << 8) | (it->fixed ? 0xff0000u : 0);
	switch (it->kind) {
		case GFX_KIND_SPANS:
			for (uint32_t i = 0; i < it->count; ++i) {
				const GfxSpan_t* s = &list->spans[it->first + i];
				quad(s->x0, s->y, s->x1, s->y + 1, _white_u, _white_v, _white_u, _white_v, s->rgba, glow);
			}
			break;
		case GFX_KIND_IMAGE: {
			const Placed* p = find_image(it->image, it->w, it->h);
			if (!p) break;
			quad(it->x, it->y, it->x + it->w, it->y + it->h,
				p->x * a, p->y * a, (p->x + p->w) * a, (p->y + p->h) * a,
				it->flash ? it->rgba : 0xffffffffu, (it->flash ? 0xff : 0) | glow);
			break;
		}
		case GFX_KIND_TEXT: {
			const int32_t size = 8 * it->scale;
			// Small text as it is. Bigger text smoothed, with soft edges,
			// from the smallest glyph at least as big as it is on the screen
			// (to 64), filtered (par.w)
			int32_t k = 0;
			if (it->scale >= 3 || (it->smooth && it->scale == 2)) {
				k = 1;
				while (k < GLYPHS - 1 && (8 << k) < size * _scene_k) ++k;
			}
			const int32_t n = 8 << k;
			// Bigger text glows a little, if it isn't set to glow already
			const uint32_t par = k ? (it->glow ? glow : glow | (TEXT_GLOW << 8)) | 0xff000000u : glow;
			for (uint32_t i = 0; i < it->count; ++i) {
				const uint32_t c = list->chars[it->first + i];
				if (c <= TEXT_FIRST || c > TEXT_LAST) continue;
				const int16_t* g = _glyph[k][c];
				const float x = (float)(it->x + (int32_t)i * size);
				quad(x, it->y, x + size, it->y + size, g[0] * a, g[1] * a, (g[0] + n) * a, (g[1] + n) * a, it->rgba, par);
			}
			break;
		}
		default:
			break;
	}
}

// ----------------------------------------------------------------------------
// Particles and shaking, from the game's events (GfxFx_e). They have their
// own random numbers, so the game's are left as they are. A particle is kept
// where it is in the world, the screen's x plus the scroll, so it goes by
// with the land.

#define PARTICLES 4096
#define PI 3.14159265f

typedef struct {
	float x, y, vx, vy;
	float size, grow;     // radius, in game pixels, and how it changes a frame
	float drag, gravity;
	uint16_t life, max;
	uint32_t c0, c1;      // its colour at the start and at the end
	uint8_t glow, ring;   // a ring, or a soft dot
	uint8_t streak;       // drawn out along the way it goes
} Particle;

static Particle _parts[PARTICLES];
static uint32_t _parts_n;
static uint32_t _rng = 0x9e3779b9u;
static float _scroll;
static float _shake, _shake_x, _shake_y;
// Where the soft dot and the ring are in the atlas
static float _dot_uv[4], _ring_uv[4];
// The particles' quads, drawn smoothly rather than as pixels
static uint32_t _parts_q0, _parts_q1;

static float rnd(float a, float b) {
	_rng ^= _rng << 13;
	_rng ^= _rng >> 17;
	_rng ^= _rng << 5;
	return a + (b - a) * (float)(_rng >> 8) / 16777216.0f;
}

static uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) {
	return gfx_rgba(r, g, b, a);
}

static Particle* spawn(float x, float y, float size, float grow, uint32_t life, uint32_t c0, uint32_t c1, uint32_t glow) {
	if (_parts_n >= PARTICLES || !life) return NULL;
	Particle* p = &_parts[_parts_n++];
	*p = (Particle){ x, y, 0, 0, size, grow, 1, 0, (uint16_t)life, (uint16_t)life, c0, c1, (uint8_t)glow, 0, 0 };
	return p;
}

// Flying out every way at between s0 and s1 pixels a frame
static void fling(Particle* p, float s0, float s1) {
	if (!p) return;
	const float a = rnd(0, 2 * PI), v = rnd(s0, s1);
	p->vx = SDL_cosf(a) * v;
	p->vy = SDL_sinf(a) * v;
}

static void explode(float x, float y, uint32_t s) {
	static const int sparks[4] = { 14, 28, 48, 90 }, embers[4] = { 4, 8, 16, 32 }, smoke[4] = { 2, 4, 7, 12 };
	static const float ring[4] = { 22, 38, 60, 96 };
	if (s > 3) s = 3;
	for (int i = 0; i < smoke[s]; ++i) {
		const float j = 4.0f + 4.0f * s;
		const uint32_t life = (uint32_t)rnd(40, 70) + 10 * s;
		Particle* p = spawn(x + rnd(-j, j), y + rnd(-j, j), rnd(5, 8) + 3 * s, 0.25f + 0.1f * s, life,
			rgba(110, 95, 90, 150), rgba(60, 55, 55, 0), 0);
		if (!p) break;
		p->vx = rnd(-0.3f, 0.3f);
		p->vy = rnd(-0.6f, -0.1f);
		p->drag = 0.98f;
		p->gravity = -0.005f;
	}
	// A flash, and a ring going out
	spawn(x, y, ring[s] * 0.5f, 0, 6, rgba(255, 255, 220, 255), rgba(255, 160, 60, 0), 255);
	Particle* r = spawn(x, y, 3, (ring[s] - 3) / 16, 16, rgba(255, 220, 160, 220), rgba(255, 120, 40, 0), 180);
	if (r) r->ring = 1;
	for (int i = 0; i < sparks[s]; ++i) {
		const float size = rnd(2.2f, 3.6f);
		const uint32_t life = (uint32_t)rnd(18, 34 + 6 * s);
		Particle* p = spawn(x, y, size, -size / life * 0.5f, life, rgba(255, 245, 200, 255), rgba(255, 90, 0, 0), 255);
		fling(p, 1.5f, 3.0f + 1.4f * s);
		if (!p) break;
		p->drag = 0.94f;
		p->gravity = 0.04f;
		p->streak = 1;
	}
	for (int i = 0; i < embers[s]; ++i) {
		Particle* p = spawn(x, y, rnd(2.2f, 3.5f), -0.01f, (uint32_t)rnd(40, 80), rgba(255, 170, 50, 255), rgba(170, 30, 0, 0), 220);
		fling(p, 0.3f, 1.2f + 0.4f * s);
		if (!p) break;
		p->drag = 0.97f;
		p->gravity = 0.03f;
	}
}

static void event(const GfxEvent_t* e) {
	const float x = e->x + _scroll, y = e->y;
	switch (e->kind) {
		case GFX_FX_EXPLODE:
			explode(x, y, e->size);
			break;
		case GFX_FX_SMOKE: {
			Particle* p = spawn(x + rnd(-1, 1), y, rnd(3, 4), 0.18f, (uint32_t)rnd(25, 40),
				rgba(170, 160, 150, 140), rgba(80, 80, 80, 0), 0);
			if (!p) break;
			p->vx = rnd(-0.2f, 0.2f);
			p->vy = rnd(0.1f, 0.3f);
			p->drag = 0.97f;
			break;
		}
		case GFX_FX_SPARKS:
			for (uint32_t i = 0; i < 6 + 6 * e->size; ++i) {
				Particle* p = spawn(x, y, 2.4f, -0.08f, (uint32_t)rnd(8, 16), rgba(255, 255, 210, 255), rgba(255, 140, 0, 0), 255);
				fling(p, 1.5f, 3.5f);
				if (!p) break;
				p->drag = 0.9f;
				p->gravity = 0.05f;
				p->streak = 1;
			}
			break;
		case GFX_FX_SHAKE: {
			static const float hard[4] = { 0, 2.5f, 5, 9 };
			const float h = hard[e->size > 3 ? 3 : e->size];
			if (h > _shake) _shake = h;
			break;
		}
		default:
			break;
	}
}

// A frame on: new particles from the events, the rest moved on, the shake
// dying down
static void step_particles(const GfxList_t* list) {
	if (list->backdrop.top < list->backdrop.bottom) _scroll = list->backdrop.scroll;
	for (uint32_t i = 0; i < list->events_n; ++i) event(&list->events[i]);
	for (uint32_t i = 0; i < _parts_n; ) {
		Particle* p = &_parts[i];
		if (--p->life == 0) {
			*p = _parts[--_parts_n];
			continue;
		}
		p->x += p->vx;
		p->y += p->vy;
		p->vx *= p->drag;
		p->vy = p->vy * p->drag + p->gravity;
		p->size = SDL_max(0.2f, p->size + p->grow);
		++i;
	}
	if (_shake > 0.05f) {
		_shake_x = rnd(-1, 1) * _shake;
		_shake_y = rnd(-1, 1) * _shake;
		_shake *= 0.86f;
	}
	else {
		_shake = _shake_x = _shake_y = 0;
	}
}

// A quad round cx, cy, drawn out ax, ay either way along its length, and
// half w across it
static void quad_along(float cx, float cy, float ax, float ay, float w, const float* uv, uint32_t col, uint32_t par) {
	if (_quads >= QUADS) return;
	const float l = SDL_sqrtf(ax * ax + ay * ay);
	const float nx = l > 0 ? -ay / l * w : 0, ny = l > 0 ? ax / l * w : w;
	Vertex* v = &_verts[_quads++ * 4];
	v[0] = (Vertex){ cx - ax + nx, cy - ay + ny, uv[0], uv[1], col, par };
	v[1] = (Vertex){ cx + ax + nx, cy + ay + ny, uv[2], uv[1], col, par };
	v[2] = (Vertex){ cx - ax - nx, cy - ay - ny, uv[0], uv[3], col, par };
	v[3] = (Vertex){ cx + ax - nx, cy + ay - ny, uv[2], uv[3], col, par };
}

static uint32_t mix_rgba(uint32_t a, uint32_t b, float t) {
	uint32_t c = 0;
	for (int i = 0; i < 32; i += 8) {
		const float x = ((a >> i) & 0xff) * (1 - t) + ((b >> i) & 0xff) * t;
		c |= (uint32_t)(x + 0.5f) << i;
	}
	return c;
}

// Smoke first, then what glows over it, kept in the play area
static void build_particles(void) {
	const bool clip = _backdrop.top < _backdrop.bottom;
	_parts_q0 = _quads;
	for (int glowing = 0; glowing < 2; ++glowing) {
		for (uint32_t i = 0; i < _parts_n; ++i) {
			const Particle* p = &_parts[i];
			if ((p->glow != 0) != glowing) continue;
			const float x = p->x - _scroll, y = p->y, r = p->size;
			if (x + r < 0 || x - r > _built_w) continue;
			if (clip && (y < _backdrop.top || y >= _backdrop.bottom)) continue;
			const float* uv = p->ring ? _ring_uv : _dot_uv;
			const uint32_t c = mix_rgba(p->c0, p->c1, 1.0f - (float)p->life / p->max);
			if (p->streak) {
				// Drawn out as far as it goes in a frame and a half, as if blurred
				const float sp = SDL_sqrtf(p->vx * p->vx + p->vy * p->vy);
				const float hl = sp * 1.5f + r;
				const float ax = sp > 0 ? p->vx / sp * hl : r, ay = sp > 0 ? p->vy / sp * hl : 0;
				quad_along(x, y, ax, ay, r * 0.7f, uv, c, (uint32_t)p->glow << 8);
			}
			else {
				quad(x - r, y - r, x + r, y + r, uv[0], uv[1], uv[2], uv[3], c, (uint32_t)p->glow << 8);
			}
		}
	}
	_parts_q1 = _quads;
}

// A soft dot and a ring, white, for particles to be tinted
static void make_particle_shapes(void) {
	static uint32_t dot[32 * 32], ring[64 * 64];
	for (int y = 0; y < 32; ++y) {
		for (int x = 0; x < 32; ++x) {
			const float r = SDL_sqrtf((x - 15.5f) * (x - 15.5f) + (y - 15.5f) * (y - 15.5f)) / 15.5f;
			// A bright middle, soft at the edge
			float a = r < 1 ? 1 - r : 0;
			a = a * a * (3 - 2 * a);
			dot[y * 32 + x] = 0x00ffffffu | ((uint32_t)(a * 255) << 24);
		}
	}
	for (int y = 0; y < 64; ++y) {
		for (int x = 0; x < 64; ++x) {
			const float r = SDL_sqrtf((x - 31.5f) * (x - 31.5f) + (y - 31.5f) * (y - 31.5f)) / 31.5f;
			const float d0 = (r - 0.85f) / 0.07f, d1 = (r - 0.75f) / 0.15f;
			float a = SDL_expf(-d0 * d0) + 0.25f * SDL_expf(-d1 * d1);
			if (r > 0.98f) a = 0;
			ring[y * 64 + x] = 0x00ffffffu | ((uint32_t)(SDL_min(a, 1.0f) * 255) << 24);
		}
	}
	int32_t x, y;
	const float t = 1.0f / ATLAS;
	if (add_pixels(dot, 32, 32, &x, &y)) {
		_dot_uv[0] = (x + 0.5f) * t; _dot_uv[1] = (y + 0.5f) * t;
		_dot_uv[2] = (x + 31.5f) * t; _dot_uv[3] = (y + 31.5f) * t;
	}
	if (add_pixels(ring, 64, 64, &x, &y)) {
		_ring_uv[0] = (x + 0.5f) * t; _ring_uv[1] = (y + 0.5f) * t;
		_ring_uv[2] = (x + 63.5f) * t; _ring_uv[3] = (y + 63.5f) * t;
	}
}

// In the order of the Pico's renderer, see gfx.h, from the back
void render_build(const GfxList_t* list) {
	_quads = 0;
	// The vector art drawn again for a new scale
	const uint32_t k = scene_k(list->w);
	if (k != _art_k) {
		_art_k = k;
		reset_atlas();
	}
	make_ready();
	_built_w = list->w;
	_backdrop = list->backdrop;
	_land = list->land;
	const uint32_t hc = list->backdrop.hills;
	if (hc >> 24) {
		for (int i = 0; i < 3; ++i) {
			const float want = ((hc >> (8 * i)) & 0xff) / 255.0f;
			_hill_rgb[i] = _hills_on ? _hill_rgb[i] + (want - _hill_rgb[i]) * 0.04f : want;
		}
	}
	_hills_on = (hc >> 24) != 0;
	step_particles(list);
	uint32_t first = list->items_n;
	for (uint32_t i = 0; i < list->items_n; ++i) {
		if (list->items[i].prio) {
			first = i;
			break;
		}
	}
	for (uint32_t i = 0; i < first; ++i) build_item(list, &list->items[i]);
	for (uint32_t i = list->items_n; i-- > 0; ) {
		if (list->items[i].prio) build_item(list, &list->items[i]);
	}
	// The particles over the sprites, under the text
	build_particles();
	for (uint32_t i = first; i < list->items_n; ++i) {
		if (!list->items[i].prio) build_item(list, &list->items[i]);
	}
}

// Every picture the game has named so far, drawn now rather than in the
// middle of play
static uint32_t _ready_done;

static void make_ready(void) {
	const GfxImage_t* const* ready;
	const uint32_t n = gfx_images_ready(&ready);
	for (uint32_t i = _ready_done; i < n; ++i) {
		if (ready[i]->draw_w && ready[i]->draw_h) find_image(ready[i], ready[i]->draw_w, ready[i]->draw_h);
	}
	_ready_done = n;
}

// The atlas from empty: a white texel, its middle used for runs of colour,
// the font and the particles' shapes; the pictures go in as they are drawn
static void reset_atlas(void) {
	_shelf_x = _shelf_y = _shelf_h = 0;
	_placed_n = 0;
	_uploads_n = 0;
	_staging_n = 0;
	static const uint32_t white[4] = { 0xffffffffu, 0xffffffffu, 0xffffffffu, 0xffffffffu };
	int32_t wx, wy;
	add_pixels(white, 2, 2, &wx, &wy);
	_white_u = (wx + 1.0f) / ATLAS;
	_white_v = (wy + 1.0f) / ATLAS;
	if (!_ft) font_open();
	make_font();
	make_particle_shapes();
	_ready_done = 0;
	make_ready();
}

// The window, in pixels, from render_view
static int _win_w = GFX_W_MIN * 2, _win_h = GFX_H * 2;

// How many of the scene's pixels to a game pixel, for a game w wide: at least
// as big as the window, to be shrunk smoothly onto it, or with whole-number
// scaling, as big as fits
static uint32_t scene_k(int32_t w) {
	const float fit = SDL_min((float)_win_w / w, (float)_win_h / GFX_H);
	uint32_t k = (uint32_t)(_whole ? SDL_floorf(fit) : SDL_ceilf(fit - 0.01f));
	if (k < 1) k = 1;
	if (k > 4) k = 4;
	return k;
}

// ----------------------------------------------------------------------------
// Setting up

static SDL_GPUShader* shader(const unsigned char* code, size_t n, SDL_GPUShaderStage stage, uint32_t samplers, uint32_t uniforms) {
	const SDL_GPUShaderCreateInfo info = {
		.code_size = n,
		.code = code,
		.entrypoint = "main",
		.format = SDL_GPU_SHADERFORMAT_SPIRV,
		.stage = stage,
		.num_samplers = samplers,
		.num_uniform_buffers = uniforms,
	};
	SDL_GPUShader* s = SDL_CreateGPUShader(_dev, &info);
	if (!s) fprintf(stderr, "rift-runner: shader: %s\n", SDL_GetError());
	return s;
}

// targets: how many colour targets, all of format
static SDL_GPUGraphicsPipeline* pipeline(SDL_GPUShader* vs, SDL_GPUShader* fs, SDL_GPUTextureFormat format, uint32_t targets, bool vertices, bool blend) {
	static const SDL_GPUVertexBufferDescription vb = { .slot = 0, .pitch = sizeof(Vertex), .input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX };
	static const SDL_GPUVertexAttribute attrs[] = {
		{ .location = 0, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 0 },
		{ .location = 1, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, .offset = 8 },
		{ .location = 2, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, .offset = 16 },
		{ .location = 3, .buffer_slot = 0, .format = SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, .offset = 20 },
	};
	SDL_GPUColorTargetDescription target[2];
	target[0] = (SDL_GPUColorTargetDescription){
		.format = format,
		.blend_state = {
			.enable_blend = blend,
			.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA,
			.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
			.color_blend_op = SDL_GPU_BLENDOP_ADD,
			.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE,
			.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
			.alpha_blend_op = SDL_GPU_BLENDOP_ADD,
		},
	};
	target[1] = target[0];
	SDL_GPUGraphicsPipelineCreateInfo info = {
		.vertex_shader = vs,
		.fragment_shader = fs,
		.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST,
		.rasterizer_state = { .fill_mode = SDL_GPU_FILLMODE_FILL, .cull_mode = SDL_GPU_CULLMODE_NONE },
		.target_info = { .color_target_descriptions = target, .num_color_targets = targets },
	};
	if (vertices) {
		info.vertex_input_state.vertex_buffer_descriptions = &vb;
		info.vertex_input_state.num_vertex_buffers = 1;
		info.vertex_input_state.vertex_attributes = attrs;
		info.vertex_input_state.num_vertex_attributes = sizeof(attrs) / sizeof(attrs[0]);
	}
	SDL_GPUGraphicsPipeline* p = SDL_CreateGPUGraphicsPipeline(_dev, &info);
	if (!p) fprintf(stderr, "rift-runner: pipeline: %s\n", SDL_GetError());
	return p;
}

static SDL_GPUTexture* texture(uint32_t w, uint32_t h, SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage) {
	const SDL_GPUTextureCreateInfo info = {
		.type = SDL_GPU_TEXTURETYPE_2D,
		.format = format,
		.usage = usage,
		.width = w,
		.height = h,
		.layer_count_or_depth = 1,
		.num_levels = 1,
	};
	return SDL_CreateGPUTexture(_dev, &info);
}

static SDL_GPUSampler* sampler(SDL_GPUFilter filter) {
	const SDL_GPUSamplerCreateInfo info = {
		.min_filter = filter,
		.mag_filter = filter,
		.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST,
		.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
		.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
		.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE,
	};
	return SDL_CreateGPUSampler(_dev, &info);
}

bool render_init(SDL_Window* window, bool vsync) {
	_dev = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, getenv("RIFT_RUNNER_GPU_DEBUG") != NULL, NULL);
	if (!_dev) {
		fprintf(stderr, "rift-runner: no GPU: %s\n", SDL_GetError());
		return false;
	}
	if (!SDL_ClaimWindowForGPUDevice(_dev, window)) {
		fprintf(stderr, "rift-runner: the GPU can't draw to the window: %s\n", SDL_GetError());
		return false;
	}
	SDL_SetGPUSwapchainParameters(_dev, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
		vsync ? SDL_GPU_PRESENTMODE_VSYNC
		: SDL_WindowSupportsGPUPresentMode(_dev, window, SDL_GPU_PRESENTMODE_IMMEDIATE) ? SDL_GPU_PRESENTMODE_IMMEDIATE
		: SDL_GPU_PRESENTMODE_VSYNC);

	SDL_GPUShader* sv = shader(sprite_vert, sizeof(sprite_vert), SDL_GPU_SHADERSTAGE_VERTEX, 0, 1);
	SDL_GPUShader* sf = shader(sprite_frag, sizeof(sprite_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0);
	SDL_GPUShader* cv = shader(screen_vert, sizeof(screen_vert), SDL_GPU_SHADERSTAGE_VERTEX, 0, 0);
	SDL_GPUShader* pf = shader(present_frag, sizeof(present_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0);
	SDL_GPUShader* df = shader(down_frag, sizeof(down_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
	SDL_GPUShader* bf = shader(blur_frag, sizeof(blur_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 1);
	SDL_GPUShader* mf = shader(composite_frag, sizeof(composite_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 4, 1);
	SDL_GPUShader* kf = shader(backdrop_frag, sizeof(backdrop_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
	SDL_GPUShader* lf = shader(land_frag, sizeof(land_frag), SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
	if (!sv || !sf || !cv || !pf || !df || !bf || !mf || !kf || !lf) return false;
	_backdrop_pipe = pipeline(cv, kf, SCENE_FORMAT, 2, false, false);
	_land_pipe = pipeline(cv, lf, SCENE_FORMAT, 2, false, true);
	SDL_ReleaseGPUShader(_dev, kf);
	SDL_ReleaseGPUShader(_dev, lf);
	_sprite_pipe = pipeline(sv, sf, SCENE_FORMAT, 2, true, true);
	_present_pipe = pipeline(cv, pf, SDL_GetGPUSwapchainTextureFormat(_dev, window), 1, false, false);
	_down_pipe = pipeline(cv, df, BLOOM_FORMAT, 1, false, false);
	_blur_pipe = pipeline(cv, bf, BLOOM_FORMAT, 1, false, false);
	_composite_pipe = pipeline(cv, mf, SCENE_FORMAT, 1, false, false);
	SDL_ReleaseGPUShader(_dev, sv);
	SDL_ReleaseGPUShader(_dev, sf);
	SDL_ReleaseGPUShader(_dev, cv);
	SDL_ReleaseGPUShader(_dev, pf);
	SDL_ReleaseGPUShader(_dev, df);
	SDL_ReleaseGPUShader(_dev, bf);
	SDL_ReleaseGPUShader(_dev, mf);
	if (!_sprite_pipe || !_present_pipe || !_down_pipe || !_blur_pipe || !_composite_pipe || !_backdrop_pipe || !_land_pipe) return false;

	_atlas = texture(ATLAS, ATLAS, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER);
	_nearest = sampler(SDL_GPU_FILTER_NEAREST);
	_linear = sampler(SDL_GPU_FILTER_LINEAR);
	const SDL_GPUBufferCreateInfo vb = { .usage = SDL_GPU_BUFFERUSAGE_VERTEX, .size = sizeof(_verts) };
	const SDL_GPUBufferCreateInfo ib = { .usage = SDL_GPU_BUFFERUSAGE_INDEX, .size = QUADS * 6 * sizeof(uint32_t) };
	const SDL_GPUTransferBufferCreateInfo vt = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = sizeof(_verts) };
	_vbuf = SDL_CreateGPUBuffer(_dev, &vb);
	_ibuf = SDL_CreateGPUBuffer(_dev, &ib);
	_vtransfer = SDL_CreateGPUTransferBuffer(_dev, &vt);
	if (!_atlas || !_nearest || !_linear || !_vbuf || !_ibuf || !_vtransfer) {
		fprintf(stderr, "rift-runner: GPU: %s\n", SDL_GetError());
		return false;
	}

	// The quads' corners, the same every frame
	const SDL_GPUTransferBufferCreateInfo it = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = ib.size };
	SDL_GPUTransferBuffer* itb = SDL_CreateGPUTransferBuffer(_dev, &it);
	uint32_t* idx = SDL_MapGPUTransferBuffer(_dev, itb, false);
	for (uint32_t q = 0; q < QUADS; ++q) {
		static const uint32_t corner[6] = { 0, 1, 2, 2, 1, 3 };
		for (uint32_t k = 0; k < 6; ++k) idx[q * 6 + k] = q * 4 + corner[k];
	}
	SDL_UnmapGPUTransferBuffer(_dev, itb);
	SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(_dev);
	SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
	const SDL_GPUTransferBufferLocation from = { .transfer_buffer = itb };
	const SDL_GPUBufferRegion to = { .buffer = _ibuf, .size = ib.size };
	SDL_UploadToGPUBuffer(copy, &from, &to, false);
	SDL_EndGPUCopyPass(copy);
	SDL_SubmitGPUCommandBuffer(cmd);
	SDL_ReleaseGPUTransferBuffer(_dev, itb);

	reset_atlas();
	return true;
}

void render_effects(float glow, bool crt) {
	_glowing = glow;
	_crt = crt;
}

void render_view(int win_w, int win_h, bool whole, int32_t* game_w) {
	_whole = whole;
	_win_w = win_w;
	_win_h = win_h;
	// Game pixels to the window's: as high as the window, or a whole number
	float s = (float)win_h / GFX_H;
	if (whole && s >= 1.0f) s = SDL_floorf(s);
	if (s <= 0.0f) s = 1.0f;
	int32_t w = (int32_t)SDL_floorf((float)win_w / s) & ~1;
	*game_w = SDL_clamp(w, GFX_W_MIN, GFX_W_MAX);
}

const char* render_driver(void) {
	return _dev ? SDL_GetGPUDeviceDriver(_dev) : "none";
}

// ----------------------------------------------------------------------------
// Drawing

static void upload(SDL_GPUCopyPass* copy) {
	if (_quads) {
		Vertex* v = SDL_MapGPUTransferBuffer(_dev, _vtransfer, true);
		memcpy(v, _verts, _quads * 4 * sizeof(Vertex));
		SDL_UnmapGPUTransferBuffer(_dev, _vtransfer);
		const SDL_GPUTransferBufferLocation from = { .transfer_buffer = _vtransfer };
		const SDL_GPUBufferRegion to = { .buffer = _vbuf, .size = _quads * 4 * sizeof(Vertex) };
		SDL_UploadToGPUBuffer(copy, &from, &to, true);
	}
	if (_uploads_n) {
		const SDL_GPUTransferBufferCreateInfo info = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = (Uint32)(_staging_n * sizeof(uint32_t)) };
		SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(_dev, &info);
		void* p = SDL_MapGPUTransferBuffer(_dev, tb, false);
		memcpy(p, _staging, _staging_n * sizeof(uint32_t));
		SDL_UnmapGPUTransferBuffer(_dev, tb);
		for (uint32_t i = 0; i < _uploads_n; ++i) {
			const Upload* u = &_uploads[i];
			const SDL_GPUTextureTransferInfo from = {
				.transfer_buffer = tb,
				.offset = (Uint32)(u->at * sizeof(uint32_t)),
				.pixels_per_row = (Uint32)u->w,
				.rows_per_layer = (Uint32)u->h,
			};
			const SDL_GPUTextureRegion to = {
				.texture = _atlas,
				.x = (Uint32)u->x, .y = (Uint32)u->y,
				.w = (Uint32)u->w, .h = (Uint32)u->h, .d = 1,
			};
			SDL_UploadToGPUTexture(copy, &from, &to, false);
		}
		SDL_ReleaseGPUTransferBuffer(_dev, tb);
		_uploads_n = 0;
		_staging_n = 0;
	}
}

// The scene a whole number of times the game's size: at least as big as the
// window, to be shrunk smoothly onto it, or with whole-number scaling, as big
// as fits
static void size_scene(SDL_Window* window) {
	(void)window;
	const uint32_t w = (uint32_t)_built_w;
	const uint32_t k = _art_k;
	if (k == _scene_k && w == _scene_w && _scene) return;
	SDL_WaitForGPUIdle(_dev);
	SDL_GPUTexture** all[] = { &_scene, &_glow, &_final, &_near[0], &_near[1], &_far[0], &_far[1], &_wide[0], &_wide[1] };
	for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); ++i) {
		if (*all[i]) SDL_ReleaseGPUTexture(_dev, *all[i]);
	}
	const SDL_GPUTextureUsageFlags target = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
	_scene = texture(w * k, GFX_H * k, SCENE_FORMAT, target);
	_glow = texture(w * k, GFX_H * k, SCENE_FORMAT, target);
	_final = texture(w * k, GFX_H * k, SCENE_FORMAT, target);
	_near_w = w / 2;
	_far_w = w / 4;
	_wide_w = w / 8;
	for (int i = 0; i < 2; ++i) {
		_near[i] = texture(_near_w, NEAR_H, BLOOM_FORMAT, target);
		_far[i] = texture(_far_w, FAR_H, BLOOM_FORMAT, target);
		_wide[i] = texture(_wide_w, WIDE_H, BLOOM_FORMAT, target);
	}
	_scene_k = k;
	_scene_w = w;
}

// The land, behind all the sprites, over the backdrop
static void draw_land(SDL_GPUCommandBuffer* cmd, SDL_GPURenderPass* pass) {
	static float u[4 * (3 + GFX_LAND_COLS * 2 + GFX_LAND_SECTIONS * 4)];
	float* a = u;
	*a++ = _land.x0; *a++ = _land.top; *a++ = _land.bottom; *a++ = (float)_scene_k;
	*a++ = _land.n; *a++ = (float)_scene_w; *a++ = _shake_x; *a++ = _shake_y;
	*a++ = (float)(_land.c0 & 0xffffff); *a++ = _land.rim; *a++ = (float)(_frame % 100000u); *a++ = 0;
	for (int i = 0; i < GFX_LAND_COLS; ++i) {
		const GfxLandCol_t* c = &_land.col[i];
		*a++ = c->fl; *a++ = c->fr; *a++ = c->cl; *a++ = c->cr;
	}
	for (int i = 0; i < GFX_LAND_COLS; ++i) {
		const GfxLandCol_t* c = &_land.col[i];
		*a++ = c->section; *a++ = c->windows; *a++ = 0; *a++ = 0;
	}
	for (int i = 0; i < GFX_LAND_SECTIONS; ++i) {
		const uint32_t* k = &_land.colours[i].rim;
		for (int j = 0; j < 4; ++j) {
			*a++ = (k[j] & 0xff) / 255.0f;
			*a++ = ((k[j] >> 8) & 0xff) / 255.0f;
			*a++ = ((k[j] >> 16) & 0xff) / 255.0f;
			*a++ = 1;
		}
	}
	SDL_BindGPUGraphicsPipeline(pass, _land_pipe);
	SDL_PushGPUFragmentUniformData(cmd, 0, u, sizeof(u));
	SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
}

// One triangle over the whole of target, drawn by pipe from textures, with
// the uniform for the fragment shader
static void post(SDL_GPUCommandBuffer* cmd, SDL_GPUGraphicsPipeline* pipe, SDL_GPUTexture* target,
	SDL_GPUTexture* const* from, uint32_t n, const void* uniform, uint32_t size) {
	const SDL_GPUColorTargetInfo t = {
		.texture = target,
		.load_op = SDL_GPU_LOADOP_DONT_CARE,
		.store_op = SDL_GPU_STOREOP_STORE,
	};
	SDL_GPURenderPass* p = SDL_BeginGPURenderPass(cmd, &t, 1, NULL);
	SDL_BindGPUGraphicsPipeline(p, pipe);
	SDL_GPUTextureSamplerBinding tex[4];
	for (uint32_t i = 0; i < n; ++i) tex[i] = (SDL_GPUTextureSamplerBinding){ .texture = from[i], .sampler = _linear };
	SDL_BindGPUFragmentSamplers(p, 0, tex, n);
	SDL_PushGPUFragmentUniformData(cmd, 0, uniform, size);
	SDL_DrawGPUPrimitives(p, 3, 1, 0, 0);
	SDL_EndGPURenderPass(p);
}

static void save_scene(SDL_GPUCommandBuffer* cmd, const char* path) {
	const uint32_t w = _scene_w * _scene_k, h = GFX_H * _scene_k;
	const SDL_GPUTransferBufferCreateInfo info = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = w * h * 4 };
	SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(_dev, &info);
	SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
	const SDL_GPUTextureRegion from = { .texture = _final, .w = w, .h = h, .d = 1 };
	const SDL_GPUTextureTransferInfo to = { .transfer_buffer = tb, .pixels_per_row = w, .rows_per_layer = h };
	SDL_DownloadFromGPUTexture(copy, &from, &to);
	SDL_EndGPUCopyPass(copy);
	SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	SDL_WaitForGPUFences(_dev, true, &fence, 1);
	SDL_ReleaseGPUFence(_dev, fence);
	void* p = SDL_MapGPUTransferBuffer(_dev, tb, false);
	SDL_Surface* s = SDL_CreateSurfaceFrom((int)w, (int)h, SDL_PIXELFORMAT_ABGR8888, p, (int)w * 4);
	if (!s || !SDL_SavePNG(s, path)) fprintf(stderr, "rift-runner: %s: %s\n", path, SDL_GetError());
	SDL_DestroySurface(s);
	SDL_UnmapGPUTransferBuffer(_dev, tb);
	SDL_ReleaseGPUTransferBuffer(_dev, tb);
}

void render_draw(SDL_Window* window, bool whole, bool present, const char* shot) {
	SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(_dev);
	if (!cmd) return;
	size_scene(window);

	SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
	upload(copy);
	SDL_EndGPUCopyPass(copy);

	const SDL_GPUColorTargetInfo scene[2] = {
		{ .texture = _scene, .clear_color = { 0, 0, 0, 1 }, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE },
		{ .texture = _glow, .clear_color = { 0, 0, 0, 1 }, .load_op = SDL_GPU_LOADOP_CLEAR, .store_op = SDL_GPU_STOREOP_STORE },
	};
	SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, scene, 2, NULL);
	if (_backdrop.top < _backdrop.bottom) {
		const float b[16] = {
			_backdrop.scroll, _backdrop.top, _backdrop.bottom, (float)_scene_k,
			(float)_scene_w, (float)_frame, _hills_on ? 1.0f : 0.0f, _shake_x,
			_hill_rgb[0], _hill_rgb[1], _hill_rgb[2], _shake_y,
			_backdrop.from, _backdrop.to, 0, 0,
		};
		SDL_BindGPUGraphicsPipeline(pass, _backdrop_pipe);
		SDL_PushGPUFragmentUniformData(cmd, 0, b, sizeof(b));
		SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
	}
	if (_land.n > 0) draw_land(cmd, pass);
	++_frame;
	if (_quads) {
		const float view[8] = { 2.0f / _scene_w, -2.0f / GFX_H, -1.0f, 1.0f, _shake_x, _shake_y, 0, 0 };
		SDL_PushGPUVertexUniformData(cmd, 0, view, sizeof(view));
		SDL_BindGPUGraphicsPipeline(pass, _sprite_pipe);
		const SDL_GPUBufferBinding vb = { .buffer = _vbuf };
		const SDL_GPUBufferBinding ib = { .buffer = _ibuf };
		const SDL_GPUTextureSamplerBinding tex = { .texture = _atlas, .sampler = _nearest };
		SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
		SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
		SDL_BindGPUFragmentSamplers(pass, 0, &tex, 1);
		// The particles smoothly, the rest as pixels
		const SDL_GPUTextureSamplerBinding smooth = { .texture = _atlas, .sampler = _linear };
		if (_parts_q0) SDL_DrawGPUIndexedPrimitives(pass, _parts_q0 * 6, 1, 0, 0, 0);
		if (_parts_q1 > _parts_q0) {
			SDL_BindGPUFragmentSamplers(pass, 0, &smooth, 1);
			SDL_DrawGPUIndexedPrimitives(pass, (_parts_q1 - _parts_q0) * 6, 1, _parts_q0 * 6, 0, 0);
			SDL_BindGPUFragmentSamplers(pass, 0, &tex, 1);
		}
		if (_quads > _parts_q1) SDL_DrawGPUIndexedPrimitives(pass, (_quads - _parts_q1) * 6, 1, _parts_q1 * 6, 0, 0);
	}
	SDL_EndGPURenderPass(pass);

	// The halos: what glows shrunk and blurred, near then far
	const float k = (float)_scene_k;
	const float down_near[4] = { 1.0f / (_scene_w * k), 1.0f / (GFX_H * k), SDL_max(0.5f, k / 2), SDL_max(0.5f, k / 2) };
	post(cmd, _down_pipe, _near[0], &_glow, 1, down_near, sizeof(down_near));
	const float blur_nh[4] = { 1.0f / _near_w, 0, 0, 0 }, blur_nv[4] = { 0, 1.0f / NEAR_H, 0, 0 };
	post(cmd, _blur_pipe, _near[1], &_near[0], 1, blur_nh, sizeof(blur_nh));
	post(cmd, _blur_pipe, _near[0], &_near[1], 1, blur_nv, sizeof(blur_nv));
	const float down_far[4] = { 1.0f / _near_w, 1.0f / NEAR_H, 0.5f, 0.5f };
	post(cmd, _down_pipe, _far[0], &_near[0], 1, down_far, sizeof(down_far));
	const float blur_fh[4] = { 1.0f / _far_w, 0, 0, 0 }, blur_fv[4] = { 0, 1.0f / FAR_H, 0, 0 };
	post(cmd, _blur_pipe, _far[1], &_far[0], 1, blur_fh, sizeof(blur_fh));
	post(cmd, _blur_pipe, _far[0], &_far[1], 1, blur_fv, sizeof(blur_fv));
	const float down_wide[4] = { 1.0f / _far_w, 1.0f / FAR_H, 0.5f, 0.5f };
	post(cmd, _down_pipe, _wide[0], &_far[0], 1, down_wide, sizeof(down_wide));
	const float blur_wh[4] = { 1.0f / _wide_w, 0, 0, 0 }, blur_wv[4] = { 0, 1.0f / WIDE_H, 0, 0 };
	post(cmd, _blur_pipe, _wide[1], &_wide[0], 1, blur_wh, sizeof(blur_wh));
	post(cmd, _blur_pipe, _wide[0], &_wide[1], 1, blur_wv, sizeof(blur_wv));
	// All together, into the final picture
	SDL_GPUTexture* parts[4] = { _scene, _near[0], _far[0], _wide[0] };
	const float composite[4] = { _glowing, _crt ? 1.0f : 0.0f, GFX_H, 0 };
	post(cmd, _composite_pipe, _final, parts, 4, composite, sizeof(composite));

	if (shot) {
		save_scene(cmd, shot);
		if (!present) return;
		cmd = SDL_AcquireGPUCommandBuffer(_dev);
		if (!cmd) return;
	}
	if (present) {
		SDL_GPUTexture* sc = NULL;
		Uint32 sw = 0, sh = 0;
		if (SDL_WaitAndAcquireGPUSwapchainTexture(cmd, window, &sc, &sw, &sh) && sc) {
			const SDL_GPUColorTargetInfo target = {
				.texture = sc,
				.clear_color = { 0, 0, 0, 1 },
				.load_op = SDL_GPU_LOADOP_CLEAR,
				.store_op = SDL_GPU_STOREOP_STORE,
			};
			// Whole numbers of the game's pixels if they fit, else as big as fits
			float s = SDL_min((float)sw / _scene_w, (float)sh / GFX_H);
			const bool exact = whole && s >= 1.0f;
			if (exact) s = SDL_floorf(s);
			const float dw = _scene_w * s, dh = GFX_H * s;
			const SDL_GPUViewport vp = { SDL_floorf((sw - dw) / 2), SDL_floorf((sh - dh) / 2), dw, dh, 0, 1 };
			SDL_GPURenderPass* p = SDL_BeginGPURenderPass(cmd, &target, 1, NULL);
			SDL_BindGPUGraphicsPipeline(p, _present_pipe);
			SDL_SetGPUViewport(p, &vp);
			const SDL_GPUTextureSamplerBinding tex = { .texture = _final, .sampler = exact ? _nearest : _linear };
			SDL_BindGPUFragmentSamplers(p, 0, &tex, 1);
			SDL_DrawGPUPrimitives(p, 3, 1, 0, 0);
			SDL_EndGPURenderPass(p);
		}
	}
	SDL_SubmitGPUCommandBuffer(cmd);
}
