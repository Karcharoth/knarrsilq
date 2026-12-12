/* player/score */
/* Score points, ranking, the score record and the score file. */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "option.h"
#include "player.h"
#include "player-abilities.h"
#include "player-birth.h"
#include "score.h"

static char *saved_scores_dir;
static char scores_dir[1024];

static void remove_score_files(void)
{
	const char *leaves[] = { "scores.raw", "scores.old", "scores.new",
		"scores.lok", "scores-old-1.raw", "scores-old-2.raw" };
	char path[1024];
	size_t i;

	for (i = 0; i < N_ELEMENTS(leaves); i++) {
		path_build(path, sizeof(path), scores_dir, leaves[i]);
		if (file_exists(path)) file_delete(path);
	}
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

	/* Keep the score files of the tests apart from the game's */
	strnfmt(scores_dir, sizeof(scores_dir), "/tmp/knarr-score-test-%d",
		(int)getpid());
	if (!dir_create(scores_dir)) {
		cleanup_angband();
		return 1;
	}
	saved_scores_dir = ANGBAND_DIR_SCORES;
	ANGBAND_DIR_SCORES = string_make(scores_dir);
	return 0;
}

int teardown_tests(void *state) {
	remove_score_files();
	rmdir(scores_dir);
	string_free(ANGBAND_DIR_SCORES);
	ANGBAND_DIR_SCORES = saved_scores_dir;
	cleanup_angband();
	return 0;
}

/* A record with the given fields, the rest as for a dead character */
static void make_record(struct high_score *s, int race, bool fixed_exp,
		bool iron_kept, int max_dun, int cur_dun, int silmarils, int turns)
{
	memset(s, 0, sizeof(*s));
	my_strcpy(s->what, "test", sizeof(s->what));
	strnfmt(s->turns, sizeof(s->turns), "%9d", turns);
	strnfmt(s->p_r, sizeof(s->p_r), "%2d", race);
	strnfmt(s->max_dun, sizeof(s->max_dun), "%3d", max_dun);
	strnfmt(s->cur_dun, sizeof(s->cur_dun), "%3d", cur_dun);
	strnfmt(s->silmarils, sizeof(s->silmarils), "%1d", silmarils);
	my_strcpy(s->morgoth_slain, "f", sizeof(s->morgoth_slain));
	my_strcpy(s->escaped, "f", sizeof(s->escaped));
	my_strcpy(s->fixed_exp, fixed_exp ? "t" : "f", sizeof(s->fixed_exp));
	my_strcpy(s->iron_kept, iron_kept ? "t" : "f", sizeof(s->iron_kept));
}

/* Sil-Q's formula: turns, challenge, silmarils, depth (max_dun) */
static int test_points(void *state) {
	struct high_score s;

	/* Noldor (race 0), Fixed XP off, Iron unbroken */
	make_record(&s, 0, false, true, 10, 3, 0, 12345);
	eq(score_points(&s), 87655 + 100000 * 3 + 10000000 * 10);
	make_record(&s, 0, false, true, 10, 3, 1, 12345);
	eq(score_points(&s), 87655 + 300000 + 1000000 + 37 * 10000000);

	/* Sindar and Naugrim 3, Edain 5 */
	make_record(&s, 1, true, false, 10, 3, 0, 12345);
	eq(score_points(&s), 87655 + 300000 + 100000000);
	make_record(&s, 2, true, false, 10, 3, 0, 12345);
	eq(score_points(&s), 87655 + 300000 + 100000000);
	make_record(&s, 3, true, false, 10, 3, 0, 12345);
	eq(score_points(&s), 87655 + 500000 + 100000000);

	/* Escaping and Morgoth */
	make_record(&s, 0, true, false, 20, 0, 3, 50000);
	my_strcpy(s.escaped, "t", sizeof(s.escaped));
	my_strcpy(s.morgoth_slain, "t", sizeof(s.morgoth_slain));
	eq(score_points(&s), 50000 + 3000000 + 40 * 10000000 + 10000000
		+ 1000000000);
	ok;
}

