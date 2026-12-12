// Draws the frame's draw list (gfx.h) with the SDL3 GPU API, on Vulkan.
#pragma once

#include <SDL3/SDL.h>
#include "gfx.h"

// After the window is made. false, with the reason printed, if there is no GPU.
bool render_init(SDL_Window* window, bool vsync);

// Turns a draw list into what the GPU draws. The list is only read here, so
// the game can go on once this returns.
void render_build(const GfxList_t* list);

// Draws what was last built: the scene, saved as a PNG if shot is not NULL,
// then to the window if present. whole: scaled by whole numbers only.
void render_draw(SDL_Window* window, bool whole, bool present, const char* shot);

// The game's width for a window of that many pixels, with whole-number
// scaling or not
void render_view(int win_w, int win_h, bool whole, int32_t* game_w);

// glow: how strong the halos round what glows are, 0 for none, 1 full;
// crt: scanlines, as on an old monitor
void render_effects(float glow, bool crt);

// The GPU driver in use, e.g. "vulkan"
const char* render_driver(void);
