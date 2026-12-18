/* player/gates */
/* The Gates of Angband: the map, leaving it, and fighting on its edge. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "cmd-core.h"
#include "combat.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-calcs.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-util.h"
#include "monster.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-path.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"
#include "savefile.h"
#include "target.h"
#include "trap.h"

#define LAST_ROW 32

static void new_gates(void)
{
	player->depth = 0;
	player->on_the_run = true;
	player->escaped = false;
	player->is_dead = false;
	player->upkeep->playing = true;
	player->upkeep->running = 0;
	prepare_next_level(player);
	on_new_level();
}

static bool yes(const char *prompt)
{
	return true;
}

int setup_tests(void **state) {
	set_file_paths();
	init_angband();
#ifdef UNIX
	create_needed_dirs();
#endif
	if (!player_make_simple(NULL, NULL, "Tester")) {
		cleanup_angband();
		return 1;
	}
	get_check_hook = yes;
	return 0;
}

int teardown_tests(void *state) {
	cleanup_angband();
	return 0;
}

/* Remove all monsters, and all traps but those on doors */
static void clear_level(void)
{
	struct loc grid;
	int i;

	for (grid.y = 1; grid.y < cave->height; grid.y++) {
		for (grid.x = 1; grid.x < cave->width - 1; grid.x++) {
			if (square_isplayertrap(cave, grid)) {
				square_destroy_trap(cave, grid);
			}
		}
	}

	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		if (cave_monster(cave, i)->race) delete_monster_idx(cave, i);
	}
}

/* Put the player somewhere */
static void stand_at(int x, int y)
{
	struct loc grid = loc(x, y);

	if (square_monster(cave, grid)) delete_monster(cave, grid);
	if (!loc_eq(player->grid, grid)) monster_swap(player->grid, grid);
	update_view(cave, player);
}

static void command(cmd_code code, int dir)
{
	player->upkeep->energy_use = 0;
	cmdq_push(code);
	cmd_set_arg_direction(cmdq_peek(), "direction", dir);
	cmdq_pop(CTX_GAME);
}

static struct monster *place(const char *name, struct loc grid)
{
	struct monster_group_info info = { 0, 0 };

	if (!place_new_monster_one(cave, grid, lookup_monster(name), false, true,
		info, ORIGIN_DROP)) return NULL;
	square_monster(cave, grid)->alertness = ALERTNESS_VERY_ALERT;
	return square_monster(cave, grid);
}

/* generate.c:3763-3819 */
static int test_map(void *state) {
	int x;

	new_gates();
	eq(cave->height, 33);
	eq(cave->width, 66);
	require(square_isdownstairs(cave, player->grid));
	require(loc_eq(player->grid, loc(32, 4)));

	/* The last row is the last one of the vault, between boundary walls */
	require(square_isperm(cave, loc(0, LAST_ROW)));
	require(square_isperm(cave, loc(65, LAST_ROW)));
	for (x = 1; x < 65; x++) {
		eq(square_isfloor(cave, loc(x, LAST_ROW)), (x >= 18) && (x <= 51));
		require(square_isperm(cave, loc(x, 0)));
	}
	ok;
}

/* cmd1.c:4729-4737: only a step off the map escapes */
static int test_escape(void *state) {
	new_gates();
	clear_level();
	stand_at(35, LAST_ROW - 1);
	command(CMD_WALK, DIR_S);
	require(loc_eq(player->grid, loc(35, LAST_ROW)));
	eq(player->escaped, false);
	command(CMD_WALK, DIR_W);
	require(loc_eq(player->grid, loc(34, LAST_ROW)));
	eq(player->escaped, false);
	command(CMD_WALK, DIR_S);
	eq(player->escaped, true);
	require(streq(player->died_from, "ripe old age"));

	new_gates();
	clear_level();
	stand_at(35, LAST_ROW);
	command(CMD_JUMP, DIR_SE);
	eq(player->escaped, true);

	new_gates();
	clear_level();
	stand_at(35, LAST_ROW);
	command(CMD_RUN, DIR_S);
	eq(player->escaped, true);
	cmdq_flush();
	ok;
}

