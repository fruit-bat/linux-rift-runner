// See controls.h and host.h.
#include "controls.h"
#include "host.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define KEYS 3
#define PADS 6
#define DEVICES 4
// How far a stick goes before it counts, out of 32767, and before it is
// taken as a binding
#define DEAD 12000
#define TAKE 26000

typedef enum {
	B_NONE = 0,
	B_KEY,        // code a scancode
	B_PAD_BUTTON, // code an SDL_GamepadButton
	B_PAD_AXIS,   // code an SDL_GamepadAxis, dir which way
	B_JOY_BUTTON, // code the button's number
	B_JOY_AXIS,   // code the axis' number, dir which way
	B_JOY_HAT,    // code the hat's number, dir its SDL_HAT_ bit
} BindKind_e;

typedef struct {
	uint8_t kind;
	int8_t dir;
	uint16_t code;
} Bind_t;

typedef struct {
	Bind_t keys[KEYS];
	Bind_t pads[PADS];
} Action_t;

#define K(s) { B_KEY, 0, SDL_SCANCODE_##s }
#define PB(b) { B_PAD_BUTTON, 0, SDL_GAMEPAD_BUTTON_##b }
#define PA(a, d) { B_PAD_AXIS, d, SDL_GAMEPAD_AXIS_##a }
#define JB(n) { B_JOY_BUTTON, 0, n }
#define JA(n, d) { B_JOY_AXIS, d, n }
#define JH(b) { B_JOY_HAT, SDL_HAT_##b, 0 }

// Left, right, up, down, fire, bomb, start and power, as the game's bits
static const char* const _names[HOST_ACTIONS] = { "left", "right", "up", "down", "fire", "bomb", "start", "power" };

static const Action_t _defaults[HOST_ACTIONS] = {
	{ { K(LEFT), K(A) }, { PB(DPAD_LEFT), PA(LEFTX, -1), JH(LEFT), JA(0, -1) } },
	{ { K(RIGHT), K(D) }, { PB(DPAD_RIGHT), PA(LEFTX, 1), JH(RIGHT), JA(0, 1) } },
	{ { K(UP), K(W) }, { PB(DPAD_UP), PA(LEFTY, -1), JH(UP), JA(1, -1) } },
	{ { K(DOWN), K(S) }, { PB(DPAD_DOWN), PA(LEFTY, 1), JH(DOWN), JA(1, 1) } },
	{ { K(Z), K(SPACE) }, { PB(SOUTH), JB(0) } },
	{ { K(M) }, { PB(EAST), PB(WEST), JB(1) } },
	{ { K(RETURN), K(ESCAPE), K(P) }, { PB(START), JB(9) } },
	{ { K(C), K(LSHIFT), K(RSHIFT) }, { PB(BACK), PB(LEFT_SHOULDER), PB(RIGHT_SHOULDER), PB(NORTH), JB(2), JB(3) } },
};

static Action_t _actions[HOST_ACTIONS];
static SDL_Mutex* _lock;
static SDL_AtomicInt _menu;
// The action and column being bound, + 1, or 0
static SDL_AtomicInt _capture;

static SDL_Gamepad* _pads[DEVICES];
// Joysticks SDL doesn't know as gamepads
static SDL_Joystick* _joys[DEVICES];

// --- Saving

static const char* path(void) {
	return host_save_path("controls.txt");
}

static void save(void) {
	FILE* f = fopen(path(), "w");
	if (!f) return;
	fprintf(f, "# Rift Runner's controls, changed on the settings' CONTROLS page\n");
	for (uint32_t a = 0; a < HOST_ACTIONS; ++a) {
		const Action_t* x = &_actions[a];
		for (uint32_t i = 0; i < KEYS + PADS; ++i) {
			const Bind_t* b = i < KEYS ? &x->keys[i] : &x->pads[i - KEYS];
			const char* d = b->dir < 0 ? "-" : "+";
			switch (b->kind) {
				case B_KEY: fprintf(f, "%s key %s\n", _names[a], SDL_GetScancodeName(b->code)); break;
				case B_PAD_BUTTON: fprintf(f, "%s pad %s\n", _names[a], SDL_GetGamepadStringForButton(b->code)); break;
				case B_PAD_AXIS: fprintf(f, "%s padaxis %s %s\n", _names[a], d, SDL_GetGamepadStringForAxis(b->code)); break;
				case B_JOY_BUTTON: fprintf(f, "%s joy %u\n", _names[a], b->code); break;
				case B_JOY_AXIS: fprintf(f, "%s joyaxis %s %u\n", _names[a], d, b->code); break;
				case B_JOY_HAT: fprintf(f, "%s hat %d %u\n", _names[a], b->dir, b->code); break;
				default: break;
			}
		}
	}
	fclose(f);
}

