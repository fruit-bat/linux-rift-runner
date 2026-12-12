// Rift Runner on the PC, in an SDL3 window, drawn with the GPU.
//
// Two threads: this one has the window, the keys, the pad and the GPU; the
// game runs in the other (main_game). Each frame the game makes a draw list
// (gfx.h) and hands it over in host_frame_done, waiting there until this
// thread has turned it into quads and lets it go on. That keeps the game to
// 60 frames a second: on a 60 Hz display, once each time the screen is shown;
// on any other, by the clock.
//
// rift-runner [-f] [--novsync] [--scale n] [--crt] [--glow n]
// rift-runner --scenario mode [--frames n] [--shots f1,f2,...] [--out dir] [--size wxh]
//
// The game is as wide as the window's shape makes it, 480 high, so it fills
// the screen however wide it is. The width changes between frames, while the
// game waits.
//
// A scenario (tools/scenario.c) presses the buttons, with no window shown
// and no sound, as fast as it goes, saving the frames listed as PNGs.
//
// RIFT_RUNNER_FPS=1 prints the game's frames a second, every 5 seconds.
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <stdint.h>
#include "host.h"
#include "render_gpu.h"
#include "controls.h"
#include "scenario.h"

#define FRAME_NS (1000000000ull / 60)

#define BIT_F 16
#define BIT_START 64

extern bool synth_fluid_silent;

static SDL_Mutex* _lock;
static SDL_Condition* _cond;
static const GfxList_t* _list;
static uint32_t _list_frame;
static bool _ready, _go;
static SDL_AtomicInt _buttons;

// A scenario run
const char* host_mode = NULL;
static uint32_t _frames;
static const char* _out = "frames";

void host_frame_done(const GfxList_t* list) {
	if (host_mode) host_frame(_frames, list->items_n);
	SDL_LockMutex(_lock);
	_list = list;
	_list_frame = _frames;
	_ready = true;
	SDL_BroadcastCondition(_cond);
	while (!_go) SDL_WaitCondition(_cond, _lock);
	_go = false;
	++_frames;
	SDL_UnlockMutex(_lock);
}

uint32_t host_buttons(void) {
	if (host_mode) return host_input(_frames);
	return (uint32_t)SDL_GetAtomicInt(&_buttons);
}

uint32_t host_time_us(void) {
	// Always the same in a scenario, so a run is the same each time
	return host_mode ? 12345 : (uint32_t)(SDL_GetTicksNS() / 1000);
}

static void make_dirs(char* dir) {
	for (char* p = dir + 1; *p; ++p) {
		if (*p == '/') {
			*p = 0;
			mkdir(dir, 0755);
			*p = '/';
		}
	}
	mkdir(dir, 0755);
}

const char* host_save_path(const char* name) {
	static char dir[1024];
	static char path[1200];
	if (!dir[0]) {
		const char* xdg = getenv("XDG_DATA_HOME");
		const char* home = getenv("HOME");
		if (host_mode) snprintf(dir, sizeof(dir), "%s", _out);
		else if (xdg && xdg[0]) snprintf(dir, sizeof(dir), "%s/rift-runner", xdg);
		else if (home) snprintf(dir, sizeof(dir), "%s/.local/share/rift-runner", home);
		else snprintf(dir, sizeof(dir), ".");
		make_dirs(dir);
	}
	snprintf(path, sizeof(path), "%s/%s", dir, name);
	return path;
}

static int SDLCALL game_thread(void* a) {
	(void)a;
	main_game();
	return 0;
}

// Whether a frame is in the list of those to save, as "430,470,1530"
static bool wanted(const char* list, uint32_t n) {
	if (!list) return false;
	for (const char* s = list; *s; ) {
		char* end;
		const unsigned long f = strtoul(s, &end, 10);
		if (end == s) break;
		if (f == n) return true;
		s = *end ? end + 1 : end;
	}
	return false;
}

