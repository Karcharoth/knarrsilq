/*
 * monster/perception
 * Test monster alertness, stance and noise flow.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-world.h"
#include "init.h"
#include "mon-attack.h"
#include "mon-calcs.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-util.h"
#include "monster.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-util.h"
#include "message.h"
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

static struct monster *add_special(struct loc grid, const char *name) {
	struct monster_group_info info = { 0, 0 };

	place_new_monster_one(cave, grid, lookup_monster(name), false, true,
						  info, ORIGIN_DROP);
	return square_monster(cave, grid);
}

static int test_thrall_alertness(void *state) {
	struct monster *mon;

	start();

	/* Dejected thralls wake, but no further than unwary */
	mon = add_special(loc(10, 2), "Dejected human thrall");
	notnull(mon);
	mon->alertness = ALERTNESS_MIN;
	mon->skip_next_turn = false;
	set_alertness(mon, ALERTNESS_MAX);
	eq(mon->alertness, ALERTNESS_UNWARY);
	require(!mon->skip_next_turn);
	set_alertness(mon, ALERTNESS_ALERT);
	eq(mon->alertness, ALERTNESS_UNWARY);
	set_alertness(mon, ALERTNESS_UNWARY - 5);
	eq(mon->alertness, ALERTNESS_UNWARY - 5);

	mon = add_special(loc(10, 4), "Dejected elven thrall");
	notnull(mon);
	mon->alertness = ALERTNESS_MIN;
	set_alertness(mon, ALERTNESS_MAX);
	eq(mon->alertness, ALERTNESS_UNWARY);

	/* Alert thralls are not capped */
	mon = add_special(loc(10, 6), "Alert human thrall");
	notnull(mon);
	mon->alertness = ALERTNESS_MIN;
	set_alertness(mon, ALERTNESS_MAX);
	eq(mon->alertness, ALERTNESS_MAX);

	finish();
	ok;
}

static int test_morgoth_sleep_order(void *state) {
	struct monster *mon;

	start();
	mon = add_special(loc(10, 5), "Morgoth, Lord of Darkness");
	notnull(mon);
	mflag_off(mon->mflag, MFLAG_VISIBLE);
	mon->alertness = ALERTNESS_ALERT;
	set_alertness(mon, ALERTNESS_MIN);
	require(streq(message_str(1), "It falls asleep."));
	require(streq(message_str(0),
		"His crown slips from off his brow and falls to the ground nearby."));

	finish();
	ok;
}

static int test_unseen_wake_no_disturb(void *state) {
	struct monster *mon;

	start();
	mon = t_add_monster(cave, loc(10, 2), "Orc soldier");
	mflag_off(mon->mflag, MFLAG_VISIBLE);
	player_resting_set_count(player, 100);
	require(player_is_resting(player));

	/* An unseen monster waking does not stop the rest */
	mon->alertness = ALERTNESS_MIN;
	set_alertness(mon, ALERTNESS_UNWARY);
	require(player_is_resting(player));
	mon->alertness = ALERTNESS_MIN;
	set_alertness(mon, ALERTNESS_MAX);
	require(player_is_resting(player));

	/* A seen one does */
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	mon->alertness = ALERTNESS_MIN;
	set_alertness(mon, ALERTNESS_UNWARY);
	require(!player_is_resting(player));

	player_resting_cancel(player, false);
	finish();
	ok;
}

static int test_fearless_aggravated(void *state) {
	struct monster *mon;
	struct monster_race race;
	struct monster_race *old;

	start();
	mon = t_add_monster(cave, loc(10, 2), "Orc soldier");
	old = mon->race;
	race = *old;
	rf_on(race.flags, RF_NO_FEAR);
	rf_off(race.flags, RF_MINDLESS);
	rf_off(race.flags, RF_TROLL);
	mon->race = &race;
	mon->alertness = ALERTNESS_ALERT;
	mon->tmp_morale = 0;
	mflag_off(mon->mflag, MFLAG_AGGRESSIVE);

	/* Broken morale: confident without aggravation */
	player->state.flags[OF_AGGRAVATE] = 0;
	mon->stance = STANCE_CONFIDENT;
	mon->morale = -10;
	calc_stance(mon);
	eq(mon->stance, STANCE_CONFIDENT);

	/* Aggressive with it; a tracked monster's bar is redrawn (WP117-009) */
	player->state.flags[OF_AGGRAVATE] = 1;
	mon->morale = -10;
	player->upkeep->health_who = mon;
	player->upkeep->redraw &= ~(PR_HEALTH);
	calc_stance(mon);
	eq(mon->stance, STANCE_AGGRESSIVE);
	require(player->upkeep->redraw & PR_HEALTH);
	player->upkeep->health_who = NULL;

	/* Mindless monsters are aggressive anyway */
	rf_on(race.flags, RF_MINDLESS);
	mon->morale = -10;
	calc_stance(mon);
	eq(mon->stance, STANCE_AGGRESSIVE);

	player->state.flags[OF_AGGRAVATE] = 0;
	mon->race = old;
	finish();
	ok;
}

