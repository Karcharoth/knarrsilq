/* player/project */
/* Projections on the player, monsters and terrain (Sil-Q spells1.c
 * resist_*, *_dam_pure, project_m, project_f and project). */
#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effects.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"
#include "source.h"
#include "trap.h"

static struct loc start;

int setup_tests(void **state) {
	int i, x, y;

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
	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	start = loc(cave->width / 2, cave->height / 2);
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		if (mon->race) delete_monster_idx(cave, i);
	}
	for (x = -3; x <= 3; x++) {
		for (y = -1; y <= 1; y++) {
			struct loc grid = loc_sum(start, loc(x, y));
			square_set_feat(cave, grid, FEAT_FLOOR);
			square_remove_all_traps(cave, grid);
		}
	}
	monster_swap(player->grid, start);
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

/* Temporary opposition adds one before vulnerability is converted
 * (spells1.c:1095-1108) */
static int test_opposition(void *state) {
	int base = player->state.el_info[ELEM_FIRE].res_level;

	eq(base, 1);
	player->timed[TMD_OPP_FIRE] = 10;
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	eq(player->state.el_info[ELEM_FIRE].res_level, 2);
	player->timed[TMD_OPP_FIRE] = 0;
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	ok;
}

/* Vulnerability multiplies damage (spells1.c:1189-1192) */
static int test_vulnerability(void *state) {
	int i, saved = player->state.el_info[ELEM_FIRE].res_level;

	/* Equipment total -1 becomes -3: triple damage */
	player->state.el_info[ELEM_FIRE].res_level = -3;
	for (i = 0; i < 50; i++) {
		int dam = adjust_dam(player, 3, 4, PROJ_FIRE);
		require(dam >= 9 && dam <= 36);
		eq(dam % 3, 0);
	}
	player->state.el_info[ELEM_FIRE].res_level = saved;
	ok;
}

/* Darkness divides by the light of the grid, at least 1
 * (spells1.c:1147-1157) */
static int test_dark_unlit(void *state) {
	int i;

	cave->squares[player->grid.y][player->grid.x].light = 0;
	for (i = 0; i < 50; i++) {
		int dam = adjust_dam(player, 3, 4, PROJ_DARK);
		require(dam >= 3 && dam <= 12);
	}
	cave->squares[player->grid.y][player->grid.x].light = 2;
	for (i = 0; i < 50; i++) {
		int dam = adjust_dam(player, 4, 4, PROJ_DARK);
		require(dam >= 2 && dam <= 8);
	}
	ok;
}

/* Stun from sound adds up (spells1.c:409-413, 2808-2826) */
static int test_monster_stun(void *state) {
	struct loc grid = loc_sum(start, loc(2, 0));
	struct monster *mon = t_add_monster(cave, grid, "Easterling warrior");
	bool hit, obvious;

	require(mon);
	mon->hp = mon->maxhp = 30000;
	mon->m_timed[MON_TMD_STUN] = 0;
	project_m(source_player(), 0, grid, 3, 1, 0, PROJ_SOUND, 0, &hit,
		&obvious);
	eq(mon->m_timed[MON_TMD_STUN], 3);
	project_m(source_player(), 0, grid, 2, 1, 0, PROJ_SOUND, 0, &hit,
		&obvious);
	eq(mon->m_timed[MON_TMD_STUN], 5);
	delete_monster(cave, grid);
	ok;
}

/* Confusion adds up, to at most 200 (spells1.c:2858-2861, D-73): a
 * success on an already confused monster adds at least 11, which a
 * maximum of old and new at this difficulty could not give */
static int test_monster_confusion(void *state) {
	struct loc grid = loc_sum(start, loc(2, 0));
	struct monster *mon = t_add_monster(cave, grid, "Easterling warrior");
	bool hit, obvious;
	int i;

	require(mon);
	mon->hp = mon->maxhp = 30000;
	for (i = 0; i < 50; i++) {
		mon->m_timed[MON_TMD_CONF] = 150;
		project_m(source_player(), 0, grid, 0, 0, 20, PROJ_CONFUSION, 0,
			&hit, &obvious);
		if (mon->m_timed[MON_TMD_CONF] != 150) break;
	}
	require(i < 50);
	require(mon->m_timed[MON_TMD_CONF] >= 161);
	require(mon->m_timed[MON_TMD_CONF] <= 200);
	delete_monster(cave, grid);
	ok;
}

/* Blasting a closed door leaves a broken door (spells1.c:1917-1932) */
static int test_blast_door(void *state) {
	struct loc grid = loc_sum(start, loc(1, 0));

	square_set_feat(cave, grid, FEAT_CLOSED);
	project_f(source_player(), grid, 100, PROJ_KILL_WALL);
	require(square_isbrokendoor(cave, grid));
	square_set_feat(cave, grid, FEAT_FLOOR);
	ok;
}

/* Door-locking closes an open door and locks it in one go
 * (spells1.c:1651-1705) */
static int test_lock_door(void *state) {
	struct loc grid = loc_sum(start, loc(1, 0));

	square_set_feat(cave, grid, FEAT_OPEN);
	project_f(source_player(), grid, 100, PROJ_LOCK_DOOR);
	require(square_iscloseddoor(cave, grid));
	require(square_islockeddoor(cave, grid));
	square_remove_all_traps(cave, grid);
	square_set_feat(cave, grid, FEAT_FLOOR);
	ok;
}

const char *suite_name = "player/project";
struct test tests[] = {
	{ "opposition", test_opposition },
	{ "vulnerability", test_vulnerability },
	{ "dark_unlit", test_dark_unlit },
	{ "monster_stun", test_monster_stun },
	{ "monster_confusion", test_monster_confusion },
	{ "blast_door", test_blast_door },
	{ "lock_door", test_lock_door },
	{ NULL, NULL }
};
