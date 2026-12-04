/*
 * cave/leap
 * Test which grids can be leapt over.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "init.h"
#include "player-birth.h"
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

static struct chunk *make_cave(void) {
	struct chunk *c = cave_new(5, 5);
	struct loc grid;

	for (grid.y = 0; grid.y < 5; grid.y++) {
		for (grid.x = 0; grid.x < 5; grid.x++) {
			square_set_feat(c, grid, FEAT_FLOOR);
		}
	}
	return c;
}

/* Put a trap on a floor grid and set its visibility */
static void add_trap(struct chunk *c, struct loc grid, const char *desc,
		bool visible) {
	struct trap_kind *kind = lookup_trap(desc);
	struct trap *trap;

	place_trap(c, grid, kind->tidx, 0);
	trap = square_trap(c, grid);
	if (visible) {
		trf_on(trap->flags, TRF_VISIBLE);
	} else {
		trf_off(trap->flags, TRF_VISIBLE);
	}
}

static int test_leapable(void *state) {
	const char *leapable[] = { "false floor", "pit", "spiked pit",
		"dart", "confusion gas trap", "bell", "flash", "caltrops",
		"deadfall trap", "acid trap" };
	struct chunk *c = make_cave();
	struct loc grid = loc(2, 2);
	size_t i;

	/* Known visible traps other than roosts and webs */
	for (i = 0; i < N_ELEMENTS(leapable); i++) {
		grid = loc(i % 5, i / 5);
		add_trap(c, grid, leapable[i], true);
		square_mark(c, grid);
		require(square_isleapable(c, grid));
	}

	/* Roosts and webs are not leapable */
	grid = loc(0, 2);
	add_trap(c, grid, "roost", true);
	square_mark(c, grid);
	require(!square_isleapable(c, grid));
	grid = loc(1, 2);
	add_trap(c, grid, "web", true);
	square_mark(c, grid);
	require(!square_isleapable(c, grid));

	/* Hidden traps are not leapable, even if the grid is marked */
	grid = loc(2, 2);
	add_trap(c, grid, "false floor", false);
	square_mark(c, grid);
	require(!square_isleapable(c, grid));

	/* Known chasms and pits are; unknown ones are not */
	grid = loc(3, 2);
	square_set_feat(c, grid, FEAT_CHASM);
	require(!square_isleapable(c, grid));
	square_mark(c, grid);
	require(square_isleapable(c, grid));
	grid = loc(4, 2);
	square_set_feat(c, grid, FEAT_PIT);
	require(!square_isleapable(c, grid));
	square_mark(c, grid);
	require(square_isleapable(c, grid));

	/* A visible trap on an unknown grid is not leapable */
	grid = loc(0, 3);
	add_trap(c, grid, "dart", true);
	require(!square_isleapable(c, grid));

	/* Plain known floor is not leapable */
	grid = loc(1, 3);
	square_mark(c, grid);
	require(!square_isleapable(c, grid));

	cave_free(c);
	ok;
}

const char *suite_name = "cave/leap";
struct test tests[] = {
	{ "leapable", test_leapable },
	{ NULL, NULL }
};