static void add_to(Bind_t* list, uint32_t n, Bind_t b) {
	for (uint32_t i = 0; i < n; ++i) {
		if (list[i].kind == B_NONE) {
			list[i] = b;
			return;
		}
	}
}

// Returns false if there was no file
static bool load(void) {
	FILE* f = fopen(path(), "r");
	if (!f) return false;
	memset(_actions, 0, sizeof(_actions));
	char line[256];
	while (fgets(line, sizeof(line), f)) {
		line[strcspn(line, "\r\n")] = 0;
		char name[16], kind[16];
		int used = 0;
		if (line[0] == '#' || sscanf(line, "%15s %15s %n", name, kind, &used) < 2) continue;
		const char* rest = line + used;
		uint32_t a = 0;
		while (a < HOST_ACTIONS && strcmp(name, _names[a])) ++a;
		if (a == HOST_ACTIONS) continue;
		Bind_t b = { B_NONE, 0, 0 };
		char sign = '+';
		char word[64];
		int n = 0, h = 0;
		if (!strcmp(kind, "key")) {
			const SDL_Scancode c = SDL_GetScancodeFromName(rest);
			if (c != SDL_SCANCODE_UNKNOWN) b = (Bind_t){ B_KEY, 0, (uint16_t)c };
		}
		else if (!strcmp(kind, "pad")) {
			const SDL_GamepadButton c = SDL_GetGamepadButtonFromString(rest);
			if (c != SDL_GAMEPAD_BUTTON_INVALID) b = (Bind_t){ B_PAD_BUTTON, 0, (uint16_t)c };
		}
		else if (!strcmp(kind, "padaxis") && sscanf(rest, "%c %63s", &sign, word) == 2) {
			const SDL_GamepadAxis c = SDL_GetGamepadAxisFromString(word);
			if (c != SDL_GAMEPAD_AXIS_INVALID) b = (Bind_t){ B_PAD_AXIS, sign == '-' ? -1 : 1, (uint16_t)c };
		}
		else if (!strcmp(kind, "joy") && sscanf(rest, "%d", &n) == 1 && n >= 0) {
			b = (Bind_t){ B_JOY_BUTTON, 0, (uint16_t)n };
		}
		else if (!strcmp(kind, "joyaxis") && sscanf(rest, "%c %d", &sign, &n) == 2 && n >= 0) {
			b = (Bind_t){ B_JOY_AXIS, sign == '-' ? -1 : 1, (uint16_t)n };
		}
		else if (!strcmp(kind, "hat") && sscanf(rest, "%d %d", &h, &n) == 2 && n >= 0) {
			b = (Bind_t){ B_JOY_HAT, (int8_t)h, (uint16_t)n };
		}
		if (b.kind == B_KEY) add_to(_actions[a].keys, KEYS, b);
		else if (b.kind != B_NONE) add_to(_actions[a].pads, PADS, b);
	}
	fclose(f);
	return true;
}

void controls_init(void) {
	_lock = SDL_CreateMutex();
	if (!load()) memcpy(_actions, _defaults, sizeof(_actions));
}

void controls_quit(void) {
	for (uint32_t i = 0; i < DEVICES; ++i) {
		if (_pads[i]) SDL_CloseGamepad(_pads[i]);
		if (_joys[i]) SDL_CloseJoystick(_joys[i]);
		_pads[i] = NULL;
		_joys[i] = NULL;
	}
}

// --- Reading

static bool axis_on(int16_t v, int8_t dir) {
	return dir < 0 ? v < -DEAD : v > DEAD;
}

