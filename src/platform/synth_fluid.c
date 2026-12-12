// The FLUID driver (game_synth.h): FluidSynth playing a General MIDI
// soundfont, out through an SDL audio stream. The game sends its MIDI from
// its own thread; FluidSynth's API is safe to call from there while SDL's
// audio thread asks it for samples.
//
// The soundfont is RIFT_RUNNER_SF2 if set, else the first of the usual ones
// found in /usr/share/sounds/sf2. With none, the game is silent.
#include "game_synth.h"
#include <fluidsynth.h>
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

#define RATE 44100
#define FRAMES 256

static fluid_settings_t* _settings;
static fluid_synth_t* _synth;
static SDL_AudioStream* _stream;

static const char* const _fonts[] = {
	"/usr/share/sounds/sf2/FluidR3_GM.sf2",
	"/usr/share/sounds/sf2/default-GM.sf2",
	"/usr/share/sounds/sf2/TimGM6mb.sf2",
	"/usr/share/soundfonts/FluidR3_GM.sf2",
	"/usr/share/soundfonts/default.sf2",
};

static bool load_font(void) {
	const char* own = getenv("RIFT_RUNNER_SF2");
	if (own) {
		if (fluid_synth_sfload(_synth, own, 1) != FLUID_FAILED) return true;
		fprintf(stderr, "rift-runner: could not load soundfont %s\n", own);
	}
	for (size_t i = 0; i < sizeof(_fonts) / sizeof(_fonts[0]); ++i) {
		if (fluid_synth_sfload(_synth, _fonts[i], 1) != FLUID_FAILED) return true;
	}
	fprintf(stderr, "rift-runner: no soundfont found, set RIFT_RUNNER_SF2\n");
	return false;
}

// SDL wants more sound: as much as it asks for, made by the synth
static void SDLCALL more(void* user, SDL_AudioStream* s, int additional, int total) {
	(void)user;
	(void)total;
	float buf[FRAMES * 2];
	int frames = additional / (int)(2 * sizeof(float));
	while (frames > 0) {
		const int n = frames < FRAMES ? frames : FRAMES;
		fluid_synth_write_float(_synth, n, buf, 0, 2, buf, 1, 2);
		SDL_PutAudioStreamData(s, buf, n * 2 * (int)sizeof(float));
		frames -= n;
	}
}

// Set by the front end for a run with no sound
bool synth_fluid_silent;

static void start(void) {
	if (_synth || synth_fluid_silent) return;
	fluid_set_log_function(FLUID_WARN, NULL, NULL);
	fluid_set_log_function(FLUID_INFO, NULL, NULL);
	fluid_set_log_function(FLUID_DBG, NULL, NULL);
	_settings = new_fluid_settings();
	fluid_settings_setnum(_settings, "synth.sample-rate", RATE);
	fluid_settings_setnum(_settings, "synth.gain", 0.5);
	_synth = new_fluid_synth(_settings);
	if (!_synth || !load_font()) return;
	const SDL_AudioSpec spec = { SDL_AUDIO_F32, 2, RATE };
	_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, more, NULL);
	if (!_stream) {
		fprintf(stderr, "rift-runner: no sound: %s\n", SDL_GetError());
		return;
	}
	SDL_ResumeAudioStreamDevice(_stream);
}

static void stop(void) {
	if (_synth) fluid_synth_system_reset(_synth);
}

static void send(uint8_t status, uint8_t a, uint8_t b) {
	if (!_synth) return;
	const int c = status & 0x0f;
	switch (status & 0xf0) {
		case 0x80: fluid_synth_noteoff(_synth, c, a); break;
		case 0x90: fluid_synth_noteon(_synth, c, a, b); break;
		case 0xa0: fluid_synth_key_pressure(_synth, c, a, b); break;
		case 0xb0: fluid_synth_cc(_synth, c, a, b); break;
		case 0xc0: fluid_synth_program_change(_synth, c, a); break;
		case 0xd0: fluid_synth_channel_pressure(_synth, c, a); break;
		case 0xe0: fluid_synth_pitch_bend(_synth, c, a | (b << 7)); break;
		default: break;
	}
}

// From its F0 to its F7, which FluidSynth wants left off
static void sysex(const uint8_t* data, uint32_t n) {
	if (!_synth || n < 2) return;
	fluid_synth_sysex(_synth, (const char*)data + 1, (int)n - 2, NULL, NULL, NULL, 0);
}

const GameSynthDriver_t game_synth_fluid = { "FLUID", start, stop, send, sysex, NULL };
