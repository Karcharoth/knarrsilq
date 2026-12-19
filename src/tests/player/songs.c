/* player/songs */
/* The player's songs (Sil-Q spells1.c sing, change_song, sing_song_of_*). */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-event.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "songs.h"

static char msgs[8][256];
static int n_msg;
static int last_dd, last_ds, last_dam;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (data->message.msg && n_msg < 8) {
		my_strcpy(msgs[n_msg], data->message.msg, sizeof(msgs[0]));
	}
	n_msg++;
}

static void damage_handler(game_event_type type, game_event_data *data,
		void *user)
{
	last_dd = data->combat_damage.dd;
	last_ds = data->combat_damage.ds;
	last_dam = data->combat_damage.dam;
}

static bool always_yes(const char *prompt)
{
	return true;
}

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
	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	get_check_hook = always_yes;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	event_add_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	event_remove_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static void reset_msgs(void)
{
	n_msg = 0;
	memset(msgs, 0, sizeof(msgs));
}

static void give_ability(int skill, const char *name)
{
	struct ability *ability = lookup_ability(skill, name);

	add_ability(&player->abilities, ability);
	locate_ability(player->abilities, ability)->active = true;
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
}

static void stop_singing(void)
{
	player->song[SONG_MAIN] = NULL;
	player->song[SONG_MINOR] = NULL;
	player->song_duration = 0;
}

/* Removed songs are gone; record values from Sil-Q xtra1.c ability_bonus,
 * xtra1.c player noise and spells1.c sing */
static int test_song_data(void *state) {
	struct song *s;

	null(lookup_song("Aule"));
	null(lookup_song("Este"));
	null(lookup_song("Sharpness"));

	s = lookup_song("Slaying");
	notnull(s);
	eq(s->bonus_mult, 2);
	eq(s->bonus_div, 1);
	eq(s->noise, 8);
	require(!s->extend);
	eq(s->cost, 1);

	s = lookup_song("Staying");
	notnull(s);
	eq(s->bonus_div, 2);
	eq(s->noise, 8);

	s = lookup_song("Mastery");
	notnull(s);
	eq(s->cost, 2);
	require(!s->extend);

	s = lookup_song("Challenge");
	notnull(s);
	eq(s->noise, 12);
	require(s->extend);
	eq(s->bonus_mult, 1);
	eq(s->bonus_div, 1);

	s = lookup_song("Delvings");
	notnull(s);
	eq(s->noise, 4);
	require(s->extend);

	s = lookup_song("Staunching");
	notnull(s);
	eq(s->noise, 4);
	require(!s->extend);

	s = lookup_song("Thresholds");
	notnull(s);
	eq(s->noise, 4);
	require(s->extend);
	ok;
}

/* Slaying score is twice Song skill, halved first as a minor theme */
static int test_slaying_bonus(void *state) {
	struct song *slaying = lookup_song("Slaying");

	stop_singing();
	player->song[SONG_MAIN] = slaying;
	eq(song_bonus(player, 13, slaying), 26);
	player->song[SONG_MAIN] = lookup_song("Staying");
	player->song[SONG_MINOR] = slaying;
	eq(song_bonus(player, 13, slaying), 12);
	eq(song_bonus(player, 13, lookup_song("Staying")), 6);
	stop_singing();
	eq(song_bonus(player, 13, slaying), 0);
	ok;
}

/* Re-choosing the main song: "already singing" with no minor theme, ends
 * the minor theme otherwise; stopping ends both themes; minor-theme
 * phrases (spells1.c change_song) */
