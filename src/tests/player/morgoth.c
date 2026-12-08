/* player/morgoth */
/* Morgoth's anger levels and their restoration from the player's record. */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "mon-util.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-quest.h"

static struct monster_race *morgoth;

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
	morgoth = lookup_monster("Morgoth, Lord of Darkness");
	return morgoth ? 0 : 1;
}

int teardown_tests(void *state) {
	cleanup_angband();
	return 0;
}

static void clear_anger(void)
{
	player->morgoth_state = 0;
	player->morgoth_crown_anger = false;
	mark_artifact_created(lookup_artifact_name("of Morgoth"), false);
	reset_morgoth(player);
}

static int test_data_values(void *state) {
	clear_anger();
	eq(morgoth->evn, 20);
	eq(morgoth->pd, 5);
	eq(morgoth->light, 7);
	eq(morgoth->wil, 25);
	eq(morgoth->per, 10);
	eq(morgoth->blow[0].dice.base, 20);
	eq(morgoth->blow[0].dice.dice, 6);
	eq(morgoth->song, 25);
	ok;
}

static int test_levels(void *state) {
	clear_anger();
	anger_morgoth(player, 1);
	eq(player->morgoth_state, 1);
	eq(morgoth->evn, 22);
	eq(morgoth->light, 0);
	eq(morgoth->per, 15);
	eq(morgoth->wil, 25);
	anger_morgoth(player, 2);
	eq(morgoth->blow[0].dice.base, 30);
	eq(morgoth->blow[0].dice.dice, 7);
	eq(morgoth->wil, 30);
	eq(morgoth->song, 30);
	eq(morgoth->per, 20);
	eq(morgoth->evn, 25);
	anger_morgoth(player, 3);
	eq(morgoth->pd, 7);
	eq(morgoth->wil, 35);
	eq(morgoth->per, 25);
	eq(morgoth->evn, 25);
	anger_morgoth(player, 4);
	eq(morgoth->evn, 30);
	eq(morgoth->blow[0].dice.base, 40);
	eq(morgoth->blow[0].dice.dice, 8);
	eq(morgoth->wil, 40);
	eq(morgoth->song, 40);
	eq(morgoth->per, 30);
	eq(player->morgoth_state, 4);
	ok;
}

/* Lower or repeated levels do nothing; skipped levels are not filled in */
static int test_skips(void *state) {
	clear_anger();
	anger_morgoth(player, 2);
	anger_morgoth(player, 1);
	eq(player->morgoth_state, 2);
	eq(player->morgoth_crown_anger, false);
	eq(morgoth->light, 7);
	eq(morgoth->evn, 25);
	anger_morgoth(player, 5);
	eq(player->morgoth_state, 2);
	ok;
}

/* A reload gives back exactly what was there */
static int test_reset(void *state) {
	clear_anger();
	anger_morgoth(player, 1);
	anger_morgoth(player, 2);
	anger_morgoth(player, 3);
	mark_artifact_created(lookup_artifact_name("of Morgoth"), true);
	reset_morgoth(player);
	eq(morgoth->evn, 25);
	eq(morgoth->pd, 7);
	eq(morgoth->light, 0);
	eq(morgoth->wil, 35);
	eq(morgoth->per, 25);
	eq(morgoth->song, 35);
	eq(morgoth->blow[0].dice.base, 30);

	/* Crown lost after the anger: light still goes */
	player->morgoth_state = 2;
	player->morgoth_crown_anger = false;
	reset_morgoth(player);
	eq(morgoth->light, 0);
	eq(morgoth->evn, 25);
	eq(morgoth->pd, 5);

	clear_anger();
	eq(morgoth->light, 7);
	eq(morgoth->wil, 25);
	ok;
}

const char *suite_name = "player/morgoth";
struct test tests[] = {
	{ "data values", test_data_values },
	{ "levels", test_levels },
	{ "skips", test_skips },
	{ "reset", test_reset },
	{ NULL, NULL }
};
