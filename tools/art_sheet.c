// Saves every named picture of the game on a sheet: its pixel art, then its
// vector art (assets/art) beside it if it has some, both at Z times their
// size on the screen, with a list of names and sizes. For drawing the vector
// art to match.
//
// rift-runner-art sheet.png
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <stdio.h>
#include <string.h>
#include "rr_gfx.h"
#include "art.h"

uint32_t host_buttons(void) { return 0; }
uint32_t host_time_us(void) { return 0; }
const char* host_save_path(const char* name) { return name; }
void host_frame_done(const GfxList_t* list) { (void)list; }
int main_game(void) { return 0; }

#define Z 6

static const char* find_svg(const char* name, size_t* n) {
	for (int i = 0; _art[i].name; ++i) {
		if (!strcmp(_art[i].name, name)) {
			*n = _art[i].size;
			return (const char*)_art[i].svg;
		}
	}
	return NULL;
}

int main(int argc, char** argv) {
	const char* out = argc > 1 ? argv[1] : "sheet.png";
	rr_gfx_init();
	static const RrArt_t* all[256];
	const uint32_t n = rr_art_named(all, 256);
	const int W = 2400;
	int x = 8, y = 8, row_h = 0, h = 0;
	int at[256][2];
	// Each once by name: the first with it
	bool shown[256];
	for (uint32_t i = 0; i < n; ++i) {
		shown[i] = true;
		for (uint32_t j = 0; j < i; ++j) if (!strcmp(all[i]->image.name, all[j]->image.name)) shown[i] = false;
		if (!shown[i]) continue;
		const RrArt_t* a = all[i];
		const int w = rr_art_w(a) * Z * 2 + 4, hh = rr_art_h(a) * Z;
		if (x + w + 12 > W) {
			x = 8;
			y += row_h + 12;
			row_h = 0;
		}
		at[i][0] = x;
		at[i][1] = y;
		x += w + 12;
		if (hh > row_h) row_h = hh;
		h = y + row_h + 8;
	}
	SDL_Surface* s = SDL_CreateSurface(W, h, SDL_PIXELFORMAT_ABGR8888);
	SDL_FillSurfaceRect(s, NULL, 0xff302020);
	for (uint32_t i = 0; i < n; ++i) {
		if (!shown[i]) continue;
		const RrArt_t* a = all[i];
		const int sw = rr_art_w(a) * Z, sh = rr_art_h(a) * Z, p = a->scale * Z;
		size_t len = 0;
		const char* svg = find_svg(a->image.name, &len);
		printf("%-16s %3dx%-3d on screen%s  sheet %d,%d\n", a->image.name, rr_art_w(a), rr_art_h(a), svg ? "  vector" : "", at[i][0], at[i][1]);
		const SDL_Rect back = { at[i][0], at[i][1], sw * 2 + 4, sh };
		SDL_FillSurfaceRect(s, &back, 0xff000000u);
		for (int py = 0; py < a->h; ++py) {
			for (int px = 0; px < a->w; ++px) {
				const uint32_t c = a->image.rgba[py * a->w + px];
				const SDL_Rect r = { at[i][0] + px * p, at[i][1] + py * p, p, p };
				if (c) SDL_FillSurfaceRect(s, &r, c);
			}
		}
		if (!svg) continue;
		SDL_IOStream* io = SDL_IOFromConstMem(svg, len);
		SDL_Surface* v = IMG_LoadSizedSVG_IO(io, sw, sh);
		SDL_CloseIO(io);
		if (!v) {
			printf("  %s\n", SDL_GetError());
			continue;
		}
		SDL_SetSurfaceBlendMode(v, SDL_BLENDMODE_BLEND);
		const SDL_Rect to = { at[i][0] + sw + 4, at[i][1], sw, sh };
		SDL_BlitSurface(v, NULL, s, &to);
		SDL_DestroySurface(v);
	}
	SDL_SavePNG(s, out);
	SDL_DestroySurface(s);
	return 0;
}