static int test_change_song(void *state) {
	struct song *staying = lookup_song("Staying");
	struct song *trees = lookup_song("the Trees");
	struct song *elbereth = lookup_song("Elbereth");

	stop_singing();
	reset_msgs();
	player_change_song(player, staying, false);
	ptreq(player->song[SONG_MAIN], staying);
	require(streq(msgs[0],
		"You begin a song about the courage of great heroes past."));

	/* Same song, no Woven Themes */
	reset_msgs();
	player_change_song(player, staying, false);
	ptreq(player->song[SONG_MAIN], staying);
	require(streq(msgs[0], "You were already singing that."));

	/* Same song, with Woven Themes */
	give_ability(SKILL_SONG, "Woven Themes");
	reset_msgs();
	player_change_song(player, staying, false);
	ptreq(player->song[SONG_MAIN], staying);
	null(player->song[SONG_MINOR]);
	require(streq(msgs[0], "You were already singing that."));

	/* Add, then end, a minor theme */
	reset_msgs();
	player_change_song(player, trees, false);
	ptreq(player->song[SONG_MINOR], trees);
	require(streq(msgs[0],
		"You add a minor theme about the Two Trees of Valinor."));
	require(streq(msgs[1], "A memory of their light wells up around you."));
	reset_msgs();
	player_change_song(player, staying, false);
	ptreq(player->song[SONG_MAIN], staying);
	null(player->song[SONG_MINOR]);
	require(streq(msgs[0], "You end your minor theme."));

	/* Elbereth's minor-theme phrase */
	reset_msgs();
	player_change_song(player, elbereth, false);
	require(streq(msgs[0], "You add a minor theme about the Queen of the Stars."));
	reset_msgs();
	player_change_song(player, trees, false);
	require(streq(msgs[0],
		"You change your minor theme to one about the Two Trees of Valinor."));
	player_change_song(player, elbereth, false);
	reset_msgs();
	player_change_song(player, staying, false);
	player_change_song(player, trees, false);
	reset_msgs();
	player_change_song(player, elbereth, false);
	require(streq(msgs[0],
		"You change your minor theme to one about the Queen of the Stars."));

	/* Stopping ends both themes */
	reset_msgs();
	player_change_song(player, NULL, false);
	null(player->song[SONG_MAIN]);
	null(player->song[SONG_MINOR]);
	require(streq(msgs[0], "You end your song."));
	stop_singing();
	ok;
}

/* Mastery costs 2 voice a turn, Elbereth 1 (spells1.c sing) */
static int test_mastery_cost(void *state) {
	give_ability(SKILL_SONG, "Song of Mastery");
	give_ability(SKILL_SONG, "Song of Elbereth");
	give_ability(SKILL_SONG, "Woven Themes");
	stop_singing();
	player->song[SONG_MAIN] = lookup_song("Mastery");
	player->csp = 20;
	player_sing(player);
	eq(player->csp, 18);
	player->song[SONG_MINOR] = lookup_song("Elbereth");
	player_sing(player);
	eq(player->csp, 15);
	stop_singing();
	ok;
}

/* Staunching stops bleeding and heals score/12 a turn, with the remainder
 * spread over a 12-turn cycle (spells1.c sing) */
static int test_staunching(void *state) {
	int i, gained = 0;

	give_ability(SKILL_SONG, "Song of Staunching");
	stop_singing();
	player->song[SONG_MAIN] = lookup_song("Staunching");
	player->state.skill_use[SKILL_SONG] = 6;
	player->mhp = 100;
	player->chp = 10;
	player->csp = 100;
	(void)player_set_timed(player, TMD_CUT, 20, false, false);
	reset_msgs();
	for (i = 0; i < 12; i++) {
		int old = player->chp;
		player->state.skill_use[SKILL_SONG] = 6;
		player_sing(player);
		gained += player->chp - old;
	}
	eq(player->timed[TMD_CUT], 0);
	require(streq(msgs[0], "The bleeding stops."));
	eq(gained, 6);

	/* Score 12: one a turn */
	gained = 0;
	for (i = 0; i < 12; i++) {
		int old = player->chp;
		player->state.skill_use[SKILL_SONG] = 12;
		player_sing(player);
		gained += player->chp - old;
	}
	eq(gained, 12);
	stop_singing();
	player->chp = player->mhp;
	ok;
}