static void usage(void) {
	printf("rift-runner [-f] [--novsync] [--scale n] [--crt] [--glow n] [--noglow] [--version]\n"
		"rift-runner --scenario mode [--frames n] [--shots f1,f2,...] [--out dir] [--size wxh]\n"
		"  -f              start full screen (F11 changes it)\n"
		"  --novsync       keep time by the clock, not the display\n"
		"  --scale n       the window n times 640x480\n"
		"  --crt           the look of an old monitor (F8 changes it)\n"
		"  --glow n        how strong the halos round shots and explosions are,\n"
		"                  0 for none to 1 for the most (0.4); [ and ] change it,\n"
		"                  F9 turns it off and on\n"
		"  --noglow        start with no glow\n"
		"  --version       print the version\n"
		"  --scenario mode a scenario presses the buttons (see tools/scenario.c),\n"
		"                  for n frames (3000), saving those listed as PNGs in dir,\n"
		"                  as if in a window w by h pixels (1280x960)\n"
		"Keys: arrows/WASD move, Z/space fire (hold to charge), M bomb,\n"
		"      C/shift take the power up, Enter/Esc/P settings and pause,\n"
		"      all of which can be changed on the settings' CONTROLS page;\n"
		"      F8 scanlines, F9 glow, [ ] glow weaker, stronger,\n"
		"      F10 whole-number pixels (sharp, maybe with borders) or filling\n"
		"      the window (the start), F11 full screen,\n"
		"      Ctrl+Q quit\n");
}

