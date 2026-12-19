/*
 * effects/noise
 * Test the noise made by objects, traps and monster spells, against the
 * difficulties in Sil-Q's use-obj.c, cmd1.c (hit_trap) and melee1.c.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effects.h"
#include "game-world.h"
#include "init.h"
#include "mon-move.h"
#include "mon-make.h"
#include "mon-spell.h"
#include "mon-util.h"
#include "monster.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-util.h"
#include "source.h"
#include "trap.h"
#include "z-rand.h"

static struct monster *mon;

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
	cave->player_noise.centre = player->grid;
	update_flow(cave, &cave->player_noise, NULL);
	player->upkeep->playing = true;
	player->upkeep->generate_level = false;
	player->turn = 1;
	mon = t_add_monster(cave, loc(10, 5), "Orc soldier");
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cave_free(cave);
	cave = NULL;
	cleanup_angband();
	return 0;
}

/*
 * Check that a noise effect alerts as hearing a noise of the given
 * difficulty does, with the same random numbers
 */
static bool same_noise(struct effect *effect, struct source origin,
		int difficulty)
{
	struct effect one = *effect;
	int i, heard = 0;
	bool ident = false;

	Rand_quick = true;
	one.next = NULL;
	for (i = 0; i < 200; i++) {
		int alertness;

		mon->alertness = ALERTNESS_UNWARY;
		Rand_value = i + 1;
		effect_do(&one, origin, NULL, &ident, true, 0, NULL);
		alertness = mon->alertness;
		if (alertness > ALERTNESS_UNWARY) heard++;

		mon->alertness = ALERTNESS_UNWARY;
		cave->monster_noise.centre = mon->grid;
		update_flow(cave, &cave->monster_noise, NULL);
		Rand_value = i + 1;
		monsters_hear(origin.what != SRC_MONSTER, false, difficulty);
		if (mon->alertness != alertness) return false;
	}
	return (difficulty > 0) || (heard > 0);
}

/* The one noise in a chain of effects, or NULL if there are none or several */
static struct effect *only_noise(struct effect *effect)
{
	struct effect *found = NULL;

	for (; effect; effect = effect->next) {
		if (effect->index != EF_NOISE) continue;
		if (found) return NULL;
		found = effect;
	}
	return found;
}

static int test_horns(void *state) {
	const struct { const char *name; int noise; } horns[] = {
		{ "Terror", -10 },
		{ "Thunder", -20 },
		{ "Force", -20 },
		{ "Blasting", -30 },
		{ "Warning", -40 },
	};
	size_t i;

	for (i = 0; i < N_ELEMENTS(horns); i++) {
		struct object_kind *kind = lookup_kind(TV_HORN,
			lookup_sval(TV_HORN, horns[i].name));
		struct effect *effect;

		notnull(kind);
		effect = only_noise(kind->effect);
		notnull(effect);
		require(same_noise(effect, source_player(), horns[i].noise));
	}
	ok;
}

static int test_traps(void *state) {
	const struct { const char *desc; int noise; } traps[] = {
		{ "confusion gas trap", 10 },
		{ "bell", -20 },
		{ "flash", 5 },
		{ "deadfall trap", -20 },
		{ "acid trap", 10 },
	};
	size_t i;

	for (i = 0; i < N_ELEMENTS(traps); i++) {
		struct trap_kind *kind = lookup_trap(traps[i].desc);
		struct effect *effect;

		notnull(kind);
		effect = only_noise(kind->effect);
		notnull(effect);
		require(same_noise(effect, source_player(), traps[i].noise));
	}

	/* The dart's own effect makes its noise */
	require(lookup_trap("dart")->effect->index == EF_DART);
	null(lookup_trap("dart")->effect->next);
	ok;
}

static int test_spells(void *state) {
	const struct { int index; int noise; } spells[] = {
		{ RSF_BR_FIRE, -10 },
		{ RSF_BR_COLD, -10 },
		{ RSF_BR_POIS, -10 },
		{ RSF_BR_DARK, -10 },
		{ RSF_SHRIEK, -10 },
		{ RSF_SCREECH, -20 },
		{ RSF_SCARE, -10 },
	};
	size_t i;

	for (i = 0; i < N_ELEMENTS(spells); i++) {
		const struct monster_spell *spell =
			monster_spell_by_index(spells[i].index);
		struct effect *effect = only_noise(spells[i].index == RSF_SCARE ?
			spell->effect_xtra : spell->effect);

		notnull(effect);
		require(same_noise(effect, source_monster(mon->midx),
			spells[i].noise));
	}
	ok;
}

/* No traps are made for a negative number */
static int test_no_traps(void *state) {
	struct loc grid;

	effect_simple(EF_CREATE_TRAPS, source_player(), "-1", 0, 0, 0, NULL);
	for (grid.y = 0; grid.y < cave->height; grid.y++) {
		for (grid.x = 0; grid.x < cave->width; grid.x++) {
			null(square_trap(cave, grid));
		}
	}
	ok;
}

const char *suite_name = "effects/noise";
struct test tests[] = {
	{ "horns", test_horns },
	{ "traps", test_traps },
	{ "spells", test_spells },
	{ "no traps", test_no_traps },
	{ NULL, NULL }
};
