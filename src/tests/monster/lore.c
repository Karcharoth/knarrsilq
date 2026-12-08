/* monster/lore */
/* Monster recall text (Sil-Q monster1.c describe_monster and friends). */
#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "mon-lore.h"
#include "mon-util.h"
#include "player-birth.h"
#include "z-textblock.h"

static struct monster_lore t_lore;
static char text[4096];

int setup_tests(void **state) {
	set_file_paths();
	init_angband();
	if (!player_make_simple(NULL, NULL, "Tester")) {
		cleanup_angband();
		return 1;
	}
	t_lore.blows = mem_zalloc(z_info->mon_blows_max * sizeof(*t_lore.blows));
	t_lore.blow_known = mem_zalloc(z_info->mon_blows_max *
		sizeof(*t_lore.blow_known));
	return 0;
}

int teardown_tests(void *state) {
	mem_free(t_lore.blows);
	mem_free(t_lore.blow_known);
	cleanup_angband();
	return 0;
}

/* Fresh lore for a race: nothing seen, nothing known */
static struct monster_lore *fresh_lore(const struct monster_race *race)
{
	struct monster_blow *blows = t_lore.blows;
	bool *blow_known = t_lore.blow_known;

	memset(blows, 0, z_info->mon_blows_max * sizeof(*blows));
	memset(blow_known, 0, z_info->mon_blows_max * sizeof(*blow_known));
	memset(&t_lore, 0, sizeof(t_lore));
	t_lore.blows = blows;
	t_lore.blow_known = blow_known;
	t_lore.ridx = race->ridx;
	lore_update(race, &t_lore);
	return &t_lore;
}

static void known(const struct monster_race *race, struct monster_lore *lore,
		bitflag flags[RF_SIZE])
{
	monster_flags_known(race, lore, flags);
}

static const char *tb_text(textblock *tb)
{
	size_t n = wcstombs(text, textblock_text(tb), sizeof(text) - 1);
	if (n == (size_t) -1) n = 0;
	text[n] = '\0';
	return text;
}

typedef void (*lore_fn)(textblock *tb, const struct monster_race *race,
		const struct monster_lore *lore, bitflag known_flags[RF_SIZE]);

static const char *describe(lore_fn fn, const struct monster_race *race,
		struct monster_lore *lore)
{
	bitflag flags[RF_SIZE];
	textblock *tb = textblock_new();

	known(race, lore, flags);
	fn(tb, race, lore, flags);
	tb_text(tb);
	textblock_free(tb);
	return text;
}

static void append_kills(textblock *tb, const struct monster_race *race,
		const struct monster_lore *lore, bitflag known_flags[RF_SIZE])
{
	lore_append_kills(tb, race, lore, known_flags);
}

static int test_movement(void *state) {
	struct monster_race *race = lookup_monster("Orc archer");
	struct monster_lore *lore;

	require(race);
	lore = fresh_lore(race);
	/* Race unknown before a kill; speed 2 has no moves clause */
	require(streq(describe(lore_append_movement, race, lore),
		"This creature is normally found at depths of 250 feet.  "));
	lore->tkills = 1;
	lore_update(race, lore);
	require(streq(describe(lore_append_movement, race, lore),
		"This orc is normally found at depths of 250 feet.  "));

	race = lookup_monster("Mewlip");
	require(race);
	lore = fresh_lore(race);
	require(streq(describe(lore_append_movement, race, lore),
		"This creature is normally found at depths of 100 feet, and moves quickly.  "));
	ok;
}

static int test_spells(void *state) {
	struct monster_race *race = lookup_monster("Orc archer");
	struct monster_lore *lore;

	require(race);
	lore = fresh_lore(race);
	cheat_monster_lore(race, lore);
	require(streq(describe(lore_append_spells, race, lore),
		"He may fire a shortbow (+6, 1d7).  "));

	race = lookup_monster("Giant");
	require(race);
	lore = fresh_lore(race);
	cheat_monster_lore(race, lore);
	require(streq(describe(lore_append_spells, race, lore),
		"He may throw boulders (+6, 6d4).  ")
		|| streq(text, "It may throw boulders (+6, 6d4).  "));

	race = lookup_monster("Mewlip");
	require(race);
	lore = fresh_lore(race);
	cheat_monster_lore(race, lore);
	require(strstr(describe(lore_append_spells, race, lore),
		"dim torches and lanterns.  "));
	ok;
}

