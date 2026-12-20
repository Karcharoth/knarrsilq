/* player/smithing */
/* Limits, difficulty and costs of smithing. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "cmd-core.h"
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

#define MAX_MSGS 16

static char msgs[MAX_MSGS][256];
static int n_msgs;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (data->message.msg && n_msgs < MAX_MSGS) {
		my_strcpy(msgs[n_msgs++], data->message.msg, sizeof(msgs[0]));
	}
}

static bool always_yes(const char *prompt)
{
	return true;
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
/* Base items: arrows by the dozen, no crowns */
static int test_base_items(void *state) {
	struct object_kind *kind = lookup_kind(TV_ARROW,
		lookup_sval(TV_ARROW, "Arrow"));
	struct object obj;
	int i;

	require(kind);
	create_base_object(kind, &obj);
	eq(obj.number, 12);
	object_wipe(&obj);
	eq(MAX_SMITHING_TVALS, 17);
	for (i = 0; i < MAX_SMITHING_TVALS; i++) {
		require(smithing_tvals[i].tval != TV_CROWN);
	}
	ok;
}

/* A special item keeps the base item's changed numbers */
static int test_special_keeps_numbers(void *state) {
	struct object_kind *kind = lookup_kind(TV_SWORD,
		lookup_sval(TV_SWORD, "Longsword"));
	struct object_kind *mattock = lookup_kind(TV_DIGGING,
		lookup_sval(TV_DIGGING, "Mattock"));
	struct ego_item *ego = lookup_ego_item("of Gondolin", TV_SWORD,
		kind->sval);
	struct ego_item *dig = lookup_ego_item("of Belegost", TV_DIGGING,
		mattock->sval);
	struct object obj;

	require(ego && dig);
	create_base_object(kind, &obj);
	obj.att += 1;
	create_special(&obj, ego);
	eq(obj.att, kind->att + 1);
	ptreq(obj.ego, ego);
	object_wipe(&obj);

	/* The special bonus adds to the base item's bonus */
	create_base_object(mattock, &obj);
	obj.pval = extract_kind_pval(mattock, AVERAGE, NULL);
	create_special(&obj, dig);
	eq(obj.pval, extract_kind_pval(mattock, AVERAGE, NULL) + 1);
	object_wipe(&obj);
	ok;
}

/* Which properties Artifice offers per item type */
static int test_applicable(void *state) {
	struct object *sword = make_obj(TV_SWORD, "Longsword");
	struct object *bow = make_obj(TV_BOW, "Longbow");
	struct object *gloves = make_obj(TV_GLOVES, "Set of Gloves");
	struct object *boots = make_obj(TV_BOOTS, "Pair of Boots");
	int i;

	require(sword && bow && gloves && boots);
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_FLAG,
		OF_ACCURATE), sword), true);
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_FLAG,
		OF_CHEAT_DEATH), sword), true);
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_SKILL,
		OBJ_MOD_ARCHERY), sword), false);
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_FLAG,
		OF_ACCURATE), bow), true);
	for (i = 0; i < z_info->slay_max; i++) {
		eq(bow->kind->base->smith_slays[i], false);
	}
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_SKILL,
		OBJ_MOD_SMITHING), gloves), false);
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_FLAG,
		OF_MEDIC), gloves), true);
	eq(applicable_property(lookup_obj_property(OBJ_PROPERTY_FLAG,
		OF_AVOID_TRAPS), boots), true);
	object_delete(cave, &sword);
	object_delete(cave, &bow);
	object_delete(cave, &gloves);
	object_delete(cave, &boots);
	ok;
}

static void empty_pack(void)
{
	struct object *obj = player->gear;

	while (obj) {
		struct object *next = obj->next;

		if (!object_is_equipped(player->body, obj)) {
			gear_excise_object(player, obj);
			object_delete(cave, &obj);
		}
		obj = next;
	}
	player->upkeep->update |= (PU_INVEN | PU_BONUS);
	update_stuff(player);
}

static int count_mithril(int *stacks)
{
	struct object *obj;
	int n = 0;

	*stacks = 0;
	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->tval != TV_METAL) continue;
		n += obj->number;
		++*stacks;
	}
	return n;
}

/* Melting uses one item and makes as many pieces as it weighs, in stacks of
 * at most 99 (cmd4.c:2627-2740) */
static int test_melt(void *state) {
	const struct {
		int number, weight, carried, stacks;
	} cases[] = {
		{ 3, 40, 0, 1 },
		{ 1, 40, 0, 1 },
		{ 2, 40, 20, 1 },
		{ 1, 40, 90, 2 },
		{ 1, 99, 0, 1 },
		{ 2, 150, 0, 2 },
		{ 1, 250, 60, 4 },
	};
	bool (*old_hook)(const char *) = get_check_hook;
	size_t i;

	get_check_hook = always_yes;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	for (i = 0; i < N_ELEMENTS(cases); i++) {
		struct object *helm = make_obj(TV_HELM, "Mithril Helm");
		int stacks, weight;

		empty_pack();
		require(helm);
		helm->number = cases[i].number;
		helm->weight = cases[i].weight;
		if (cases[i].carried) {
			struct object *metal = make_obj(TV_METAL, "Piece of Mithril");

			metal->number = cases[i].carried;
			inven_carry(player, metal, true, false);
		}
		inven_carry(player, helm, true, false);
		update_stuff(player);
		weight = player->upkeep->total_weight;
		n_msgs = 0;
		eq(melt_mithril_item(player, helm), true);
		eq(count_mithril(&stacks), cases[i].carried + cases[i].weight);
		eq(stacks, cases[i].stacks);
		eq(player->upkeep->total_weight, weight);
		require(prefix(msgs[0], cases[i].number == 1 ?
			"You have no more Mithril Helms" : "You have "));
		require(strstr(msgs[0], "Mithril Helm"));
		require(strstr(msgs[n_msgs - 1], "of Mithril"));
		if (cases[i].number > 1) {
			require(object_is_carried(player, helm));
			eq(helm->number, cases[i].number - 1);
		}
	}
	empty_pack();
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	get_check_hook = old_hook;
	ok;
}

struct test tests[] = {
	{ "melt", test_melt },
	{ "base_items", test_base_items },
	{ "special_keeps_numbers", test_special_keeps_numbers },
	{ "applicable", test_applicable },
	{ "att_max", test_att_max },
	{ "other_max", test_other_max },
	{ "pval_limits", test_pval_limits },
	{ "weight_limits", test_weight_limits },
	{ "difficulty", test_difficulty },
	{ "expertise", test_expertise },
	{ NULL, NULL }
};