/* The challenge terms come from the record, so they rank */
static int test_ranking(void *state) {
	struct high_score scores[MAX_HISCORES], entry;

	memset(scores, 0, sizeof(scores));
	make_record(&scores[0], 0, false, true, 10, 3, 0, 12345);

	/* Sindar above Noldor */
	make_record(&entry, 1, false, true, 10, 3, 0, 12345);
	eq(score_points(&entry) - score_points(&scores[0]), 300000);
	eq(highscore_where(&entry, scores, MAX_HISCORES), 0);

	/* Fixed XP below */
	make_record(&entry, 0, true, true, 10, 3, 0, 12345);
	eq(score_points(&scores[0]) - score_points(&entry), 100000);
	eq(highscore_where(&entry, scores, MAX_HISCORES), 1);

	/* Iron broken below */
	make_record(&entry, 0, false, false, 10, 3, 0, 12345);
	eq(score_points(&scores[0]) - score_points(&entry), 200000);
	eq(highscore_where(&entry, scores, MAX_HISCORES), 1);

	/* A new equal score goes below the old one */
	make_record(&entry, 0, false, true, 10, 3, 0, 12345);
	eq(highscore_where(&entry, scores, MAX_HISCORES), 1);
	ok;
}

/* build_score stores the challenge terms of the player */
static int test_build(void *state) {
	struct high_score s;

	player->race = player_id2race(3);
	OPT(player, birth_fixed_exp) = false;
	player->oaths_broken = 0;
	build_score(&s, player, "an orc", NULL);
	eq(atoi(s.p_r), 3);
	require(s.fixed_exp[0] == 'f');
	require(s.iron_kept[0] == 't');

	OPT(player, birth_fixed_exp) = true;
	player_set_oath_broken(player, OATH_IRON);
	build_score(&s, player, "an orc", NULL);
	require(s.fixed_exp[0] == 't');
	require(s.iron_kept[0] == 'f');
	player->oaths_broken = 0;
	OPT(player, birth_fixed_exp) = false;
	ok;
}

/* Written to the file and read back, the record has the same points */
static int test_file(void *state) {
	struct high_score scores[MAX_HISCORES], entry;
	time_t now = time(NULL);

	remove_score_files();
	player->race = player_id2race(2);
	player->turn = 4321;
	player->max_depth = 7;
	player->depth = 7;
	player->noscore = 0;
	player->escaped = false;
	my_strcpy(player->died_from, "an orc", sizeof(player->died_from));
	build_score(&entry, player, player->died_from, &now);
	enter_score(player, &now);
	eq(highscore_read(scores, MAX_HISCORES), 1);
	eq(score_points(&scores[0]), score_points(&entry));
	eq(score_points(&scores[0]), (100000 - 4321) + 300000 + 100000
		+ 200000 + 7 * 10000000);

	/* A quitter is not entered */
	my_strcpy(player->died_from, "their own hand",
		sizeof(player->died_from));
	enter_score(player, &now);
	eq(highscore_read(scores, MAX_HISCORES), 1);
	ok;
}

/* A score file with records of another size is set aside, not misread */
static int test_old_file(void *state) {
	struct high_score scores[MAX_HISCORES];
	char path[1024], old[1024], junk[135 * 2];
	ang_file *f;

	remove_score_files();
	path_build(path, sizeof(path), scores_dir, "scores.raw");
	path_build(old, sizeof(old), scores_dir, "scores-old-1.raw");
	memset(junk, '1', sizeof(junk));
	f = file_open(path, MODE_WRITE, FTYPE_RAW);
	require(f);
	file_write(f, junk, sizeof(junk));
	file_close(f);
	eq(highscore_read(scores, MAX_HISCORES), 0);
	require(!file_exists(path));
	require(file_exists(old));
	ok;
}

const char *suite_name = "player/score";
struct test tests[] = {
	{ "points", test_points },
	{ "ranking", test_ranking },
	{ "build", test_build },
	{ "file", test_file },
	{ "old file", test_old_file },
	{ NULL, NULL }
};
