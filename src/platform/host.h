// Between the game and a front end: the window (main.c) or the test runner
// (tools/headless.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "gfx.h"

// A frame is done, its draw list ready. Called from the game's thread, which
// it holds up until the next frame is due. The list stays as it is until
// this returns.
void host_frame_done(const GfxList_t* list);

// The buttons held, the game's input bits (rr_input.h)
uint32_t host_buttons(void);

// A count of microseconds, the same each time in a scenario
uint32_t host_time_us(void);

// Where a file of the game's own is kept, made with name on the end
const char* host_save_path(const char* name);

// The controls, for the settings' CONTROLS page. Each of the game's input
// bits, its actions, has keys in column 0 and pad or joystick buttons in
// column 1.
#define HOST_ACTIONS 8
// Whether the controls can be changed: not in the test runner
bool host_controls(void);
// In a menu the keyboard is the menu's: arrows move, Enter or space is fire,
// Backspace or Delete is bomb, Escape or P is start, whatever the bindings.
// So the menus can always be worked, however the keys are bound.
void host_menu(bool on);
// What a column of an action is bound to, as text, at most n - 1 characters
void host_bind_text(uint32_t action, uint32_t column, char* s, uint32_t n);
// The next key, or pad or joystick button, stick or hat, is added to the
// column, taken from any other action it was bound to; Escape cancels
void host_bind_capture(uint32_t action, uint32_t column);
bool host_bind_capturing(void);
void host_bind_cancel(void);
void host_bind_clear(uint32_t action, uint32_t column);
void host_bind_defaults(void);

// The game's main, renamed when built
int main_game(void);
