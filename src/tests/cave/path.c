/*
 * cave/path
 * Field of fire and projection paths from the player (Sil-Q cave.c
 * update_view, project_path; xtra2.c target_able).  The expected values
 * were read from Sil-Q 1.5.0 in the same geometry.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "project.h"
#include "target.h"
#include "trap.h"

static struct loc start;

int setup_tests(void **state) {
	int i;

	set_file_paths();
	init_angband();
#ifdef UNIX
	create_needed_dirs();
#endif
	if (!player_make_simple(NULL, NULL, "Tester")) {
		cleanup_angband();
		return 1;
	}
	prepare_next_level(player);
	on_new_level();
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		if (mon->race) delete_monster_idx(cave, i);
	}
	start = loc(cave->width / 2, cave->height / 2);
	monster_swap(player->grid, start);
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static struct loc at(int dx, int dy)
{
	return loc_sum(start, loc(dx, dy));
}

static void set(int dx, int dy, int feat)
{
	square_set_feat(cave, at(dx, dy), feat);
	square_remove_all_traps(cave, at(dx, dy));
	square_mark(cave, at(dx, dy));
}

/* Floor within 5 of the player, granite ring at 6, the "pillar room" */
static void pillar_room(void)
{
	int dx, dy;

	for (dy = -6; dy <= 6; dy++) {
		for (dx = -6; dx <= 6; dx++) {
			if (dx == 0 && dy == 0) continue;
			set(dx, dy, (ABS(dx) == 6 || ABS(dy) == 6) ?
				FEAT_GRANITE : FEAT_FLOOR);
		}
	}
	set(2, 1, FEAT_GRANITE);
	set(3, -2, FEAT_GRANITE);
	set(5, 0, FEAT_GRANITE);
	set(-4, -4, FEAT_GRANITE);
	set(4, 4, FEAT_GRANITE);
	set(3, 3, FEAT_SECRET);
	set(-3, 1, FEAT_GRANITE);
	set(0, -3, FEAT_CLOSED);
	update_view(cave, player);
}

/* Walls in view but off every line of fire still block it */
static int test_fire_walls(void *state) {
	pillar_room();
	require(!square_isfire(cave, at(-5, -5)));
	require(!square_isfire(cave, at(-4, -5)));
	require(!square_isfire(cave, at(0, -5)));
	require(square_isfire(cave, at(-3, -5)));
	require(!square_isfire(cave, at(3, 1)));
	require(square_isfire(cave, at(5, 1)));
	require(square_isfire(cave, at(5, -1)));
	require(!square_isfire(cave, at(4, 2)));
	require(!square_isfire(cave, at(-4, 1)));
	require(!square_isfire(cave, at(-5, 2)));
	require(square_isfire(cave, at(-3, 2)));
	ok;
}

/* Grids that leave the field of fire lose it at the next update */
static int test_fire_forget(void *state) {
	pillar_room();
	require(square_isfire(cave, at(4, -1)));
	set(1, -1, FEAT_GRANITE);
	set(1, 0, FEAT_GRANITE);
	set(1, 1, FEAT_GRANITE);
	update_view(cave, player);
	require(!square_isfire(cave, at(4, -1)));
	require(!square_isfire(cave, at(3, 0)));
	require(square_isfire(cave, at(1, 0)));
	require(square_isfire(cave, at(-2, 0)));
	ok;
}

/* Paths from the player keep only grids in the field of fire */
static int test_strict_lof(void *state) {
	struct loc path[256];
	struct loc end;
	int n;

	pillar_room();
	end = at(5, 1);
	n = project_path(cave, path, 20, player->grid, &end, PROJECT_NONE);
	eq(n, 3);
	require(loc_eq(path[0], at(1, 0)));
	require(loc_eq(path[1], at(2, 0)));
	require(loc_eq(path[2], at(5, 1)));
	end = at(-1, -5);
	n = project_path(cave, path, 20, player->grid, &end, PROJECT_THRU);
	eq(n, 5);
	require(loc_eq(end, at(-1, -5)));
	ok;
}

/* A visible monster on a grid in the field of fire is targetable even
 * where no path reaches it */
static int test_target_able(void *state) {
	struct monster *mon;

	pillar_room();
	set(2, 1, FEAT_FLOOR);
	mon = t_add_monster(cave, at(2, 1), "Orc soldier");
	require(mon);
	set(2, 1, FEAT_GRANITE);
	update_view(cave, player);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	require(square_isfire(cave, at(2, 1)));
	eq(projectable(cave, player->grid, at(2, 1), PROJECT_NONE),
		PROJECT_PATH_NO);
	require(target_able(mon));
	delete_monster(cave, at(2, 1));
	ok;
}

const char *suite_name = "cave/path";
struct test tests[] = {
	{ "fire_forget", test_fire_forget },
	{ "fire_walls", test_fire_walls },
	{ "strict_lof", test_strict_lof },
	{ "target_able", test_target_able },
	{ NULL, NULL }
};