/* Run until something stops the player */
static void run(int dir)
{
	command(CMD_RUN, dir);
	while (player->upkeep->running && !player->escaped) {
		player->upkeep->energy_use = 0;
		run_step(0);
	}
	cmdq_flush();
}

static int test_run(void *state) {
	/* A run down the hill goes straight off the map */
	new_gates();
	clear_level();
	stand_at(35, LAST_ROW - 4);
	run(DIR_S);
	eq(player->escaped, true);

	/* A run along the edge stays on it */
	new_gates();
	clear_level();
	stand_at(35, LAST_ROW);
	run(DIR_W);
	eq(player->escaped, false);
	eq(player->grid.y, LAST_ROW);
	require(player->grid.x < 35);
	run(DIR_E);
	eq(player->escaped, false);
	eq(player->grid.y, LAST_ROW);
	require(player->grid.x > 35);
	ok;
}

/* Nothing is knocked off the map */
static int test_knock_back(void *state) {
	struct monster *mon;
	int i;

	new_gates();
	clear_level();
	for (i = 0; i < 20; i++) {
		stand_at(35, LAST_ROW);
		require(!knock_back(loc(35, LAST_ROW - 1), player->grid));
		require(loc_eq(player->grid, loc(35, LAST_ROW)));
	}
	stand_at(35, LAST_ROW - 1);
	mon = place("Orc soldier", loc(35, LAST_ROW));
	notnull(mon);
	for (i = 0; i < 20; i++) {
		require(!knock_back(player->grid, mon->grid));
		require(loc_eq(mon->grid, loc(35, LAST_ROW)));
	}

	/* Sideways along the edge is still possible */
	stand_at(35, LAST_ROW);
	delete_monster(cave, mon->grid);
	require(knock_back(loc(36, LAST_ROW), player->grid));
	require(loc_eq(player->grid, loc(34, LAST_ROW)));
	ok;
}

/* Every command and many monsters on the last two rows, for a few hundred
 * turns: nothing looks at a square that does not exist */
static int test_edge_fight(void *state) {
	const char *names[] = { "Orc soldier", "Orc archer", "Wolf", "Cave troll",
		"Easterling warrior", "Twisted bat" };
	const cmd_code codes[] = { CMD_WALK, CMD_JUMP, CMD_RUN, CMD_ALTER,
		CMD_TUNNEL, CMD_OPEN, CMD_CLOSE, CMD_DISARM, CMD_BASH, CMD_HOLD };
	int i, j, fights = 0;

	new_gates();
	player->stat_base[STAT_CON] = 25;
	player->upkeep->update |= PU_BONUS | PU_HP;
	update_stuff(player);
	require(player->mhp > 500);
	for (i = 0; i < 600; i++) {
		cmd_code code = codes[i % N_ELEMENTS(codes)];
		bool moves = (code == CMD_WALK) || (code == CMD_JUMP) ||
			(code == CMD_RUN);
		int dir = cycle[randint0(8)];

		if (i % 60 == 0) {
			new_gates();
			stand_at(30 + randint0(10), LAST_ROW);
			for (j = 0; j < 14; j++) {
				struct monster *mon;
				struct loc grid = loc(24 + randint0(22),
					LAST_ROW - randint0(3));
				if (loc_eq(grid, player->grid) ||
					square_monster(cave, grid)) continue;
				mon = place(names[randint0(N_ELEMENTS(names))], grid);
				if (mon && one_in_(4)) mon->morale = -300;
				if (mon && one_in_(6)) mon->m_timed[MON_TMD_CONF] = 20;
			}
		}

		/* Leaving is tested above */
		if (moves && (player->grid.y == LAST_ROW) &&
			((dir == DIR_S) || (dir == DIR_SE) || (dir == DIR_SW))) {
			dir = DIR_N;
		}
		memset(player->stat_drain, 0, sizeof(player->stat_drain));
		player->upkeep->update |= PU_BONUS | PU_HP;
		update_stuff(player);
		player->chp = player->mhp;
		player->timed[TMD_STUN] = 0;
		player->timed[TMD_CONFUSED] = 0;
		player->timed[TMD_AFRAID] = 0;
		command(code, dir);
		player->upkeep->running = 0;
		cmdq_flush();
		eq(player->escaped, false);
		eq(player->is_dead, false);
		for (j = 1; j < cave_monster_max(cave); j++) {
			if (!cave_monster(cave, j)->race) continue;
			cave_monster(cave, j)->energy = z_info->move_energy;
			fights++;
		}
		notice_stuff(player);
		handle_stuff(player);
		monsters_hear(true, true, 0);
		process_monsters(0);
		update_flow(cave, &cave->player_noise, NULL);
		require(square_in_bounds(cave, player->grid));
	}
	require(fights > 1000);
	ok;
}

