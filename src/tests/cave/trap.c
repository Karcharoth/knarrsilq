/*
 * cave/trap
 * Test trap data, the choice of random traps, and pits.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "init.h"
#include "player-birth.h"
#include "player-timed.h"
#include "player-util.h"
#include "trap.h"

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

static struct chunk *make_cave(int feat) {
	struct chunk *c = cave_new(5, 5);
	struct loc grid;

	for (grid.y = 0; grid.y < 5; grid.y++) {
		for (grid.x = 0; grid.x < 5; grid.x++) {
			square_set_feat(c, grid, feat);
		}
	}
	return c;
}

/* Place many random traps on one grid and count each kind */
static void count_random_traps(struct chunk *c, struct loc grid, int level,
		int tries, int *counts) {
	int i;

	for (i = 0; i < z_info->trap_max; i++) counts[i] = 0;
	for (i = 0; i < tries; i++) {
		struct trap *trap;

		place_trap(c, grid, -1, level);
		trap = square_trap(c, grid);
		if (trap) {
			counts[trap->t_idx]++;
			square_remove_all_traps(c, grid);
		}
	}
}

static int test_names(void *state) {
	require(streq(lookup_trap("false floor")->name, "false floor"));
	require(streq(lookup_trap("pit")->name, "pit"));
	require(streq(lookup_trap("spiked pit")->name, "spiked pit"));
	require(streq(lookup_trap("dart")->name, "dart trap"));
	require(streq(lookup_trap("confusion gas trap")->name, "gas trap"));
	require(streq(lookup_trap("bell")->name, "alarm trap"));
	require(streq(lookup_trap("flash")->name, "flash trap"));
	require(streq(lookup_trap("caltrops")->name, "caltrop field"));
	require(streq(lookup_trap("roost")->name, "roost"));
	require(streq(lookup_trap("web")->name, "web"));
	require(streq(lookup_trap("deadfall trap")->name, "deadfall trap"));
	require(streq(lookup_trap("acid trap")->name, "discoloured spot"));
	require(streq(f_info[FEAT_NONE].name, "unknown square"));
	require(streq(f_info[FEAT_CLOSED].name, "door"));
	ok;
}

static int test_power(void *state) {
	eq(lookup_trap("false floor")->power, 1);
	eq(lookup_trap("dart")->power, 3);
	eq(lookup_trap("confusion gas trap")->power, 5);
	eq(lookup_trap("bell")->power, 2);
	eq(lookup_trap("flash")->power, 4);
	eq(lookup_trap("caltrops")->power, 1);
	eq(lookup_trap("deadfall trap")->power, 7);
	eq(lookup_trap("acid trap")->power, 1);
	ok;
}

/* At depth 0 only five kinds of trap appear, equally often */
static int test_depth_zero(void *state) {
	const char *surface[] = { "spiked pit", "bell", "caltrops", "roost",
		"deadfall trap" };
	struct chunk *c = make_cave(FEAT_FLOOR);
	int *counts = mem_zalloc(z_info->trap_max * sizeof(int));
	int i, total = 0;

	Rand_quick = false;
	Rand_state_init(50);
	count_random_traps(c, loc(2, 2), 0, 5000, counts);
	for (i = 0; i < (int) N_ELEMENTS(surface); i++) {
		int n = counts[lookup_trap(surface[i])->tidx];
		require(n > 850 && n < 1150);
		total += n;
	}
	eq(total, 5000);
	mem_free(counts);
	cave_free(c);
	ok;
}

/* Acid traps appear at depth, as often as flash traps */
static int test_acid_depth(void *state) {
	struct chunk *c = make_cave(FEAT_FLOOR);
	int *counts = mem_zalloc(z_info->trap_max * sizeof(int));
	int acid, flash;

	Rand_quick = false;
	Rand_state_init(51);
	count_random_traps(c, loc(2, 2), 15, 6000, counts);
	acid = counts[lookup_trap("acid trap")->tidx];
	flash = counts[lookup_trap("flash")->tidx];
	require(acid > 400);
	require(acid * 4 > flash * 3 && flash * 4 > acid * 3);
	count_random_traps(c, loc(2, 2), 20, 1000, counts);
	require(counts[lookup_trap("acid trap")->tidx] > 0);
	mem_free(counts);
	cave_free(c);
	ok;
}

/* No web where fewer than two neighbouring grids are open */
static int test_web_neighbours(void *state) {
	struct chunk *c = make_cave(FEAT_GRANITE);
	int *counts = mem_zalloc(z_info->trap_max * sizeof(int));
	int web = lookup_trap("web")->tidx;

	Rand_quick = false;
	Rand_state_init(52);
	square_set_feat(c, loc(2, 2), FEAT_FLOOR);
	square_set_feat(c, loc(1, 2), FEAT_FLOOR);
	square_set_feat(c, loc(3, 2), FEAT_CLOSED);
	square_set_feat(c, loc(2, 1), FEAT_RUBBLE);
	count_random_traps(c, loc(2, 2), 10, 3000, counts);
	eq(counts[web], 0);

	/* A chasm counts as open */
	square_set_feat(c, loc(2, 3), FEAT_CHASM);
	count_random_traps(c, loc(2, 2), 10, 3000, counts);
	require(counts[web] > 0);
	mem_free(counts);
	cave_free(c);
	ok;
}

/* Removing a pit trap removes the pit */
static int test_pit_removal(void *state) {
	struct chunk *c = make_cave(FEAT_FLOOR);
	struct loc grid = loc(2, 2);

	place_trap(c, grid, lookup_trap("spiked pit")->tidx, 0);
	square_set_feat(c, grid, FEAT_SPIKED_PIT);
	require(square_ispit(c, grid));
	require(square_isplayertrap(c, grid));
	square_destroy_trap(c, grid);
	require(!square_ispit(c, grid));
	require(!square_isplayertrap(c, grid));
	eq(square(c, grid)->feat, FEAT_FLOOR);
	cave_free(c);
	ok;
}

/* A spiked pit adds to an existing cut instead of doubling it */
static int test_spiked_cut(void *state) {
	struct chunk *old = cave;
	struct chunk *c = make_cave(FEAT_FLOOR);
	int i;

	cave = c;
	player->grid = loc(2, 2);
	square_set_feat(c, player->grid, FEAT_SPIKED_PIT);
	Rand_quick = false;
	Rand_state_init(53);
	for (i = 0; i < 20; i++) {
		int old_cut = 100;

		player->chp = player->mhp = 500;
		player->timed[TMD_CUT] = old_cut;
		player_fall_in_pit(player, true);
		require(player->timed[TMD_CUT] >= old_cut);
		require(player->timed[TMD_CUT] <= old_cut + (20 + 1) / 2);
	}
	player->timed[TMD_CUT] = 0;
	cave = old;
	cave_free(c);
	ok;
}

const char *suite_name = "cave/trap";
struct test tests[] = {
	{ "names", test_names },
	{ "power", test_power },
	{ "depth-zero", test_depth_zero },
	{ "acid-depth", test_acid_depth },
	{ "web-neighbours", test_web_neighbours },
	{ "pit-removal", test_pit_removal },
	{ "spiked-cut", test_spiked_cut },
	{ NULL, NULL }
};
