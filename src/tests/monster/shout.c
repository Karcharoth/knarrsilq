/*
 * monster/shout
 * Test the warnings and pursuit cries of one monster and of several.  Those
 * of one monster are from Sil-Q's melee2.c (warning_message and
 * pursuit_message).
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-world.h"
#include "init.h"
#include "mon-move.h"
#include "message.h"
#include "mon-make.h"
#include "mon-msg.h"
#include "mon-util.h"
#include "monster.h"
#include "player-birth.h"
#include "player-util.h"

int setup_tests(void **state) {
	struct loc grid;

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
	character_dungeon = false;
	player->depth = 1;
	cave = cave_new(11, 15);
	for (grid.y = 0; grid.y < 11; grid.y++) {
		for (grid.x = 0; grid.x < 15; grid.x++) {
			square_set_feat(cave, grid, (grid.y == 0 || grid.x == 0 ||
				grid.y == 10 || grid.x == 14) ? FEAT_PERM : FEAT_FLOOR);
		}
	}
	cave->depth = 1;
	player_place(cave, player, loc(3, 5));
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cave_free(cave);
	cave = NULL;
	cleanup_angband();
	return 0;
}

struct shout {
	const char *race;
	int code;
	const char *one;
	const char *several;
};

/* Have monsters of one race shout together and check what is shown */
static bool check_shout(const struct shout *s, int number)
{
	bool visible = (s->code == MON_MSG_WARN_VIS) ||
		(s->code == MON_MSG_WARN_VIS_SIL) || (s->code == MON_MSG_PURSUE_VIS);
	const char *text = (number == 1) ? s->one : s->several;
	const char *shown;
	size_t len = strlen(text);
	int i;

	for (i = 0; i < number; i++) {
		struct monster *mon = t_add_monster(cave, loc(8, 2 + 2 * i), s->race);

		if (visible) {
			mflag_on(mon->mflag, MFLAG_VISIBLE);
		} else {
			mflag_off(mon->mflag, MFLAG_VISIBLE);
		}
		add_monster_message(mon, s->code, false);
	}
	show_monster_messages();
	for (i = 0; i < number; i++) delete_monster(cave, loc(8, 2 + 2 * i));

	shown = message_str(0);
	if (!visible) return streq(shown, text);
	if (strlen(shown) <= len) return false;
	if (shown[strlen(shown) - len - 1] != ' ') return false;
	if (!streq(shown + strlen(shown) - len, text)) return false;
	return prefix(shown, (number == 1) ? "The " : "3 ");
}

static int test_warnings(void *state) {
	const struct shout shouts[] = {
		{ "Orc soldier", MON_MSG_WARN_VIS_SIL, "shouts a muffled warning.",
			"shout a muffled warning." },
		{ "Orc soldier", MON_MSG_WARN_INVIS_SIL,
			"You hear a muffled warning shout.",
			"You hear several muffled warning shouts." },
		{ "Orc soldier", MON_MSG_WARN_VIS, "shouts a warning.",
			"shout a warning." },
		{ "Orc soldier", MON_MSG_WARN_INVIS, "You hear a warning shout.",
			"You hear several warning shouts." },
		{ "Young cold-drake", MON_MSG_WARN_VIS_SIL, "lets out a muffled roar.",
			"let out a muffled roar." },
		{ "Young cold-drake", MON_MSG_WARN_INVIS_SIL, "You hear a muffled roar.",
			"You hear several muffled roars." },
		{ "Young cold-drake", MON_MSG_WARN_VIS, "roars in anger.",
			"roar in anger." },
		{ "Young cold-drake", MON_MSG_WARN_INVIS, "You hear a loud roar.",
			"You hear several loud roars." },
		{ "Cave troll", MON_MSG_WARN_VIS_SIL, "lets out a muffled grunt.",
			"let out a muffled grunt." },
		{ "Cave troll", MON_MSG_WARN_INVIS_SIL, "You hear a muffled grunt.",
			"You hear several muffled grunts." },
		{ "Cave troll", MON_MSG_WARN_VIS, "grunts in anger.",
			"grunt in anger." },
		{ "Cave troll", MON_MSG_WARN_INVIS, "You hear a loud grunt.",
			"You hear several loud grunts." },
		{ "Wolf", MON_MSG_WARN_VIS_SIL, "makes a muffled howl.",
			"make a muffled howl." },
		{ "Wolf", MON_MSG_WARN_INVIS_SIL, "You hear a muffled howl.",
			"You hear several muffled howls." },
		{ "Wolf", MON_MSG_WARN_VIS, "makes a low howl.",
			"make a low howl." },
		{ "Wolf", MON_MSG_WARN_INVIS, "You hear a low howl.",
			"You hear several low howls." },
		{ "Twisted bat", MON_MSG_WARN_VIS_SIL,
			"cries out a muffled warning.", "cry out a muffled warning." },
		{ "Twisted bat", MON_MSG_WARN_INVIS_SIL,
			"You hear something cry out a muffled warning.",
			"You hear several things cry out a muffled warning." },
		{ "Twisted bat", MON_MSG_WARN_VIS, "cries out a warning.",
			"cry out a warning." },
		{ "Twisted bat", MON_MSG_WARN_INVIS,
			"You hear something cry out a warning.",
			"You hear several things cry out a warning." },
	};
	size_t i;

	for (i = 0; i < N_ELEMENTS(shouts); i++) {
		require(check_shout(&shouts[i], 1));
		require(check_shout(&shouts[i], 3));
	}
	ok;
}

