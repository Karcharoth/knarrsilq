/*
 * monster/make
 * Test monster creation: the per-race cap, alertness and encounters at
 * creation, where monsters, groups, summons and offspring may be placed,
 * and the hatching of spiders.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effects.h"
#include "game-world.h"
#include "init.h"
#include "mon-lore.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-summon.h"
#include "mon-util.h"
#include "monster.h"
#include "player-birth.h"
#include "player-util.h"
#include "source.h"

int setup_tests(void **state) {
	set_file_paths();
	if (!init_angband()) {
		return 1;
	}
#ifdef UNIX
	create_needed_dirs();
#endif
	if (!player_make_simple(NULL, NULL, "Tester")) {
		cleanup_angband();
		return 1;
	}
	return 0;
}

int teardown_tests(void *state) {
	cleanup_angband();
	return 0;
}

/* A walled cave, floor inside, with the given floor depth */
static struct chunk *make_cave(int height, int width, int depth) {
	struct chunk *c = cave_new(height, width);
	struct loc grid;

	for (grid.y = 0; grid.y < height; grid.y++) {
		for (grid.x = 0; grid.x < width; grid.x++) {
			if (grid.y == 0 || grid.x == 0 || grid.y == height - 1 ||
				grid.x == width - 1) {
				square_set_feat(c, grid, FEAT_PERM);
			} else {
				square_set_feat(c, grid, FEAT_FLOOR);
			}
		}
	}
	c->depth = depth;
	return c;
}

static void start(int depth) {
	character_dungeon = false;
	player->depth = depth;
	cave = make_cave(11, 15, depth);
	player_place(cave, player, loc(1, 1));
}

static void finish(void) {
	wipe_mon_list(cave, player);
	cave_free(cave);
	cave = NULL;
}

/* Wall in everything within two squares of a grid but the grid itself */
static void wall_around(struct loc centre) {
	struct loc grid;

	for (grid.y = centre.y - 2; grid.y <= centre.y + 2; grid.y++) {
		for (grid.x = centre.x - 2; grid.x <= centre.x + 2; grid.x++) {
			if (!square_in_bounds_fully(cave, grid)) continue;
			if (loc_eq(grid, centre)) continue;
			square_set_feat(cave, grid, FEAT_GRANITE);
		}
	}
}

static struct monster *add(struct loc grid, const char *name, bool group) {
	struct monster_group_info info = { 0, 0 };

	if (!place_new_monster(cave, grid, lookup_monster(name), false, group,
						   info, ORIGIN_DROP)) {
		return NULL;
	}
	return square_monster(cave, grid);
}

static int test_race_cap(void *state) {
	struct monster_race *race = lookup_monster("Orc soldier");
	int max = race->max_num;

	start(1);
	race->max_num = race->cur_num + 1;
	notnull(add(loc(5, 5), "Orc soldier", false));
	null(add(loc(6, 5), "Orc soldier", false));
	race->max_num = max;
	notnull(add(loc(6, 5), "Orc soldier", false));
	finish();
	ok;
}

static int test_alertness(void *state) {
	struct monster *mon;

	start(1);
	mon = add(loc(5, 5), "Orc soldier", false);
	notnull(mon);
	eq(mon->alertness, ALERTNESS_ALERT - 1);
	finish();

	start(0);
	mon = add(loc(5, 5), "Orc soldier", false);
	notnull(mon);
	eq(mon->alertness, ALERTNESS_ALERT);
	finish();
	ok;
}

static int test_encountered(void *state) {
	struct monster_race *race = NULL;
	struct monster_lore *lore;
	struct monster_group_info info = { 0, 0 };
	struct monster *mon;
	int i;

	for (i = 1; i < z_info->r_max; i++) {
		if (r_info[i].name && rf_has(r_info[i].flags, RF_UNIQUE) &&
			r_info[i].max_num == 1 && r_info[i].cur_num == 0) {
			race = &r_info[i];
			break;
		}
	}
	notnull(race);
	lore = get_lore(race);

	start(1);
	lore->psights = 0;
	require(place_new_monster_one(cave, loc(5, 5), race, false, true, info,
								  ORIGIN_DROP));
	mon = square_monster(cave, loc(5, 5));
	eq(mon->encountered, 0);
	finish();

	start(1);
	lore->psights = 1;
	require(place_new_monster_one(cave, loc(5, 5), race, false, true, info,
								  ORIGIN_DROP));
	mon = square_monster(cave, loc(5, 5));
	eq(mon->encountered, 1);
	lore->psights = 0;
	finish();
	ok;
}