static bool held(const Bind_t* b, const bool* keys, bool menu) {
	switch (b->kind) {
		case B_KEY:
			return !menu && keys[b->code];
		case B_PAD_BUTTON:
		case B_PAD_AXIS:
			for (uint32_t i = 0; i < DEVICES; ++i) {
				if (!_pads[i]) continue;
				if (b->kind == B_PAD_BUTTON && SDL_GetGamepadButton(_pads[i], (SDL_GamepadButton)b->code)) return true;
				if (b->kind == B_PAD_AXIS && axis_on(SDL_GetGamepadAxis(_pads[i], (SDL_GamepadAxis)b->code), b->dir)) return true;
			}
			return false;
		case B_JOY_BUTTON:
		case B_JOY_AXIS:
		case B_JOY_HAT:
			for (uint32_t i = 0; i < DEVICES; ++i) {
				SDL_Joystick* j = _joys[i];
				if (!j) continue;
				if (b->kind == B_JOY_BUTTON && b->code < SDL_GetNumJoystickButtons(j) && SDL_GetJoystickButton(j, b->code)) return true;
				if (b->kind == B_JOY_AXIS && b->code < SDL_GetNumJoystickAxes(j) && axis_on(SDL_GetJoystickAxis(j, b->code), b->dir)) return true;
				if (b->kind == B_JOY_HAT && b->code < SDL_GetNumJoystickHats(j) && (SDL_GetJoystickHat(j, b->code) & b->dir)) return true;
			}
			return false;
		default:
			return false;
	}
}

uint32_t controls_read(void) {
	// Nothing while waiting for a binding, so what is pressed for it does
	// nothing else
	if (SDL_GetAtomicInt(&_capture)) return 0;
	const bool* k = SDL_GetKeyboardState(NULL);
	const bool menu = SDL_GetAtomicInt(&_menu) != 0;
	uint32_t bits = 0;
	SDL_LockMutex(_lock);
	for (uint32_t a = 0; a < HOST_ACTIONS; ++a) {
		const Action_t* x = &_actions[a];
		for (uint32_t i = 0; i < KEYS + PADS; ++i) {
			if (held(i < KEYS ? &x->keys[i] : &x->pads[i - KEYS], k, menu)) {
				bits |= 1u << a;
				break;
			}
		}
	}
	SDL_UnlockMutex(_lock);
	// The menu's keys, as the game's bits (rr_input.h)
	if (menu) {
		if (k[SDL_SCANCODE_LEFT]) bits |= 1;
		if (k[SDL_SCANCODE_RIGHT]) bits |= 2;
		if (k[SDL_SCANCODE_UP]) bits |= 4;
		if (k[SDL_SCANCODE_DOWN]) bits |= 8;
		if (k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_SPACE]) bits |= 16;
		if (k[SDL_SCANCODE_BACKSPACE] || k[SDL_SCANCODE_DELETE]) bits |= 32;
		if (k[SDL_SCANCODE_ESCAPE] || k[SDL_SCANCODE_P]) bits |= 64;
	}
	return bits;
}

// --- Binding

static bool same(const Bind_t* a, const Bind_t* b) {
	return a->kind == b->kind && a->dir == b->dir && a->code == b->code;
}

static void remove_from(Bind_t* list, uint32_t n, const Bind_t* b) {
	uint32_t o = 0;
	for (uint32_t i = 0; i < n; ++i) {
		if (!same(&list[i], b)) list[o++] = list[i];
	}
	while (o < n) list[o++] = (Bind_t){ B_NONE, 0, 0 };
}

// Put first in the action's column, and taken from everywhere else
static void bind(uint32_t action, uint32_t column, Bind_t b) {
	SDL_LockMutex(_lock);
	for (uint32_t a = 0; a < HOST_ACTIONS; ++a) {
		remove_from(_actions[a].keys, KEYS, &b);
		remove_from(_actions[a].pads, PADS, &b);
	}
	Bind_t* list = column ? _actions[action].pads : _actions[action].keys;
	const uint32_t n = column ? PADS : KEYS;
	for (uint32_t i = n - 1; i > 0; --i) list[i] = list[i - 1];
	list[0] = b;
	save();
	SDL_UnlockMutex(_lock);
}

