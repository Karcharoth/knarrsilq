/*
 * cave/placement
 * Test level placement rules: forge uses, stair spots, trap chances and
 * placing the player.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "generate.h"
#include "init.h"
#include "player-birth.h"
#include "player-util.h"
#include "trap.h"

int setup_tests(void **state) {
	set_file_paths();
	if (!init_angband()) {
		return 1;
	}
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

/* A walled box of lit room floor */
static struct chunk *make_room(int depth) {
	struct chunk *c = cave_new(9, 9);
	struct loc grid;

	for (grid.y = 0; grid.y < 9; grid.y++) {
		for (grid.x = 0; grid.x < 9; grid.x++) {
			if (grid.x == 0 || grid.y == 0 || grid.x == 8 || grid.y == 8) {
				square_set_feat(c, grid, FEAT_GRANITE);
			} else {
				square_set_feat(c, grid, FEAT_FLOOR);
				sqinfo_on(square(c, grid)->info, SQUARE_ROOM);
			}
		}
	}
	c->depth = depth;
	return c;
}

/* Forges below 100 ft have 3 or 4 uses, never 2 */
static int test_forge_uses(void *state) {
	struct chunk *c = make_room(5);
	struct loc grid = loc(4, 4);
	int i, n[5] = { 0, 0, 0, 0, 0 };

	cave = c;
	player->unique_forge_made = true;
	for (i = 0; i < 2000; i++) {
		int uses;

		place_forge(c, grid);
		uses = square_forge_uses(c, grid);
		require(uses >= 3 && uses <= 4);
		n[uses]++;
		square_set_feat(c, grid, FEAT_FLOOR);
	}
	require(n[3] > 850 && n[4] > 850);
	cave_free(c);
	cave = NULL;
	ok;
}

/* Only an orthogonally adjacent plain closed door keeps stairs away */
static int test_stair_spot(void *state) {
	struct chunk *c = make_room(5);
	struct loc grid = loc(4, 4);

	cave = c;
	require(square_suits_stairs(c, grid));
	square_set_feat(c, loc(4, 3), FEAT_CLOSED);
	require(!square_suits_stairs(c, grid));
	square_set_door_lock(c, loc(4, 3), 3);
	require(square_suits_stairs(c, grid));
	square_set_feat(c, loc(4, 3), FEAT_OPEN);
	require(square_suits_stairs(c, grid));
	square_set_feat(c, loc(4, 3), FEAT_FLOOR);
	square_set_feat(c, loc(5, 3), FEAT_CLOSED);
	require(square_suits_stairs(c, grid));
	cave_free(c);
	cave = NULL;
	ok;
}

/* Shafts count as stairs; trapped or warded squares get no trap */
static int test_trap_chance(void *state) {
	struct chunk *c = make_room(5);
	struct loc grid = loc(4, 4);

	cave = c;
	eq(trap_placement_chance(c, grid), 1);
	square_set_feat(c, loc(5, 4), FEAT_MORE_SHAFT);
	eq(trap_placement_chance(c, grid), 11);
	square_set_feat(c, loc(5, 4), FEAT_LESS);
	eq(trap_placement_chance(c, grid), 11);
	square_add_glyph(c, grid, GLYPH_WARDING);
	eq(trap_placement_chance(c, grid), 0);
	cave_free(c);
	cave = NULL;
	ok;
}

/* The player never stands on rubble; no spot means failure */
static int test_player_place(void *state) {
	struct chunk *c = make_room(5);
	struct loc grid = loc(4, 4), old = player->grid;

	cave = c;
	square_set_feat(c, grid, FEAT_RUBBLE);
	player_place(c, player, grid);
	eq(square(c, grid)->feat, FEAT_FLOOR);
	square_set_mon(c, grid, 0);
	player->grid = old;
	cave_free(c);

	c = cave_new(9, 9);
	for (grid.y = 0; grid.y < 9; grid.y++) {
		for (grid.x = 0; grid.x < 9; grid.x++) {
			square_set_feat(c, grid, FEAT_GRANITE);
		}
	}
	cave = c;
	require(!new_player_spot(c, player));
	cave_free(c);
	cave = NULL;
	ok;
}

const char *suite_name = "cave/placement";
/*
 * Every stair after the first rolls ordinary or shaft on its own (half
 * each), so ten down stairs average 1 + 9/2 ordinary ones
 */
static int test_stair_shafts(void *state) {
	struct dun_data dun_test;
	int i, ordinary = 0, shafts = 0;

	memset(&dun_test, 0, sizeof(dun_test));
	dun_test.cent_n = 20;
	dun = &dun_test;
	for (i = 0; i < 400; i++) {
		struct chunk *c = make_room(5);
		struct loc grid;
		int n = 0;

		cave = c;
		require(alloc_stairs(c, FEAT_MORE, 10));
		for (grid.y = 0; grid.y < c->height; grid.y++) {
			for (grid.x = 0; grid.x < c->width; grid.x++) {
				if (square(c, grid)->feat == FEAT_MORE) n++;
				if (square(c, grid)->feat == FEAT_MORE_SHAFT) shafts++;
			}
		}
		require(n >= 1);
		ordinary += n;
		cave_free(c);
		cave = NULL;
	}
	dun = NULL;
	eq(ordinary + shafts, 4000);
	/* 2200 expected (s.d. 30); persistent shafts would give about 1400 */
	require(ordinary > 2050 && ordinary < 2350);
	ok;
}

struct test tests[] = {
	{ "forge uses", test_forge_uses },
	{ "stair spot", test_stair_spot },
	{ "trap chance", test_trap_chance },
	{ "player place", test_player_place },
	{ "stair shafts", test_stair_shafts },
	{ NULL, NULL }
};
