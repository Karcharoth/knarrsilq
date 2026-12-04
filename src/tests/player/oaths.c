/* player/oaths */
/* Oaths of Mercy, Silence and Iron: bonuses, breaking and the mercy checks */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "songs.h"

static bool answer;

static bool answer_hook(const char *prompt)
{
	return answer;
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
	prepare_next_level(player);
	on_new_level();
	get_check_hook = answer_hook;
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static void recalc(void)
{
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
}

static struct ability *oath(void)
{
	return lookup_ability(SKILL_WILL, "Oath");
}

static void swear(int which)
{
	add_ability(&player->abilities, oath());
	locate_ability(player->abilities, oath())->active = true;
	player->oath_type = which;
	player->oaths_broken = 0;
	recalc();
}

static void unswear(void)
{
	remove_ability(&player->abilities, oath());
	player->oath_type = 0;
	player->oaths_broken = 0;
	recalc();
}

static struct monster *place(const char *name)
{
	struct loc grid = loc_sum(player->grid, loc(1, 0));
	struct monster *mon;

	if (square_monster(cave, grid)) delete_monster(cave, grid);
	square_set_feat(cave, grid, FEAT_FLOOR);
	mon = t_add_monster(cave, grid, name);
	if (mon) mflag_on(mon->mflag, MFLAG_VISIBLE);
	return mon;
}

/* Bonuses: Iron CON+2, Silence STR+1, Mercy GRA+1, only while kept and
 * only with the ability switched on (Sil-Q xtra1.c:2549-2557) */
static int test_bonuses(void *state) {
	int con, str, gra;

	unswear();
	con = player->state.stat_misc_mod[STAT_CON];
	str = player->state.stat_misc_mod[STAT_STR];
	gra = player->state.stat_misc_mod[STAT_GRA];

	swear(OATH_IRON);
	eq(player->state.stat_misc_mod[STAT_CON], con + 2);
	eq(player->state.stat_misc_mod[STAT_STR], str);
	swear(OATH_SILENCE);
	eq(player->state.stat_misc_mod[STAT_STR], str + 1);
	eq(player->state.stat_misc_mod[STAT_CON], con);
	swear(OATH_MERCY);
	eq(player->state.stat_misc_mod[STAT_GRA], gra + 1);

	/* Switched off: no bonus */
	locate_ability(player->abilities, oath())->active = false;
	recalc();
	eq(player->state.stat_misc_mod[STAT_GRA], gra);
	locate_ability(player->abilities, oath())->active = true;

	/* Broken: no bonus, at once */
	player_set_oath_broken(player, OATH_MERCY);
	update_stuff(player);
	eq(player->state.stat_misc_mod[STAT_GRA], gra);
	unswear();
	ok;
}

/* Damaging a visible Man breaks Mercy, sworn or not; zero damage or an
 * orc does not (Sil-Q cmd1.c:3884-3903) */
static int test_break_mercy(void *state) {
	struct monster *man, *orc;

	unswear();
	orc = place("Orc soldier");
	require(orc);
	player_break_mercy_oath(player, orc, 10);
	eq(player->oaths_broken, 0);
	man = place("Easterling warrior");
	require(man);
	player_break_mercy_oath(player, man, 0);
	eq(player->oaths_broken, 0);
	player_break_mercy_oath(player, man, 3);
	eq(player->oaths_broken, OATH_MERCY_FLAG);
	require(player_oath_broken(player, OATH_MERCY));

	/* Unseen: nothing */
	swear(OATH_MERCY);
	mflag_off(man->mflag, MFLAG_VISIBLE);
	player_break_mercy_oath(player, man, 3);
	eq(player->oaths_broken, 0);
	mflag_on(man->mflag, MFLAG_VISIBLE);
	player_break_mercy_oath(player, man, 3);
	require(player_oath_broken(player, OATH_MERCY));
	require(!player_oath_kept(player, OATH_MERCY));
	delete_monster(cave, man->grid);
	unswear();
	ok;
}

/* Mercy prompt: only for a visible Man/Elf, only with Mercy kept */
static int test_abort_for_mercy(void *state) {
	struct monster *man;

	unswear();
	man = place("Easterling warrior");
	require(man);
	answer = false;
	require(!player_abort_for_mercy(player, man));
	swear(OATH_MERCY);
	require(player_merciless_attack(player, man));
	require(player_abort_for_mercy(player, man));
	answer = true;
	require(!player_abort_for_mercy(player, man));
	answer = false;
	mflag_off(man->mflag, MFLAG_VISIBLE);
	require(!player_abort_for_mercy(player, man));
	require(player_merciless_attack(player, man));
	delete_monster(cave, man->grid);
	unswear();
	ok;
}

/* Silence: declining keeps the oath and does not sing; singing without
 * the oath rules it out (Sil-Q cmd4.c:723-744) */
static int test_silence(void *state) {
	struct song *song = lookup_song("Freedom");

	require(song);
	unswear();
	swear(OATH_SILENCE);
	answer = false;
	player_change_song(player, song, false);
	null(player->song[SONG_MAIN]);
	require(player_oath_kept(player, OATH_SILENCE));
	answer = true;
	player_change_song(player, song, false);
	require(player->song[SONG_MAIN] == song);
	require(player_oath_broken(player, OATH_SILENCE));
	player_change_song(player, NULL, false);

	unswear();
	player_change_song(player, song, false);
	require(player_oath_broken(player, OATH_SILENCE));
	player_change_song(player, NULL, false);
	unswear();
	ok;
}

const char *suite_name = "player/oaths";
struct test tests[] = {
	{ "bonuses", test_bonuses },
	{ "break-mercy", test_break_mercy },
	{ "abort-for-mercy", test_abort_for_mercy },
	{ "silence", test_silence },
	{ NULL, NULL }
};