static bool is_joystick(SDL_JoystickID id) {
	for (uint32_t i = 0; i < DEVICES; ++i) {
		if (_joys[i] && SDL_GetJoystickID(_joys[i]) == id) return true;
	}
	return false;
}

bool controls_event(const SDL_Event* e) {
	switch (e->type) {
		case SDL_EVENT_GAMEPAD_ADDED:
			for (uint32_t i = 0; i < DEVICES; ++i) {
				if (!_pads[i]) {
					_pads[i] = SDL_OpenGamepad(e->gdevice.which);
					if (_pads[i]) printf("rift-runner: gamepad %s\n", SDL_GetGamepadName(_pads[i]));
					break;
				}
			}
			return false;
		case SDL_EVENT_GAMEPAD_REMOVED:
			for (uint32_t i = 0; i < DEVICES; ++i) {
				if (_pads[i] && SDL_GetGamepadID(_pads[i]) == e->gdevice.which) {
					SDL_CloseGamepad(_pads[i]);
					_pads[i] = NULL;
				}
			}
			return false;
		case SDL_EVENT_JOYSTICK_ADDED:
			// Gamepads come as joysticks too, but are read as gamepads
			if (SDL_IsGamepad(e->jdevice.which)) return false;
			for (uint32_t i = 0; i < DEVICES; ++i) {
				if (!_joys[i]) {
					_joys[i] = SDL_OpenJoystick(e->jdevice.which);
					if (_joys[i]) {
						printf("rift-runner: joystick %s, %d axes, %d hats, %d buttons\n", SDL_GetJoystickName(_joys[i]),
							SDL_GetNumJoystickAxes(_joys[i]), SDL_GetNumJoystickHats(_joys[i]), SDL_GetNumJoystickButtons(_joys[i]));
					}
					break;
				}
			}
			return false;
		case SDL_EVENT_JOYSTICK_REMOVED:
			for (uint32_t i = 0; i < DEVICES; ++i) {
				if (_joys[i] && SDL_GetJoystickID(_joys[i]) == e->jdevice.which) {
					SDL_CloseJoystick(_joys[i]);
					_joys[i] = NULL;
				}
			}
			return false;
		default:
			break;
	}

	const int c = SDL_GetAtomicInt(&_capture);
	if (!c) return false;
	const uint32_t action = (uint32_t)(c - 1) >> 1, column = (uint32_t)(c - 1) & 1;
	Bind_t b = { B_NONE, 0, 0 };
	switch (e->type) {
		case SDL_EVENT_KEY_DOWN:
			if (e->key.repeat) return true;
			if (e->key.scancode == SDL_SCANCODE_ESCAPE) {
				SDL_SetAtomicInt(&_capture, 0);
				return true;
			}
			if (column == 0) b = (Bind_t){ B_KEY, 0, (uint16_t)e->key.scancode };
			break;
		case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
			b = (Bind_t){ B_PAD_BUTTON, 0, e->gbutton.button };
			break;
		case SDL_EVENT_GAMEPAD_AXIS_MOTION:
			if (e->gaxis.value > TAKE || e->gaxis.value < -TAKE) {
				b = (Bind_t){ B_PAD_AXIS, e->gaxis.value < 0 ? -1 : 1, e->gaxis.axis };
			}
			break;
		case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
			if (is_joystick(e->jbutton.which)) b = (Bind_t){ B_JOY_BUTTON, 0, e->jbutton.button };
			break;
		case SDL_EVENT_JOYSTICK_AXIS_MOTION:
			if (is_joystick(e->jaxis.which) && (e->jaxis.value > TAKE || e->jaxis.value < -TAKE)) {
				// Not an axis that rests at one end, as some triggers do
				int16_t rest = 0;
				SDL_Joystick* j = SDL_GetJoystickFromID(e->jaxis.which);
				if (j && SDL_GetJoystickAxisInitialState(j, e->jaxis.axis, &rest) && (rest > DEAD || rest < -DEAD)) break;
				b = (Bind_t){ B_JOY_AXIS, e->jaxis.value < 0 ? -1 : 1, e->jaxis.axis };
			}
			break;
		case SDL_EVENT_JOYSTICK_HAT_MOTION:
			if (is_joystick(e->jhat.which)) {
				// One way only, not a diagonal
				const uint8_t v = e->jhat.value;
				if (v == SDL_HAT_UP || v == SDL_HAT_DOWN || v == SDL_HAT_LEFT || v == SDL_HAT_RIGHT) {
					b = (Bind_t){ B_JOY_HAT, (int8_t)v, e->jhat.hat };
				}
			}
			break;
		default:
			return false;
	}
	// Keys go in the keys' column, the rest in the pad's
	if (b.kind == B_NONE || (b.kind == B_KEY) != (column == 0)) return e->type == SDL_EVENT_KEY_DOWN;
	bind(action, column, b);
	SDL_SetAtomicInt(&_capture, 0);
	return true;
}

