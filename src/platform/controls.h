// The controls: which keys, gamepad buttons and joystick buttons press each
// of the game's input bits, changed on the settings' CONTROLS page and kept
// in controls.txt. The game's side is in host.h (host_bind_...).
//
// Gamepads are those SDL knows the layout of; any other joystick, such as an
// arcade stick or an old USB pad, is read as a joystick: its axes, hats and
// buttons by number.
#pragma once

#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

// The bindings, as saved, or the defaults
void controls_init(void);
// Opens and closes pads and joysticks as they come and go, and takes the
// next key or button for a binding when asked. Returns true if it took the
// event, which then means nothing else.
bool controls_event(const SDL_Event* e);
// The input bits held now
uint32_t controls_read(void);
void controls_quit(void);
