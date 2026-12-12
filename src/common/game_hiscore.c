#include "game_hiscore.h"
#include <string.h>
#include <stdio.h>
#include "host.h"

// Kept in a file, read at the start and written whenever a score goes in
#define FILE_NAME "hiscores.txt"
static GameHiScore_t _table[GAME_HISCORE_COUNT];

static const char* _rank_names[GAME_HISCORE_COUNT] = {
	"1ST", "2ND", "3RD", "4TH", "5TH", "6TH", "7TH", "8TH", "9TH", "10TH"
};

// One score and name a line, the best first. Anything wrong in the file and
// the defaults are kept.
static void load(void) {
	FILE* f = fopen(host_save_path(FILE_NAME), "r");
	if (!f) return;
	GameHiScore_t t[GAME_HISCORE_COUNT];
	uint32_t n = 0;
	unsigned long score;
	char name[16];
	while (n < GAME_HISCORE_COUNT && fscanf(f, "%lu %15s", &score, name) == 2) {
		t[n].score = (uint32_t)score;
		snprintf(t[n].name, sizeof(t[n].name), "%.3s", name);
		++n;
	}
	fclose(f);
	if (n == GAME_HISCORE_COUNT) memcpy(_table, t, sizeof(_table));
}

static void save(void) {
	FILE* f = fopen(host_save_path(FILE_NAME), "w");
	if (!f) return;
	for (uint32_t i = 0; i < GAME_HISCORE_COUNT; ++i) {
		fprintf(f, "%lu %s\n", (unsigned long)_table[i].score, _table[i].name[0] ? _table[i].name : "---");
	}
	fclose(f);
}

void game_hiscore_init(const GameHiScore_t* defaults) {
	memcpy(_table, defaults, sizeof(_table));
	load();
}

int32_t game_hiscore_rank(uint32_t score) {
	for (uint32_t i = 0; i < GAME_HISCORE_COUNT; ++i) {
		if (score > _table[i].score) return i;
	}
	return -1;
}

int32_t game_hiscore_insert(uint32_t score, const char* name) {
	const int32_t rank = game_hiscore_rank(score);
	if (rank < 0) return rank;
	memmove(&_table[rank + 1], &_table[rank], sizeof(GameHiScore_t) * (GAME_HISCORE_COUNT - 1 - rank));
	GameHiScore_t* e = &_table[rank];
	e->score = score;
	strncpy(e->name, name, GAME_HISCORE_NAME_LEN);
	e->name[GAME_HISCORE_NAME_LEN] = 0;
	save();
	return rank;
}

const GameHiScore_t* game_hiscore_get(uint32_t rank) {
	return &_table[rank < GAME_HISCORE_COUNT ? rank : GAME_HISCORE_COUNT - 1];
}

uint32_t game_hiscore_top(void) {
	return _table[0].score;
}

const char* game_hiscore_rank_name(uint32_t rank) {
	return _rank_names[rank < GAME_HISCORE_COUNT ? rank : GAME_HISCORE_COUNT - 1];
}
