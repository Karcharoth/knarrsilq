/* player/birth */

#include "unit-test.h"
#include "unit-test-data.h"
#include "object.h"
#include "player-birth.h"
#include "player-quest.h"

int setup_tests(void **state) {
	struct player *p = mem_zalloc(sizeof *p);
	z_info = mem_zalloc(sizeof(struct angband_constants));
	z_info->pack_size = 23;
	z_info->quest_max = 1;
	player_init(p);
	*state = p;
	return 0;
}

int teardown_tests(void *state) {
	struct player *p = state;
	mem_free(z_info);
	mem_free(p->upkeep->inven);
	mem_free(p->upkeep);
	mem_free(p->timed);
	mem_free(state);
	return 0;
}

static int test_generate0(void *state) {
	struct player *p = state;
	player_generate(p, &test_race, &test_house, false);
	ptreq(p->race, &test_race);
	ptreq(p->house, &test_house);
	ok;
}

/* A new character knows no special item types (birth.c player_birth) */
static int test_ego_unaware(void *state) {
	struct player *p = state;
	struct ego_item *old = e_info;
	uint16_t old_max = z_info->e_max;
	struct ego_item egos[3];

	memset(egos, 0, sizeof(egos));
	egos[0].aware = egos[1].aware = egos[2].aware = true;
	e_info = egos;
	z_info->e_max = 3;
	player_init(p);
	e_info = old;
	z_info->e_max = old_max;
	eq(egos[0].aware, false);
	eq(egos[1].aware, false);
	eq(egos[2].aware, false);
	ok;
}

/* Quickstart check of a previous character's bought stats (Sil-Q
 * birth.c:1516-1517 cumulative costs, MAX_COST 13); must terminate */
static int test_stats_ok(void *state) {
	int16_t zero[STAT_MAX] = { 0, 0, 0, 0 };
	int16_t ten[STAT_MAX] = { 3, 2, 1, 0 };
	int16_t thirteen[STAT_MAX] = { 4, 1, 1, 0 };
	int16_t sixteen[STAT_MAX] = { 4, 3, 0, 0 };
	int16_t neg[STAT_MAX] = { -1, 0, 0, 0 };
	int16_t neglast[STAT_MAX] = { 0, 0, 0, -1 };
	int16_t seven[STAT_MAX] = { 7, 0, 0, 0 };

	require(player_birth_stats_ok(zero));
	require(player_birth_stats_ok(ten));
	require(player_birth_stats_ok(thirteen));
	require(!player_birth_stats_ok(sixteen));
	require(!player_birth_stats_ok(neg));
	require(!player_birth_stats_ok(neglast));
	require(!player_birth_stats_ok(seven));
	ok;
}

const char *suite_name = "player/birth";
struct test tests[] = {
	{ "generate0", test_generate0 },
	{ "ego-unaware", test_ego_unaware },
	{ "stats-ok", test_stats_ok },
	{ NULL, NULL }
};
