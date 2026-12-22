/*
 * monster/move
 * Test monster passability, wandering destinations, Song of Challenge and
 * warning shouts.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-world.h"
#include "init.h"
#include "message.h"
#include "mon-calcs.h"
#include "mon-group.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-msg.h"
#include "mon-util.h"
#include "monster.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "songs.h"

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

static struct chunk *make_cave(int height, int width) {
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
	c->depth = 1;
	return c;
}

static void start(void) {
	character_dungeon = false;
	player->depth = 1;
	cave = make_cave(11, 15);
	player_place(cave, player, loc(3, 5));
}

static void finish(void) {
	wipe_mon_list(cave, player);
	cave_free(cave);
	cave = NULL;
}

static struct monster *add(struct loc grid, const char *name) {
	struct monster_group_info info = { 0, 0 };

	place_new_monster_one(cave, grid, lookup_monster(name), false, true,
						  info, ORIGIN_DROP);
	return square_monster(cave, grid);
}

/* The number of ways out of 100 that a skill beats a difficulty on 1d10s */
static int chance(int skill, int difficulty) {
	int i, j, ways = 0;

	for (i = 1; i <= 10; i++)
		for (j = 1; j <= 10; j++)
			if (i + skill > j + difficulty) ways++;
	return ways;
}

static int test_player_grid(void *state) {
	struct monster *mon;
	bool bash = false;

	start();

	/* Monsters with no blows cannot enter the player's grid */
	mon = add(loc(4, 5), "Alert human thrall");
	eq(monster_entry_chance(cave, mon, player->grid, &bash), 0);
	mon = add(loc(2, 5), "Orc soldier");
	eq(monster_entry_chance(cave, mon, player->grid, &bash), 100);

	finish();
	ok;
}

static int test_sunlight(void *state) {
	struct monster *mon;
	bool bash = false;
	struct loc sun = loc(8, 8);

	start();
	square_set_feat(cave, sun, FEAT_SUNLIGHT);

	/* Light-sensitive and undead monsters avoid sunlight */
	mon = add(loc(7, 8), "Orc soldier");
	eq(monster_entry_chance(cave, mon, sun, &bash), 0);
	mon = add(loc(9, 8), "Wolf");
	eq(monster_entry_chance(cave, mon, sun, &bash), 100);

	finish();
	ok;
}

static int test_tunnel_fleeing(void *state) {
	struct monster *mon;
	bool bash = false;
	struct loc wall = loc(8, 8);

	start();
	square_set_feat(cave, wall, FEAT_GRANITE);
	mon = add(loc(7, 8), "Kemenrauko");
	mon->alertness = ALERTNESS_ALERT;
	mon->stance = STANCE_AGGRESSIVE;
	eq(monster_entry_chance(cave, mon, wall, &bash), 100);

	/* Fleeing tunnellers do not tunnel */
	mon->stance = STANCE_FLEEING;
	eq(monster_entry_chance(cave, mon, wall, &bash), 0);

	finish();
	ok;
}

static int test_warded_doors(void *state) {
	struct monster *mon;
	bool bash = false;
	struct loc door = loc(8, 8);
	int will;

	start();
	mon = add(loc(7, 8), "Orc soldier");
	mon->alertness = ALERTNESS_ALERT;
	will = monster_skill(mon, SKILL_WILL);

	/* Warded doors need a Will check against 20, 25 or 30 */
	square_set_feat(cave, door, FEAT_WARDED);
	eq(monster_entry_chance(cave, mon, door, &bash), chance(will, 20));
	square_set_feat(cave, door, FEAT_WARDED2);
	eq(monster_entry_chance(cave, mon, door, &bash), chance(will, 25));
	square_set_feat(cave, door, FEAT_WARDED3);
	eq(monster_entry_chance(cave, mon, door, &bash), chance(will, 30));

	/* Monsters that pass under doors cannot pass a ward */
	mon = add(loc(9, 8), "Hithrauko");
	mon->alertness = ALERTNESS_ALERT;
	eq(monster_entry_chance(cave, mon, door, &bash), 0);
	square_set_feat(cave, door, FEAT_CLOSED);
	eq(monster_entry_chance(cave, mon, door, &bash), 100);

	finish();
	ok;
}

static int test_adjacent_attackers(void *state) {
	start();

	/* Peaceful monsters do not count as attackers */
	add(loc(4, 5), "Alert human thrall");
	eq(adj_mon_count(player->grid), 0);
	add(loc(2, 5), "Orc soldier");
	eq(adj_mon_count(player->grid), 1);

	finish();
	ok;
}

static int test_wandering(void *state) {
	struct monster *orc, *wolf1, *wolf2;

	start();
	orc = add(loc(10, 2), "Orc soldier");
	wolf1 = add(loc(10, 5), "Wolf");
	wolf2 = add(loc(10, 8), "Wolf");

	/* The placed monster gets its starting distance */
	eq(orc->wandering_dist, z_info->wander_range);

	/* Only smart or shrieking monsters get destinations */
	require(monster_race_wanders(orc->race));
	require(!monster_race_wanders(wolf1->race));
	require(!monster_has_wandering_destination(cave, wolf1));
	monster_group_new_wandering_flow(cave, wolf1, loc(5, 5));
	require(!monster_has_wandering_destination(cave, wolf1));
	monster_group_new_wandering_flow(cave, orc, loc(5, 5));
	require(monster_has_wandering_destination(cave, orc));

	/* Monsters without destinations count as one group */
	require(monster_same_wandering_group(cave, wolf1, wolf2));
	require(!monster_same_wandering_group(cave, orc, wolf1));
	require(monster_same_wandering_group(cave, orc, orc));

	finish();
	ok;
}