static int test_noise_through_door(void *state) {
	struct loc grid;
	struct flow *flow;

	start();

	/* A wall at x = 5 with a closed door at (5, 5) */
	for (grid.y = 1; grid.y < cave->height - 1; grid.y++) {
		grid.x = 5;
		square_set_feat(cave, grid, FEAT_GRANITE);
	}
	square_set_feat(cave, loc(5, 5), FEAT_CLOSED);

	flow = &cave->player_noise;
	flow->centre = loc(4, 5);
	update_flow(cave, flow, NULL);
	eq(flow_dist(*flow, loc(3, 5)), 1);
	eq(flow_dist(*flow, loc(2, 5)), 2);
	eq(flow_dist(*flow, loc(5, 5)), 6);
	eq(flow_dist(*flow, loc(6, 5)), 7);
	eq(flow_dist(*flow, loc(7, 5)), 8);
	eq(flow_dist(*flow, loc(6, 6)), 7);
	eq(flow_dist(*flow, loc(7, 7)), 8);

	finish();
	ok;
}

static int test_doors_hold_no_scent(void *state) {
	require(feat_is_no_scent(FEAT_CLOSED));
	require(feat_is_no_scent(FEAT_SECRET));
	require(!feat_is_no_scent(FEAT_OPEN));
	require(!feat_is_no_scent(FEAT_BROKEN));
	require(!feat_is_no_scent(FEAT_FLOOR));
	ok;
}

/* Morgoth only remembers his Song of Piercing if he is seen to begin it
 * (Sil-Q spells1.c song_of_piercing); Binding is always remembered */
static int test_unseen_piercing(void *state) {
	struct monster *mon;
	struct song *piercing = lookup_song("Piercing");
	int i;

	start();
	mon = add_special(loc(10, 5), "Morgoth, Lord of Darkness");
	notnull(mon);
	cave->player_noise.centre = player->grid;
	update_flow(cave, &cave->player_noise, NULL);
	mflag_off(mon->mflag, MFLAG_VISIBLE);

	/* Unseen, he begins it afresh each time, and it costs him nothing */
	mon->mana = z_info->mana_cost;
	for (i = 0; i < 20; i++) {
		make_ranged_attack_spell(mon, RSF_SNG_PIERCE);
		null(mon->song);
		eq(mon->mana, z_info->mana_cost);
		require(!strstr(message_str(0), "begins a song") &&
			!strstr(message_str(1), "begins a song"));
	}

	/* An unseen start leaves another song in place */
	make_ranged_attack_spell(mon, RSF_SNG_BIND);
	ptreq(mon->song, lookup_song("Binding"));
	make_ranged_attack_spell(mon, RSF_SNG_PIERCE);
	ptreq(mon->song, lookup_song("Binding"));

	/* Seen, he remembers it, and still does when he is out of sight */
	mon->song = NULL;
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	make_ranged_attack_spell(mon, RSF_SNG_PIERCE);
	ptreq(mon->song, piercing);
	mflag_off(mon->mflag, MFLAG_VISIBLE);
	make_ranged_attack_spell(mon, RSF_SNG_PIERCE);
	ptreq(mon->song, piercing);

	finish();
	ok;
}

const char *suite_name = "monster/perception";
struct test tests[] = {
	{ "thrall_alertness", test_thrall_alertness },
	{ "morgoth_sleep_order", test_morgoth_sleep_order },
	{ "unseen_wake_no_disturb", test_unseen_wake_no_disturb },
	{ "fearless_aggravated", test_fearless_aggravated },
	{ "noise_through_door", test_noise_through_door },
	{ "doors_hold_no_scent", test_doors_hold_no_scent },
	{ "unseen_piercing", test_unseen_piercing },
	{ NULL, NULL }
};