/* Becoming afraid ends the Song of Challenge (xtra2.c set_afraid) */
static int test_fear_ends_challenge(void *state) {
	stop_singing();
	(void)player_clear_timed(player, TMD_AFRAID, false, false);
	player->song[SONG_MAIN] = lookup_song("Challenge");
	reset_msgs();
	(void)player_set_timed(player, TMD_AFRAID, 10, true, false);
	null(player->song[SONG_MAIN]);
	require(streq(msgs[0], "You are terrified!"));
	require(streq(msgs[1], "You end your song."));
	(void)player_clear_timed(player, TMD_AFRAID, false, false);

	/* Other songs continue */
	player->song[SONG_MAIN] = lookup_song("Staying");
	(void)player_set_timed(player, TMD_AFRAID, 10, true, false);
	ptreq(player->song[SONG_MAIN], lookup_song("Staying"));
	(void)player_clear_timed(player, TMD_AFRAID, false, false);
	stop_singing();
	ok;
}

/* A critical hit while singing Slaying kills a monster with hp at most the
 * Slaying score (cmd1.c py_attack_aux) */
static int test_slaying_kill(void *state) {
	struct loc target = loc_sum(player->grid, loc(1, 0));
	struct monster *mon;
	int y, x, tries;
	bool killed = false;

	for (y = -2; y <= 2; y++) {
		for (x = -2; x <= 2; x++) {
			struct loc grid = loc_sum(player->grid, loc(x, y));
			if (square_monster(cave, grid)) delete_monster(cave, grid);
			if (!loc_eq(grid, player->grid)) {
				square_set_feat(cave, grid, FEAT_FLOOR);
			}
		}
	}
	stop_singing();
	player->song[SONG_MAIN] = lookup_song("Slaying");
	for (tries = 0; tries < 20 && !killed; tries++) {
		mon = t_add_monster(cave, target, "Wolf");
		require(mon);
		mon->hp = 50;
		mon->maxhp = 30000;
		player->state.skill_use[SKILL_MELEE] = 200;
		player->state.skill_use[SKILL_SONG] = 25;
		reset_msgs();
		py_attack_real(player, target, ATT_MAIN);
		if (!square_monster(cave, target)) {
			int i;
			for (i = 0; i < 8; i++) {
				if (prefix(msgs[i], "Your song soars as ") &&
					suffix(msgs[i], " falls before you.")) {
					killed = true;
				}
			}
			require(killed);
			eq(last_dd, 0);
			eq(last_ds, 0);
			eq(last_dam, 50);
		} else {
			delete_monster(cave, target);
		}
	}
	require(killed);
	stop_singing();
	ok;
}

/* The savefile stores song numbers, so they must not change when the game
 * data is loaded again, as it is after the tutorial or a death */
static int test_numbers_after_restart(void *state) {
	char names[32][32];
	struct song *s;
	int i, n = 0;

	for (s = songs; s; s = s->next) {
		require(n < 32);
		require(s->index >= 1 && s->index < 32);
		my_strcpy(names[n++], s->name, sizeof(names[0]));
	}
	for (i = 0; i < n; i++) eq(lookup_song(names[i])->index, n - i);

	wipe_mon_list(cave, player);
	play_again = true;
	cleanup_angband();
	play_again = false;
	eq(setup_tests(NULL), 0);

	for (i = 0; i < n; i++) {
		s = lookup_song(names[i]);
		notnull(s);
		eq(s->index, n - i);
		ptreq(song_by_idx(n - i), s);
	}
	ok;
}

const char *suite_name = "player/songs";
struct test tests[] = {
	{ "song data", test_song_data },
	{ "slaying bonus", test_slaying_bonus },
	{ "change song", test_change_song },
	{ "mastery cost", test_mastery_cost },
	{ "staunching", test_staunching },
	{ "fear ends challenge", test_fear_ends_challenge },
	{ "slaying kill", test_slaying_kill },
	{ "numbers after restart", test_numbers_after_restart },
	{ NULL, NULL }
};