static int test_challenge(void *state) {
	struct monster *mon;
	struct flow *flow;

	start();
	flow = &cave->player_noise;
	flow->centre = player->grid;
	update_flow(cave, flow, NULL);
	mon = add(loc(10, 5), "Orc archer");
	mon->stance = STANCE_AGGRESSIVE;
	mon->mana = 10;

	/* Not singing: an ordinary range */
	monster_find_range(mon);
	require(mon->min_range > 0);

	/* An overwhelming Song of Challenge agitates the monster */
	player->song[SONG_MAIN] = lookup_song("Challenge");
	player->state.skill_use[SKILL_SONG] = 1000;
	monster_find_range(mon);
	eq(mon->min_range, 0);
	eq(mon->best_range, 0);
	eq(mon->mana, 0);

	/* Monsters that are not aggressive are unaffected */
	mon->stance = STANCE_CONFIDENT;
	mon->mana = 10;
	monster_find_range(mon);
	require(mon->min_range > 0);

	player->song[SONG_MAIN] = NULL;
	player->state.skill_use[SKILL_SONG] = 0;
	finish();
	ok;
}

static int test_warning(void *state) {
	struct monster *mon;

	start();
	mon = add(loc(10, 5), "Orc soldier");
	mflag_off(mon->mflag, MFLAG_VISIBLE);
	mon->image_race = lookup_monster("Wolf");
	player->timed[TMD_IMAGE] = 10;
	player_resting_set_count(player, 100);
	require(player_is_resting(player));

	/* The shout disturbs, and is the orc's even when hallucinating */
	message_warning(mon);
	show_monster_messages();
	require(!player_is_resting(player));
	require(streq(message_str(0), "You hear a warning shout."));

	player->timed[TMD_IMAGE] = 0;
	finish();
	ok;
}

static int test_stair_destination(void *state) {
	struct monster *orc, *wolf;
	struct monster_group *group;
	struct loc stair = loc(6, 6);
	int i, hits = 0;

	start();
	square_set_feat(cave, stair, FEAT_MORE);
	orc = add(loc(10, 2), "Orc soldier");
	group = monster_group_by_index(cave, orc->group_info.index);

	/* A monster on the stairs does not stop them being a destination */
	wolf = add(stair, "Wolf");
	notnull(wolf);
	for (i = 0; i < 200; i++) {
		group->flow.centre = loc(0, 0);
		monster_group_new_wandering_flow(cave, orc, loc(0, 0));
		if (loc_eq(group->flow.centre, stair)) hits++;
	}
	require(hits > 0);

	/* The player's stairs are never chosen */
	delete_monster(cave, stair);
	monster_swap(player->grid, stair);
	for (i = 0; i < 200; i++) {
		group->flow.centre = loc(0, 0);
		monster_group_new_wandering_flow(cave, orc, loc(0, 0));
		require(!loc_eq(group->flow.centre, stair));
	}

	finish();
	ok;
}

/* Count the messages since the given number that contain the text */
static int count_msgs(uint16_t since, const char *text) {
	int n = 0;
	uint16_t age;

	for (age = 0; age + since < messages_num(); age++) {
		if (strstr(message_str(age), text)) n++;
	}
	return n;
}

/* Zone of Control strikes only when the player moves to a square beside the
 * monster: monster2.c:2071-2076 */
static int test_zone_of_control(void *state) {
	struct monster *mon;
	bool had_zone, had_opp;
	uint16_t before;

	start();
	mon = add(loc(4, 5), "Orc soldier");
	require(mon);
	had_zone = rf_has(mon->race->flags, RF_ZONE);
	had_opp = rf_has(mon->race->flags, RF_OPPORTUNIST);
	rf_on(mon->race->flags, RF_ZONE);
	rf_off(mon->race->flags, RF_OPPORTUNIST);
	mon->alertness = ALERTNESS_ALERT;

	/* Stepping away */
	before = messages_num();
	monster_opportunist_or_zone(player, loc(2, 5));
	eq(count_msgs(before, "zone of control"), 0);

	/* Stepping to a square still beside it */
	player->chp = player->mhp;
	before = messages_num();
	monster_opportunist_or_zone(player, loc(3, 4));
	eq(count_msgs(before, "zone of control"), 1);

	player->chp = player->mhp;
	if (!had_zone) rf_off(mon->race->flags, RF_ZONE);
	if (had_opp) rf_on(mon->race->flags, RF_OPPORTUNIST);
	finish();
	ok;
}

const char *suite_name = "monster/move";
struct test tests[] = {
	{ "player grid", test_player_grid },
	{ "sunlight", test_sunlight },
	{ "tunnel fleeing", test_tunnel_fleeing },
	{ "warded doors", test_warded_doors },
	{ "adjacent attackers", test_adjacent_attackers },
	{ "wandering", test_wandering },
	{ "challenge", test_challenge },
	{ "warning", test_warning },
	{ "stair destination", test_stair_destination },
	{ "zone of control", test_zone_of_control },
	{ NULL, NULL }
};