// --- The game's side, host.h

bool host_controls(void) {
	return true;
}

void host_menu(bool on) {
	SDL_SetAtomicInt(&_menu, on);
}

static const char* pad_button_name(uint16_t c) {
	switch (c) {
		case SDL_GAMEPAD_BUTTON_SOUTH: return "A";
		case SDL_GAMEPAD_BUTTON_EAST: return "B";
		case SDL_GAMEPAD_BUTTON_WEST: return "X";
		case SDL_GAMEPAD_BUTTON_NORTH: return "Y";
		case SDL_GAMEPAD_BUTTON_BACK: return "BACK";
		case SDL_GAMEPAD_BUTTON_GUIDE: return "GUIDE";
		case SDL_GAMEPAD_BUTTON_START: return "START";
		case SDL_GAMEPAD_BUTTON_LEFT_STICK: return "LS";
		case SDL_GAMEPAD_BUTTON_RIGHT_STICK: return "RS";
		case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return "LB";
		case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return "RB";
		case SDL_GAMEPAD_BUTTON_DPAD_UP: return "D-UP";
		case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return "D-DN";
		case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return "D-L";
		case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return "D-R";
		case SDL_GAMEPAD_BUTTON_TOUCHPAD: return "TOUCH";
		default: return "PAD?";
	}
}

static const char* pad_axis_name(uint16_t c, int8_t d) {
	switch (c) {
		case SDL_GAMEPAD_AXIS_LEFTX: return d < 0 ? "LS-L" : "LS-R";
		case SDL_GAMEPAD_AXIS_LEFTY: return d < 0 ? "LS-U" : "LS-D";
		case SDL_GAMEPAD_AXIS_RIGHTX: return d < 0 ? "RS-L" : "RS-R";
		case SDL_GAMEPAD_AXIS_RIGHTY: return d < 0 ? "RS-U" : "RS-D";
		case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: return "LT";
		case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: return "RT";
		default: return "AXIS?";
	}
}

// Short, upper case, as the font draws it
static void key_name(SDL_Scancode c, char* s, uint32_t n) {
	switch (c) {
		case SDL_SCANCODE_RETURN: snprintf(s, n, "ENTER"); return;
		case SDL_SCANCODE_ESCAPE: snprintf(s, n, "ESC"); return;
		case SDL_SCANCODE_BACKSPACE: snprintf(s, n, "BKSP"); return;
		case SDL_SCANCODE_LSHIFT: snprintf(s, n, "LSHIFT"); return;
		case SDL_SCANCODE_RSHIFT: snprintf(s, n, "RSHIFT"); return;
		case SDL_SCANCODE_LCTRL: snprintf(s, n, "LCTRL"); return;
		case SDL_SCANCODE_RCTRL: snprintf(s, n, "RCTRL"); return;
		case SDL_SCANCODE_LALT: snprintf(s, n, "LALT"); return;
		case SDL_SCANCODE_RALT: snprintf(s, n, "RALT"); return;
		default: break;
	}
	const char* name = SDL_GetScancodeName(c);
	uint32_t o = 0;
	for (; *name && o + 1 < n && o < 6; ++name) {
		if (*name != ' ') s[o++] = (char)toupper((unsigned char)*name);
	}
	s[o] = 0;
	if (!o) snprintf(s, n, "K%d", (int)c);
}

