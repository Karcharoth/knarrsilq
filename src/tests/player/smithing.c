/* player/smithing */
/* Limits, difficulty and costs of smithing. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "cmd-core.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-slays.h"
#include "obj-smith.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-history.h"
#include "player-birth.h"
#include "player-calcs.h"

static struct artifact dummy_art;
static struct ego_item dummy_ego;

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
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static struct object *make_obj(int tval, const char *name)
{
	struct object_kind *kind = lookup_kind(tval, lookup_sval(tval, name));
	struct object *obj;

	if (!kind) return NULL;
	obj = object_new();
	object_prep(obj, kind, 0, MINIMISE);
	obj->number = 1;
	object_know(obj);
	return obj;
}

static void set_ability(int skill, const char *name, bool on)
{
	struct ability *ability = lookup_ability(skill, name);

	if (on) {
		add_ability(&player->abilities, ability);
		locate_ability(player->abilities, ability)->active = true;
	} else {
		remove_ability(&player->abilities, ability);
	}
}

/* Attack bonus maxima per tval */
static int test_att_max(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Dagger");

	require(obj);
	eq(att_valid(obj), true);
	eq(att_max(obj), obj->kind->att + 1);
	obj->artifact = &dummy_art;
	eq(att_max(obj), obj->kind->att + 5);
	object_delete(cave, &obj);

	obj = make_obj(TV_ARROW, "Arrow");
	require(obj);
	eq(att_max(obj), 3);
	obj->artifact = &dummy_art;
	eq(att_max(obj), 11);
	obj->artifact = NULL;
	obj->ego = &dummy_ego;
	eq(att_max(obj), 0);
	obj->ego = NULL;
	object_delete(cave, &obj);

	/* Hauberk: kind att -2, so -1 */
	obj = make_obj(TV_MAIL, "Hauberk");
	require(obj);
	eq(att_max(obj), -1);
	obj->artifact = &dummy_art;
	eq(att_max(obj), 0);
	object_delete(cave, &obj);

	obj = make_obj(TV_GLOVES, "Set of Gloves");
	require(obj);
	eq(att_max(obj), MIN(0, obj->kind->att + 1));
	obj->artifact = &dummy_art;
	eq(att_max(obj), MIN(0, obj->kind->att + 1) + 2);
	object_delete(cave, &obj);
	ok;
}

/* Damage sides, evasion and protection maxima */
static int test_other_max(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Longsword");

	require(obj);
	eq(ds_max(obj), obj->kind->ds + 1);
	/* Non-artefact weapons have no adjustable evasion */
	eq(evn_valid(obj), false);
	obj->artifact = &dummy_art;
	eq(evn_valid(obj), true);
	object_delete(cave, &obj);

	obj = make_obj(TV_SHIELD, "Round Shield");
	require(obj);
	eq(evn_max(obj), obj->kind->evn + 1);
	eq(ps_max(obj), obj->kind->ps + 1);
	object_delete(cave, &obj);

	obj = make_obj(TV_MAIL, "Hauberk");
	require(obj);
	eq(ps_max(obj), obj->kind->ps + 2);
	object_delete(cave, &obj);
	ok;
}

/* Special bonus limits start from no bonus on rings */
static int test_pval_limits(void *state) {
	struct object *obj = make_obj(TV_RING, "Strength");

	require(obj);
	eq(pval_min(obj), 0);
	eq(pval_max(obj), 4);
	obj->artifact = &dummy_art;
	eq(pval_min(obj), 0);
	eq(pval_max(obj), 4);
	object_delete(cave, &obj);

	obj = make_obj(TV_DIGGING, "Mattock");
	require(obj);
	eq(pval_min(obj), 2);
	eq(pval_max(obj), 2);
	object_delete(cave, &obj);
	ok;
}