static int test_chasm(void *state) {
	start(1);
	square_set_feat(cave, loc(5, 5), FEAT_CHASM);
	null(add(loc(5, 5), "Crebain", false));
	square_set_feat(cave, loc(6, 5), FEAT_OPEN);
	notnull(add(loc(6, 5), "Crebain", false));
	finish();
	ok;
}

/* Group members may stand on doors; the leader alone is still a success */
static int test_group(void *state) {
	struct loc centre = loc(5, 5), door = loc(6, 5);
	int n = 0, i;

	start(1);
	wall_around(centre);
	require(add(centre, "Spider hatchling", true) != NULL);
	finish();

	for (i = 0; i < 20; i++) {
		start(1);
		wall_around(centre);
		square_set_feat(cave, door, FEAT_OPEN);
		require(add(centre, "Spider hatchling", true) != NULL);
		if (square_monster(cave, door)) n++;
		finish();
	}
	eq(n, 20);
	ok;
}

/* Summons may appear on sunlight, and fail when there is no room */
static int test_summon(void *state) {
	struct loc centre = loc(5, 5), sun = loc(6, 6);
	int type = summon_name_to_idx("ANY");
	int n = 0, i;

	for (i = 0; i < 20; i++) {
		start(4);
		wall_around(centre);
		square_set_feat(cave, sun, FEAT_SUNLIGHT);
		notnull(add(centre, "Orc soldier", false));
		if (summon_specific(centre, 4, type)) {
			notnull(square_monster(cave, sun));
			n++;
		}
		finish();
	}
	require(n > 10);

	start(4);
	wall_around(centre);
	notnull(add(centre, "Orc soldier", false));
	eq(summon_specific(centre, 4, type), 0);
	finish();
	ok;
}

/* Offspring may appear on an open door but never on a chasm for walkers */
static int test_reproduce(void *state) {
	struct loc centre = loc(5, 5), door = loc(4, 4);
	struct monster *mon;

	start(1);
	wall_around(centre);
	mon = add(centre, "Spider hatchling", false);
	notnull(mon);
	eq(reproduce_monster(mon, mon->race), false);
	square_set_feat(cave, door, FEAT_CHASM);
	eq(reproduce_monster(mon, mon->race), false);
	square_set_feat(cave, door, FEAT_OPEN);
	eq(reproduce_monster(mon, mon->race), true);
	notnull(square_monster(cave, door));
	finish();
	ok;
}

static int test_hatch_spider(void *state) {
	struct loc centre = loc(5, 5), floor = loc(6, 5);
	struct monster *mon, *young;
	bool ident = false;

	start(4);
	wall_around(centre);
	square_set_feat(cave, floor, FEAT_FLOOR);
	mon = add(centre, "Brood spider", false);
	notnull(mon);
	mon->energy = 10;
	effect_simple(EF_HATCH_SPIDER, source_monster(mon->midx), "0", 0, 0, 0,
				  &ident);
	young = square_monster(cave, floor);
	notnull(young);
	ptreq(young->race, lookup_monster("Spider hatchling"));
	eq(mon->energy, 60);

	/* No room: no hatchling, but the energy is still gained */
	effect_simple(EF_HATCH_SPIDER, source_monster(mon->midx), "0", 0, 0, 0,
				  &ident);
	eq(mon->energy, 110);
	finish();
	ok;
}

const char *suite_name = "monster/make";
struct test tests[] = {
	{ "race cap", test_race_cap },
	{ "alertness", test_alertness },
	{ "encountered", test_encountered },
	{ "chasm", test_chasm },
	{ "group", test_group },
	{ "summon", test_summon },
	{ "reproduce", test_reproduce },
	{ "hatch spider", test_hatch_spider },
	{ NULL, NULL }
};