int main(int argc, char** argv) {
	// A line at a time, even into a pipe
	setvbuf(stdout, NULL, _IOLBF, 0);
	bool full = false, vsync = true, glow = true, crt = false;
	float strength = 0.4f;
	int scale = 0, size_w = 0, size_h = 0;
	uint32_t max_frames = 3000;
	const char* shots = NULL;
	for (int i = 1; i < argc; ++i) {
		if (!strcmp(argv[i], "-f") || !strcmp(argv[i], "--fullscreen")) full = true;
		else if (!strcmp(argv[i], "--novsync")) vsync = false;
		else if (!strcmp(argv[i], "--crt")) crt = true;
		else if (!strcmp(argv[i], "--noglow")) glow = false;
		else if (!strcmp(argv[i], "--glow") && i + 1 < argc) {
			const float g = (float)atof(argv[++i]);
			strength = SDL_clamp(g, 0.0f, 4.0f);
		}
		else if (!strcmp(argv[i], "--scale") && i + 1 < argc) scale = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--scenario") && i + 1 < argc) host_mode = argv[++i];
		else if (!strcmp(argv[i], "--frames") && i + 1 < argc) max_frames = (uint32_t)atoi(argv[++i]);
		else if (!strcmp(argv[i], "--shots") && i + 1 < argc) shots = argv[++i];
		else if (!strcmp(argv[i], "--out") && i + 1 < argc) _out = argv[++i];
		else if (!strcmp(argv[i], "--version")) {
			printf("rift-runner %s\n", RR_VERSION_TEXT);
			return 0;
		}
		else if (!strcmp(argv[i], "--size") && i + 1 < argc && sscanf(argv[++i], "%dx%d", &size_w, &size_h) == 2) {}
		else {
			usage();
			return strcmp(argv[i], "-h") && strcmp(argv[i], "--help") ? 1 : 0;
		}
	}
	if (host_mode) {
		synth_fluid_silent = true;
		if (scale <= 0) scale = 2;
		full = false;
		// A fresh high score table each run, so runs match
		remove(host_save_path("hiscores.txt"));
	}

	SDL_SetAppMetadata("Rift Runner", RR_VERSION_TEXT, "uk.fruit-bat.rift-runner");
	if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK)) {
		fprintf(stderr, "rift-runner: %s\n", SDL_GetError());
		return 1;
	}
	controls_init();

	// As big as fits on the screen, a whole number of times the game's size
	if (scale <= 0) {
		SDL_Rect area;
		scale = 1;
		if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &area)) {
			while (GFX_W_MIN * (scale + 1) <= area.w - 64 && GFX_H * (scale + 1) <= area.h - 96) ++scale;
		}
	}
	if (size_w <= 0 || size_h <= 0) {
		size_w = GFX_W_MIN * scale;
		size_h = GFX_H * scale;
	}
	SDL_Window* window = SDL_CreateWindow("Rift Runner", size_w, size_h,
		(host_mode ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE) | (full ? SDL_WINDOW_FULLSCREEN : 0));
	if (!window) {
		fprintf(stderr, "rift-runner: %s\n", SDL_GetError());
		return 1;
	}
	if (!render_init(window, vsync)) return 1;
	render_effects(glow ? strength : 0.0f, crt);
	SDL_HideCursor();

	// Locked to the display if it shows 60 frames a second, near enough
	bool locked = false;
	if (!host_mode) {
		const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
		locked = vsync && mode && mode->refresh_rate > 59.0f && mode->refresh_rate < 61.0f;
		printf("rift-runner: GPU on %s, display %.2f Hz, %s\n", render_driver(),
			mode ? mode->refresh_rate : 0.0f, locked ? "locked to it" : "timed by the clock");
	}

	// The game's width, from the window's shape, before the game starts
	bool whole = false;
	int pw = size_w, ph = size_h;
	SDL_GetWindowSizeInPixels(window, &pw, &ph);
	render_view(pw, ph, whole, &gfx_w);

	_lock = SDL_CreateMutex();
	_cond = SDL_CreateCondition();
	SDL_DetachThread(SDL_CreateThread(game_thread, "game", NULL));

	uint64_t due = SDL_GetTicksNS();
	const bool fps = getenv("RIFT_RUNNER_FPS") != NULL;
	uint64_t fps_from = due;
	uint32_t fps_frames = 0;
	bool running = true;
	while (running) {
		SDL_Event e;
		while (SDL_PollEvent(&e)) {
			if (controls_event(&e)) continue;
			switch (e.type) {
				case SDL_EVENT_QUIT:
					running = false;
					break;
				case SDL_EVENT_KEY_DOWN:
					if (e.key.repeat) break;
					if (e.key.scancode == SDL_SCANCODE_F11 || (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & SDL_KMOD_ALT))) {
						full = !full;
						SDL_SetWindowFullscreen(window, full);
					}
					else if (e.key.scancode == SDL_SCANCODE_F10) {
						whole = !whole;
					}
					else if (e.key.scancode == SDL_SCANCODE_F9) {
						glow = !glow;
						render_effects(glow ? strength : 0.0f, crt);
					}
					else if (e.key.scancode == SDL_SCANCODE_F8) {
						crt = !crt;
						render_effects(glow ? strength : 0.0f, crt);
					}
					else if (e.key.scancode == SDL_SCANCODE_LEFTBRACKET || e.key.scancode == SDL_SCANCODE_RIGHTBRACKET) {
						const float step = e.key.scancode == SDL_SCANCODE_RIGHTBRACKET ? 0.05f : -0.05f;
						strength = SDL_clamp(SDL_roundf((strength + step) * 20.0f) / 20.0f, 0.0f, 4.0f);
						glow = true;
						render_effects(strength, crt);
						printf("rift-runner: --glow %.2f\n", strength);
					}
					else if (e.key.scancode == SDL_SCANCODE_Q && (e.key.mod & SDL_KMOD_CTRL)) {
						running = false;
					}
					break;
				default:
					break;
			}
		}
		// Alt+Enter is for the screen, not the game
		uint32_t b = controls_read();
		if (SDL_GetModState() & SDL_KMOD_ALT) b &= ~(BIT_START | BIT_F);
		SDL_SetAtomicInt(&_buttons, (int)b);

		// A frame from the game, when it's time for one
		bool got = false;
		uint32_t frame = 0;
		const uint64_t now = SDL_GetTicksNS();
		if (host_mode || locked || now >= due) {
			if (!locked && !host_mode) {
				due += FRAME_NS;
				// Too far behind, after a pause or a drag, and it starts again from now
				if (now > due + 4 * FRAME_NS) due = now + FRAME_NS;
			}
			SDL_LockMutex(_lock);
			while (!_ready && running) {
				if (!SDL_WaitConditionTimeout(_cond, _lock, 100)) break;
			}
			if (_ready) {
				// The game waits, so its width can change now
				int32_t w = gfx_w;
				SDL_GetWindowSizeInPixels(window, &pw, &ph);
				render_view(pw, ph, whole, &w);
				render_build(_list);
				gfx_w = w;
				frame = _list_frame;
				got = true;
				_ready = false;
				_go = true;
				SDL_BroadcastCondition(_cond);
			}
			SDL_UnlockMutex(_lock);
		}

		if (host_mode) {
			if (got && wanted(shots, frame)) {
				char path[512];
				snprintf(path, sizeof(path), "%s/%s_%05u.png", _out, host_mode, frame);
				render_draw(window, true, false, path);
			}
			if (got && frame + 1 >= max_frames) running = false;
			continue;
		}

		render_draw(window, whole, true, NULL);
		if (got) ++fps_frames;
		if (fps && SDL_GetTicksNS() - fps_from >= 5000000000ull) {
			const uint64_t t = SDL_GetTicksNS();
			printf("rift-runner: %.2f frames a second\n", fps_frames * 1e9 / (double)(t - fps_from));
			fps_from = t;
			fps_frames = 0;
		}
		if (!vsync) {
			const uint64_t t = SDL_GetTicksNS();
			if (due > t) SDL_DelayPrecise(due - t);
		}
	}

	// The game is left waiting for its next frame, which never comes
	if (host_mode) printf("frames %u\n", max_frames);
	controls_quit();
	SDL_Quit();
	exit(0);
}
