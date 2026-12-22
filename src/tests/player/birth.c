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

const char *suite_name = "player/birth";
struct test tests[] = {
	{ "generate0", test_generate0 },
	{ "ego-unaware", test_ego_unaware },
	{ NULL, NULL }
};