static int test_abilities(void *state) {
	struct monster_race *race = lookup_monster("Morgoth, Lord of Darkness");
	struct monster_lore *lore;

	require(race);
	lore = fresh_lore(race);
	cheat_monster_lore(race, lore);
	require(strstr(describe(lore_append_abilities, race, lore),
		"song of binding and song of piercing.  "));

	race = lookup_monster("Orc soldier");
	require(race);
	lore = fresh_lore(race);
	describe(lore_append_abilities, race, lore);
	/* Groups are obvious; orcs are intelligent; no serial comma */
	require(strstr(text, "He usually appears in groups.  "));
	require(!strstr(text, "intelligent"));
	cheat_monster_lore(race, lore);
	describe(lore_append_abilities, race, lore);
	require(strstr(text, "bash down doors.  "));

	race = lookup_monster("Tanglethorn");
	require(race);
	lore = fresh_lore(race);
	describe(lore_append_abilities, race, lore);
	require(strstr(text, "It sometimes appears in groups.  "));
	ok;
}

static int test_kills(void *state) {
	struct monster_race *race = lookup_monster("Orc soldier");
	struct monster_lore *lore;

	require(race);
	lore = fresh_lore(race);
	lore->deaths = 1;
	lore->tkills = 3;
	require(streq(describe(append_kills, race, lore),
		"1 of your predecessors has been killed by this creature, and your predecessors have slain 3 in return.  You are yet to encounter one.  \n"));
	lore->tkills = 0;
	lore->psights = 2;
	require(streq(describe(append_kills, race, lore),
		"1 of your predecessors has been killed by this creature, and it is not known to have been defeated.  You have encountered 2.  \n"));

	race = lookup_monster("Morgoth, Lord of Darkness");
	require(race);
	lore = fresh_lore(race);
	lore->psights = 1;
	require(streq(describe(append_kills, race, lore),
		"You have encountered this foe.  \n"));
	lore->deaths = 1;
	require(strstr(describe(append_kills, race, lore),
		"He has slain 1 of your predecessors, who remains unavenged.  "));
	ok;
}

static int test_toughness_and_skills(void *state) {
	struct monster_race *race = lookup_monster("Orc soldier");
	struct monster_lore *lore;
	int per = player->state.skill_use[SKILL_PERCEPTION];

	require(race);
	lore = fresh_lore(race);
	lore->tsights = 2;
	player->state.skill_use[SKILL_PERCEPTION] = 9;
	lore_update_display(race, lore);
	require(lore->sleep_known);
	require(!lore->armour_known);
	player->state.skill_use[SKILL_PERCEPTION] = 8;
	lore_update_display(race, lore);
	require(!lore->sleep_known);
	lore->tkills = 1;
	lore_update_display(race, lore);
	require(lore->armour_known);
	require(strstr(describe(lore_append_toughness, race, lore),
		" health and a defence of "));
	player->state.skill_use[SKILL_PERCEPTION] = per;
	ok;
}

static int test_exp_and_drop(void *state) {
	struct monster_race *race = lookup_monster("Orc archer");
	struct monster_lore *lore;

	require(race);
	lore = fresh_lore(race);
	/* No drop seen: no sentence, even after a kill */
	lore->tkills = 1;
	lore_update(race, lore);
	require(streq(describe(lore_append_drop, race, lore), ""));
	lore->drop_item = 1;
	require(streq(describe(lore_append_drop, race, lore),
		"He may carry an object.  "));
	lore->tsights = 1;
	require(strstr(describe(lore_append_exp, race, lore), "Killing one"));
	ok;
}

const char *suite_name = "monster/lore";
struct test tests[] = {
	{ "movement", test_movement },
	{ "spells", test_spells },
	{ "abilities", test_abilities },
	{ "kills", test_kills },
	{ "toughness_and_skills", test_toughness_and_skills },
	{ "exp_and_drop", test_exp_and_drop },
	{ NULL, NULL }
};