/* Give every monster a turn as a monster in flight */
static void all_flee(void)
{
	int i;

	for (i = 1; i < cave_monster_max(cave); i++) {
		struct monster *mon = cave_monster(cave, i);

		if (!mon->race) continue;
		mon->energy = z_info->move_energy;
		mon->tmp_morale = -300;
		calc_morale(mon);
		calc_stance(mon);
	}
	notice_stuff(player);
	handle_stuff(player);
	process_monsters(0);
}

/* Monsters on the last row run from a player up the hill: the direction
 * straight away from the player leads off the map */
static int test_edge_flight(void *state) {
	const char *names[] = { "Orc soldier", "Orc archer", "Wolf", "Cave troll",
		"Easterling warrior", "Twisted bat" };
	int i, j, bout;

	player->stat_base[STAT_CON] = 25;
	player->upkeep->update |= PU_BONUS | PU_HP;
	update_stuff(player);

	for (bout = 0; bout < 20; bout++) {
		new_gates();
		clear_level();
		stand_at(35, LAST_ROW - 5);

		/* One monster in half of the bouts, a crowd in the others */
		notnull(place("Orc soldier", loc(40, LAST_ROW)));
		for (j = 0; (bout % 2) && (j < 11); j++) {
			struct loc grid = loc(22 + randint0(26), LAST_ROW);

			if (square_monster(cave, grid)) continue;
			place(names[randint0(N_ELEMENTS(names))], grid);
		}
		for (i = 0; i < 10; i++) {
			player->chp = player->mhp;
			all_flee();
			eq(player->is_dead, false);
		}
	}
	ok;
}

/* What is left of an interrupted travel does not lead a run off the map */
static int test_stale_path(void *state) {
	struct loc grid;
	int steps;

	for (steps = 2; steps <= 3; steps++) {
		int i;

		new_gates();
		clear_level();
		stand_at(35, LAST_ROW - 6);
		for (grid.y = LAST_ROW - 7; grid.y <= LAST_ROW; grid.y++) {
			for (grid.x = 24; grid.x < 46; grid.x++) {
				square_mark(cave, grid);
			}
		}
		cmdq_push(CMD_PATHFIND);
		cmd_set_arg_point(cmdq_peek(), "point", loc(35, LAST_ROW - 1));
		cmdq_pop(CTX_GAME);
		disturb(player, false);
		for (i = 0; i < steps; i++) command(CMD_WALK, DIR_S);
		run(DIR_S);
		eq(player->escaped, true);
	}
	ok;
}

/* After an interrupted travel, a run in a direction goes that way, not
 * along the rest of the old path */
static int test_stale_path_run(void *state) {
	struct loc grid;
	int y;

	new_gates();
	clear_level();
	stand_at(35, LAST_ROW - 6);
	for (grid.y = LAST_ROW - 7; grid.y <= LAST_ROW; grid.y++) {
		for (grid.x = 24; grid.x < 46; grid.x++) {
			square_mark(cave, grid);
		}
	}
	cmdq_push(CMD_PATHFIND);
	cmd_set_arg_point(cmdq_peek(), "point", loc(35, LAST_ROW - 1));
	cmdq_pop(CTX_GAME);
	disturb(player, false);
	y = player->grid.y;
	command(CMD_RUN, DIR_W);
	eq(player->upkeep->running_withpathfind, false);
	while (player->upkeep->running && !player->escaped) {
		player->upkeep->energy_use = 0;
		run_step(0);
		eq(player->grid.y, y);
	}
	cmdq_flush();
	eq(player->grid.y, y);
	require(player->grid.x < 35);
	ok;
}