/* Weight limits are 3/2 and 2/3 of the kind's, rounded */
static int test_weight_limits(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Longsword");

	require(obj);
	eq(wgt_max(obj), 45);
	eq(wgt_min(obj), 20);
	object_delete(cave, &obj);

	obj = make_obj(TV_SWORD, "Dagger");
	require(obj);
	eq(wgt_max(obj), 9);
	eq(wgt_min(obj), 4);
	object_delete(cave, &obj);
	ok;
}

/* Difficulty increments on a longsword (multiplier 100) */
static int test_difficulty(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Longsword");
	struct smithing_cost cost;
	struct ability *ab = lookup_ability(SKILL_MELEE, "Power");
	int base;

	require(obj);
	require(ab);
	base = object_difficulty(obj, &cost);

	obj->att += 1;
	eq(object_difficulty(obj, &cost), base + 3);
	obj->att -= 1;

	obj->ds += 1;
	eq(object_difficulty(obj, &cost), base + 5);
	obj->ds += 1;
	eq(object_difficulty(obj, &cost), base + 18);
	obj->ds -= 2;

	obj->weight = 45;
	eq(object_difficulty(obj, &cost), base + 2);
	obj->weight = obj->kind->weight;

	obj->modifiers[OBJ_MOD_STR] = 1;
	eq(object_difficulty(obj, &cost), base + 14);
	eq(cost.stat[STAT_STR], 1);
	obj->modifiers[OBJ_MOD_STR] = 0;

	/* Slaying men and elves counts once */
	obj->slays = mem_zalloc(z_info->slay_max * sizeof(bool));
	obj->slays[lookup_slay("MAN_1")] = true;
	eq(object_difficulty(obj, &cost), base + 5);
	obj->slays[lookup_slay("ELF_1")] = true;
	eq(object_difficulty(obj, &cost), base + 5);
	mem_free(obj->slays);
	obj->slays = NULL;

	/* Penalties, only for non-artefacts, without a cap */
	of_on(obj->flags, OF_DARKNESS);
	eq(object_difficulty(obj, &cost), base - 3);
	of_on(obj->flags, OF_HAUNTED);
	obj->el_info[ELEM_FIRE].res_level = -1;
	eq(object_difficulty(obj, &cost), base - 12);
	obj->artifact = &dummy_art;
	eq(object_difficulty(obj, &cost), base);
	eq(cost.uses, 3);
	obj->artifact = NULL;
	of_off(obj->flags, OF_DARKNESS);
	of_off(obj->flags, OF_HAUNTED);
	obj->el_info[ELEM_FIRE].res_level = 0;

	/* Abilities */
	add_ability(&obj->abilities, ab);
	eq(object_difficulty(obj, &cost), base + 5 + ab->level / 3);
	eq(cost.exp, 50 * ab->level);
	release_ability_list(obj->abilities);
	obj->abilities = NULL;

	object_delete(cave, &obj);
	ok;
}

/* Expertise removes stat and experience costs and halves the time */
static int test_expertise(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Longsword");
	struct smithing_cost cost;

	require(obj);
	obj->modifiers[OBJ_MOD_STR] = 1;
	eq(smithing_turns(10), 100);
	eq(smithing_turns(0), 10);
	set_ability(SKILL_SMITHING, "Expertise", true);
	(void) object_difficulty(obj, &cost);
	eq(cost.stat[STAT_STR], 0);
	eq(cost.exp, 0);
	eq(smithing_turns(10), 50);
	set_ability(SKILL_SMITHING, "Expertise", false);
	(void) object_difficulty(obj, &cost);
	eq(cost.stat[STAT_STR], 1);
	object_delete(cave, &obj);
	ok;
}

const char *suite_name = "player/smithing";
struct test tests[] = {
	{ "att_max", test_att_max },
	{ "other_max", test_other_max },
	{ "pval_limits", test_pval_limits },
	{ "weight_limits", test_weight_limits },
	{ "difficulty", test_difficulty },
	{ "expertise", test_expertise },
	{ NULL, NULL }
};