static void bind_name(const Bind_t* b, char* s, uint32_t n) {
	switch (b->kind) {
		case B_KEY: key_name((SDL_Scancode)b->code, s, n); break;
		case B_PAD_BUTTON: snprintf(s, n, "%s", pad_button_name(b->code)); break;
		case B_PAD_AXIS: snprintf(s, n, "%s", pad_axis_name(b->code, b->dir)); break;
		case B_JOY_BUTTON: snprintf(s, n, "J%u", b->code + 1); break;
		case B_JOY_AXIS:
			if (b->code < 2) snprintf(s, n, "J%s", b->code ? (b->dir < 0 ? "UP" : "DN") : (b->dir < 0 ? "LT" : "RT"));
			else snprintf(s, n, "JA%u%c", b->code + 1, b->dir < 0 ? '-' : '+');
			break;
		case B_JOY_HAT:
			snprintf(s, n, "H%s", b->dir == SDL_HAT_UP ? "UP" : b->dir == SDL_HAT_DOWN ? "DN" : b->dir == SDL_HAT_LEFT ? "LT" : "RT");
			break;
		default: s[0] = 0; break;
	}
}

static bool is_joy(const Bind_t* b) {
	return b->kind == B_JOY_BUTTON || b->kind == B_JOY_AXIS || b->kind == B_JOY_HAT;
}

void host_bind_text(uint32_t action, uint32_t column, char* s, uint32_t n) {
	if (!n) return;
	s[0] = 0;
	if (action >= HOST_ACTIONS) return;
	// The bindings for what is plugged in: a joystick's if there is one and
	// no gamepad, a gamepad's first if both, a gamepad's if neither
	bool joys = false, pads = false;
	for (uint32_t i = 0; i < DEVICES; ++i) {
		joys |= _joys[i] != NULL;
		pads |= _pads[i] != NULL;
	}
	const bool joy_first = joys && !pads;
	SDL_LockMutex(_lock);
	const Action_t* x = &_actions[action];
	const Bind_t* list = column ? x->pads : x->keys;
	const uint32_t count = column ? PADS : KEYS;
	uint32_t o = 0;
	const uint32_t passes = joys && pads ? 2 : 1;
	for (uint32_t pass = 0; pass < passes; ++pass) {
		for (uint32_t i = 0; i < count; ++i) {
			const Bind_t* b = &list[i];
			if (b->kind == B_NONE) continue;
			// Keys in one pass; the pad's, those plugged in first
			if (column ? is_joy(b) != (pass == 0 ? joy_first : !joy_first) : pass != 0) continue;
			char name[16];
			bind_name(b, name, sizeof(name));
			const uint32_t len = (uint32_t)strlen(name);
			// Only whole names
			if (o + (o ? 1 : 0) + len + 1 > n) {
				pass = passes;
				break;
			}
			if (o) s[o++] = ' ';
			memcpy(s + o, name, len + 1);
			o += len;
		}
	}
	SDL_UnlockMutex(_lock);
	if (!o) snprintf(s, n, "-");
}

void host_bind_capture(uint32_t action, uint32_t column) {
	if (action < HOST_ACTIONS) SDL_SetAtomicInt(&_capture, (int)((action << 1 | (column & 1)) + 1));
}

bool host_bind_capturing(void) {
	return SDL_GetAtomicInt(&_capture) != 0;
}

void host_bind_cancel(void) {
	SDL_SetAtomicInt(&_capture, 0);
}

void host_bind_clear(uint32_t action, uint32_t column) {
	if (action >= HOST_ACTIONS) return;
	SDL_LockMutex(_lock);
	if (column) memset(_actions[action].pads, 0, sizeof(_actions[action].pads));
	else memset(_actions[action].keys, 0, sizeof(_actions[action].keys));
	save();
	SDL_UnlockMutex(_lock);
}

void host_bind_defaults(void) {
	SDL_LockMutex(_lock);
	memcpy(_actions, _defaults, sizeof(_actions));
	save();
	SDL_UnlockMutex(_lock);
}