/* The field of fire includes the last row (cave.c update_view), but no
 * projection path enters it (project_path) */
static int test_edge_fire(void *state) {
	struct monster *mon;
	struct loc from = loc(34, LAST_ROW);

	/* Standing on it, everything else in view can be shot at */
	new_gates();
	clear_level();
	stand_at(from.x, from.y);
	require(square_isfire(cave, loc(34, LAST_ROW - 5)));
	require(square_isfire(cave, loc(40, LAST_ROW - 2)));
	require(square_isfire(cave, loc(29, LAST_ROW - 1)));
	require(square_isfire(cave, loc(39, LAST_ROW)));
	require(projectable(cave, from, loc(40, LAST_ROW - 2), PROJECT_NONE));
	require(projectable(cave, from, loc(29, LAST_ROW - 1), PROJECT_NONE));
	require(!projectable(cave, from, loc(39, LAST_ROW), PROJECT_NONE));
	require(!projectable(cave, loc(39, LAST_ROW), from, PROJECT_NONE));
	mon = place("Orc soldier", loc(40, LAST_ROW - 2));
	notnull(mon);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	require(target_able(mon));

	/* A monster on it can shoot up at the player, not the other way */
	from.y--;
	stand_at(from.x, from.y);
	require(square_isfire(cave, loc(39, LAST_ROW)));
	require(projectable(cave, loc(39, LAST_ROW), from, PROJECT_NONE));
	require(!projectable(cave, from, loc(39, LAST_ROW), PROJECT_NONE));
	ok;
}

/* An ally of a unique on the last row is looked for on the map only */
static int test_edge_friend(void *state) {
	struct monster_group_info info = { 0, 0 };
	struct monster_race *race = lookup_monster("Balcmeg, the Relentless");

	new_gates();
	clear_level();
	stand_at(35, LAST_ROW - 6);
	require(rf_has(race->flags, RF_UNIQUE_FRIEND));
	require(place_new_monster(cave, loc(35, LAST_ROW), race, false, true, info,
		ORIGIN_DROP));
	notnull(square_monster(cave, loc(35, LAST_ROW)));
	ok;
}

/* A leap that a monster has turned towards the edge (by changing places
 * with the player in the air) ends where the player is */
static int test_edge_leap(void *state) {
	new_gates();
	clear_level();
	stand_at(35, LAST_ROW);
	player->previous_action[1] = DIR_S;
	player->upkeep->leaping = true;
	player->upkeep->knocked_back = false;
	cmdq_push(CMD_LEAP);
	cmdq_pop(CTX_GAME);
	eq(player->upkeep->leaping, false);
	eq(player->escaped, false);
	require(loc_eq(player->grid, loc(35, LAST_ROW)));
	ok;
}

/* An object on the last row is still there after saving and loading */
static int test_edge_object(void *state) {
	struct loc grid = loc(36, LAST_ROW);
	struct object *obj = object_new();
	bool note = false;

	new_gates();
	clear_level();
	object_prep(obj, lookup_kind(TV_SWORD, lookup_sval(TV_SWORD, "Dagger")),
		0, RANDOMISE);
	obj->number = 1;
	require(floor_carry(cave, grid, obj, &note));
	require(savefile_save("TestGates"));

	play_again = true;
	wipe_mon_list(cave, player);
	cleanup_angband();
	init_angband();
	play_again = false;
	require(savefile_load("TestGates", false));
	file_delete("TestGates");
	eq(cave->height, LAST_ROW + 1);
	notnull(square_object(cave, grid));
	ok;
}

const char *suite_name = "player/gates";
struct test tests[] = {
	{ "map", test_map },
	{ "escape", test_escape },
	{ "run", test_run },
	{ "knock back", test_knock_back },
	{ "edge fight", test_edge_fight },
	{ "edge flight", test_edge_flight },
	{ "stale path", test_stale_path },
	{ "stale path run", test_stale_path_run },
	{ "edge fire", test_edge_fire },
	{ "edge friend", test_edge_friend },
	{ "edge leap", test_edge_leap },
	{ "edge object", test_edge_object },
	{ NULL, NULL }
};
