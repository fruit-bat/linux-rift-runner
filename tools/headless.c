// Runs the game with no window, no GPU and no sound, its buttons pressed by
// a scenario (scenario.c), for checking the game still plays. For pictures,
// run the game itself with --scenario.
//
// rift-runner-test [mode] [frames] [out dir]
//
// mode   which scenario to run, see scenario.c
// frames how many frames to run for
// out    where to keep the high scores
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "host.h"
#include "scenario.h"

const char* host_mode = "attract";
static uint32_t _max_frames = 3000;
static const char* _out = "frames";
static uint32_t _frames = 0;
static uint32_t _max_items = 0;

void host_frame_done(const GfxList_t* list) {
	if (list->items_n > _max_items) _max_items = list->items_n;
	host_frame(_frames, list->items_n);
	if (++_frames >= _max_frames) {
		printf("frames %u, most items %u\n", _frames, _max_items);
		exit(0);
	}
}

uint32_t host_buttons(void) { return host_input(_frames); }

// Always the same, so a run is the same each time
uint32_t host_time_us(void) { return 12345; }

// No controls to change: a scenario presses the game's bits itself
bool host_controls(void) { return false; }
void host_menu(bool on) { (void)on; }
void host_bind_text(uint32_t action, uint32_t column, char* s, uint32_t n) { (void)action; (void)column; if (n) s[0] = 0; }
void host_bind_capture(uint32_t action, uint32_t column) { (void)action; (void)column; }
bool host_bind_capturing(void) { return false; }
void host_bind_cancel(void) {}
void host_bind_clear(uint32_t action, uint32_t column) { (void)action; (void)column; }
void host_bind_defaults(void) {}

const char* host_save_path(const char* name) {
	static char path[512];
	snprintf(path, sizeof(path), "%s/%s", _out, name);
	return path;
}

int main(int argc, char** argv) {
	if (argc > 1) host_mode = argv[1];
	if (argc > 2) _max_frames = atoi(argv[2]);
	if (argc > 3) _out = argv[3];
	mkdir(_out, 0755);
	// A fresh table each run, so runs match
	remove(host_save_path("hiscores.txt"));
	return main_game();
}