static int test_pursuit(void *state) {
	const struct shout shouts[] = {
		{ "Orc soldier", MON_MSG_PURSUE_VIS, "shouts excitedly.",
			"shout excitedly." },
		{ "Orc soldier", MON_MSG_PURSUE_CLOSE, "You hear a shout.",
			"You hear several shouts." },
		{ "Orc soldier", MON_MSG_PURSUE_FAR, "You hear a distant shout.",
			"You hear several distant shouts." },
		{ "Young cold-drake", MON_MSG_PURSUE_VIS, "roars.", "roar." },
		{ "Young cold-drake", MON_MSG_PURSUE_CLOSE, "You hear a loud roar.",
			"You hear several loud roars." },
		{ "Young cold-drake", MON_MSG_PURSUE_FAR, "You hear a distant roar.",
			"You hear several distant roars." },
		{ "Cave troll", MON_MSG_PURSUE_VIS, "grunts.", "grunt." },
		{ "Cave troll", MON_MSG_PURSUE_CLOSE, "You hear a low grunt.",
			"You hear several low grunts." },
		{ "Cave troll", MON_MSG_PURSUE_FAR, "You hear a distant grunt.",
			"You hear several distant grunts." },
		{ "Wolf", MON_MSG_PURSUE_VIS, "makes a low howl.",
			"make a low howl." },
		{ "Wolf", MON_MSG_PURSUE_CLOSE, "You hear a low howl.",
			"You hear several low howls." },
		{ "Wolf", MON_MSG_PURSUE_FAR, "You hear a distant howl.",
			"You hear several distant howls." },
		{ "Cat warrior", MON_MSG_PURSUE_VIS, "makes a yowling sound.",
			"make a yowling sound." },
		{ "Cat warrior", MON_MSG_PURSUE_CLOSE, "You hear yowling nearby.",
			"You hear yowling nearby." },
		{ "Cat warrior", MON_MSG_PURSUE_FAR, "You hear distant yowling.",
			"You hear distant yowling." },
		{ "Twisted bat", MON_MSG_PURSUE_VIS, "roars in anger.",
			"roar in anger." },
		{ "Twisted bat", MON_MSG_PURSUE_CLOSE, "You hear a loud roar.",
			"You hear several loud roars." },
		{ "Twisted bat", MON_MSG_PURSUE_FAR, "You hear a distant roar.",
			"You hear several distant roars." },
	};
	size_t i;

	for (i = 0; i < N_ELEMENTS(shouts); i++) {
		require(check_shout(&shouts[i], 1));
		require(check_shout(&shouts[i], 3));
	}
	ok;
}

const char *suite_name = "monster/shout";
struct test tests[] = {
	{ "warnings", test_warnings },
	{ "pursuit", test_pursuit },
	{ NULL, NULL }
};
