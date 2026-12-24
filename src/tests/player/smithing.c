/* player/smithing */
/* Limits, difficulty and costs of smithing. */

#include "unit-test.h"
#include "z-file.h"
#include "savefile.h"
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
#include "monster.h"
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
#include "player-util.h"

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

static int count_msgs(const char *text)
{
	int i, n = 0;

	for (i = 0; i < n_msgs; i++) {
		if (strstr(msgs[i], text)) n++;
	}
	return n;
}

static bool always_yes(const char *prompt)
{
	return true;
}

static bool (*first_check_hook)(const char *);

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
	first_check_hook = get_check_hook;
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

static void take_off_helm(void);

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

/* Undo what an earlier test may have left behind when it failed part way:
 * the pack, the helm, the message handler and the prompt hook */
static void fresh(void)
{
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	get_check_hook = first_check_hook;
	empty_pack();
	take_off_helm();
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

	fresh();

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

/* Leave the given number of pack slots free, filling the others with swords
 * which do not stack */
static void fill_pack(int free_slots)
{
	int i = 0;

	while (pack_slots_used(player) < z_info->pack_size - free_slots) {
		struct object *obj = make_obj(TV_SWORD, "Dagger");

		obj->att = 10 + i++;
		inven_carry(player, obj, true, false);
	}
}

/* Give the player mithril armour, worn or in the pack */
static struct object *give_mithril_item(const char *name, int number,
		int weight, bool worn)
{
	struct object *obj = make_obj(TV_HELM, name);

	obj->number = number;
	obj->weight = weight;
	inven_carry(player, obj, true, false);
	if (worn) inven_wield(obj, slot_by_name(player, "head"));
	return obj;
}

static void give_mithril(int number)
{
	struct object *metal = make_obj(TV_METAL, "Piece of Mithril");

	metal->number = number;
	inven_carry(player, metal, true, false);
}

static void take_off_helm(void)
{
	struct object *obj = equipped_item_by_slot_name(player, "head");

	if (!obj) return;
	gear_excise_object(player, obj);
	object_delete(cave, &obj);
}

/* When a melt is refused for lack of room (cmd4.c:2646-2676), except that it
 * is not when all the mithril fits; missing is 0 if it goes on */
static int test_melt_room(void *state) {
	const struct {
		int number, weight;
		bool worn;
		int free_slots, carried, missing;
	} cases[] = {
		/* One of several frees no slot, but may overfill the pack */
		{ 3, 40, false, 0, 0, 0 },
		{ 3, 40, false, 0, 20, 0 },
		{ 2, 150, false, 0, 0, 1 },
		{ 2, 150, false, 0, 40, 1 },
		{ 2, 150, false, 1, 0, 0 },
		/* The last one does */
		{ 1, 40, false, 0, 0, 0 },
		{ 1, 150, false, 0, 0, 1 },
		{ 1, 150, false, 0, 40, 0 },
		{ 1, 150, false, 1, 0, 0 },
		/* A worn one needs room */
		{ 1, 40, true, 0, 0, 1 },
		{ 1, 40, true, 0, 20, 0 },
		{ 1, 40, true, 0, 90, 1 },
		{ 1, 150, true, 0, 0, 2 },
		{ 1, 150, true, 1, 0, 1 },
		{ 1, 150, true, 1, 48, 0 },
		{ 1, 150, true, 1, 49, 1 },
		{ 1, 150, true, 2, 0, 0 },
	};
	bool (*old_hook)(const char *) = get_check_hook;
	size_t i;

	fresh();

	get_check_hook = always_yes;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	for (i = 0; i < N_ELEMENTS(cases); i++) {
		struct object *helm;
		int stacks, pieces;

		empty_pack();
		take_off_helm();
		if (cases[i].carried) give_mithril(cases[i].carried);
		helm = give_mithril_item("Mithril Helm", cases[i].number,
			cases[i].weight, cases[i].worn);
		fill_pack(cases[i].free_slots);
		eq(pack_slots_used(player), z_info->pack_size - cases[i].free_slots);
		n_msgs = 0;
		eq(melt_mithril_item(player, helm), cases[i].missing == 0);
		pieces = count_mithril(&stacks);
		if (cases[i].missing) {
			eq(pieces, cases[i].carried);
			eq(helm->number, cases[i].number);
			eq(object_is_equipped(player->body, helm), cases[i].worn);
			eq(n_msgs, 2);
			require(streq(msgs[0],
				"You do not have enough room in your pack."));
			require(streq(msgs[1], cases[i].missing == 1 ?
				"You must free up another slot." :
				"You must free up 2 more slots."));
		} else {
			eq(pieces, cases[i].carried + cases[i].weight);
		}
	}
	/* Inscribed mithril takes none of the new pieces, so gives no room */
	{
	struct object *helm;
	int stacks;

	empty_pack();
	take_off_helm();
	give_mithril(20);
	for (helm = player->gear; helm; helm = helm->next) {
		if (helm->tval == TV_METAL) helm->note = quark_add("keep");
	}
	helm = give_mithril_item("Mithril Helm", 1, 40, true);
	fill_pack(0);
	n_msgs = 0;
	eq(melt_mithril_item(player, helm), false);
	require(object_is_equipped(player->body, helm));
	eq(count_mithril(&stacks), 20);
	eq(n_msgs, 2);
	require(streq(msgs[1], "You must free up another slot."));
	}

	empty_pack();
	take_off_helm();
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	get_check_hook = old_hook;
	ok;
}

/* Melting again before the pack has overflowed (cmd4.c:2627-2740) */
static int test_melt_overfull(void *state) {
	bool (*old_hook)(const char *) = get_check_hook;
	struct object *helm, *other;
	int stacks;

	fresh();

	get_check_hook = always_yes;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);

	/* One of several: the first lot falls out, the second is carried */
	empty_pack();
	helm = give_mithril_item("Mithril Helm", 3, 35, false);
	fill_pack(0);
	eq(melt_mithril_item(player, helm), true);
	eq(pack_slots_used(player), z_info->pack_size + 1);
	eq(melt_mithril_item(player, helm), true);
	eq(helm->number, 1);
	eq(pack_slots_used(player), z_info->pack_size + 1);
	eq(count_mithril(&stacks), 35);

	/* The last one of a slot: both lots in the slot it frees */
	eq(melt_mithril_item(player, helm), true);
	eq(pack_slots_used(player), z_info->pack_size);
	eq(count_mithril(&stacks), 70);
	eq(stacks, 1);

	/* A worn one is refused: the overflow slot gives no room */
	empty_pack();
	other = give_mithril_item("Mithril Helm", 1, 40, true);
	helm = give_mithril_item("Mithril Helm", 3, 35, false);
	fill_pack(0);
	eq(melt_mithril_item(player, helm), true);
	n_msgs = 0;
	eq(melt_mithril_item(player, other), false);
	require(object_is_equipped(player->body, other));
	eq(count_mithril(&stacks), 35);
	eq(n_msgs, 2);
	require(streq(msgs[1], "You must free up another slot."));

	empty_pack();
	take_off_helm();
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	get_check_hook = old_hook;
	ok;
}

static struct object *work;
static int work_cost;

static struct object *finished_work(struct smithing_cost *cost)
{
	memset(cost, 0, sizeof(*cost));
	cost->mithril = work_cost;
	return work;
}

/* Finish a mattock which costs some mithril */
static void finish_smithing(int mithril)
{
	struct object *(*old_hook)(struct smithing_cost *) = smith_object_hook;

	work = make_obj(TV_DIGGING, "Mattock");
	work_cost = mithril;
	smith_object_hook = finished_work;
	player->upkeep->smithing = true;
	cmd_set_repeat(1);
	do_cmd_smith_aux(false);
	cmd_cancel_repeat();
	smith_object_hook = old_hook;
	object_delete(cave, &work);
}

static bool has_mattock(void)
{
	struct object *obj;

	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->tval == TV_DIGGING) return true;
	}
	return false;
}

/* Mithril is paid from the last pack slot backwards, before the new item
 * needs a slot (cmd4.c:2780-2810, 6246); the stacks are combined before the
 * pack overflows (dungeon.c:1724-1756), so a slot freed by combining them
 * also keeps the new item */
static int test_pay_mithril(void *state) {
	const struct {
		int first, second, cost, left;
		bool slot_emptied, room;
	} cases[] = {
		{ 99, 40, 50, 89, true, true },
		{ 99, 50, 120, 29, true, true },
		{ 60, 0, 50, 10, false, false },
		{ 60, 0, 60, 0, true, true },
		{ 40, 99, 50, 89, false, true },
		{ 30, 99, 40, 89, false, true },
		{ 90, 99, 40, 149, false, false },
	};
	size_t i;
	int full;

	fresh();

	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	for (full = 0; full < 2; full++) {
		for (i = 0; i < N_ELEMENTS(cases); i++) {
			struct object *first, *second = NULL;
			int stacks, slots;

			empty_pack();
			/* The stacks are made apart, as they would combine */
			first = make_obj(TV_METAL, "Piece of Mithril");
			first->number = cases[i].first;
			if (full) fill_pack(cases[i].second ? 2 : 1);
			inven_carry(player, first, false, false);
			if (cases[i].second) {
				second = make_obj(TV_METAL, "Piece of Mithril");
				second->number = cases[i].second;
				inven_carry(player, second, false, false);
			}
			slots = pack_slots_used(player);
			if (full) eq(slots, z_info->pack_size);

			n_msgs = 0;
			finish_smithing(cases[i].cost);
			require(n_msgs > 1);
			require(strstr(msgs[1], "of Mithril"));
			eq(count_mithril(&stacks), cases[i].left);
			/* Then the stacks were combined */
			eq(stacks, (cases[i].left + 98) / 99);
			/* It has a slot if one was free or has been made */
			eq(has_mattock(), !full || cases[i].room);
			eq(count_msgs("Your pack overflows!"), full && !cases[i].room);
			/* A new item let in by combining leaves the overflow slot for
			 * its sorted place */
			if (full && cases[i].room && !cases[i].slot_emptied) {
				eq(count_msgs("You reorder some items in your pack."), 1);
			}
		}
	}

	/* Stacks kept apart by an inscription show which one paid */
	{
		struct object *first, *second;

		empty_pack();
		first = make_obj(TV_METAL, "Piece of Mithril");
		first->number = 40;
		first->note = quark_add("keep");
		inven_carry(player, first, false, false);
		second = make_obj(TV_METAL, "Piece of Mithril");
		second->number = 99;
		inven_carry(player, second, false, false);
		finish_smithing(50);
		eq(first->number, 40);
		eq(second->number, 49);
	}
	empty_pack();
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	ok;
}

/* A self-made artefact is drawn in its kind's colour */
static int test_art_colour(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Dagger");
	struct artifact art;

	require(obj);
	memset(&art, 0, sizeof(art));
	add_artefact_details(&art, obj);
	eq(art.d_attr, obj->kind->d_attr);
	require(art.d_attr != COLOUR_DARK);
	object_delete(NULL, &obj);
	ok;
}

/* Smith one artefact and give it to the player */
static struct object *smith_artefact(const char *name)
{
	struct object *(*old_hook)(struct smithing_cost *) = smith_object_hook;
	static struct artifact art;
	struct object *obj;

	work = make_obj(TV_SWORD, "Dagger");
	memset(&art, 0, sizeof(art));
	add_artefact_details(&art, work);
	art.name = (char *) name;
	work->artifact = &art;
	work_cost = 0;
	smith_object_hook = finished_work;
	player->upkeep->smithing = true;
	cmd_set_repeat(1);
	do_cmd_smith_aux(false);
	cmd_cancel_repeat();
	smith_object_hook = old_hook;
	work->artifact = NULL;
	object_delete(cave, &work);
	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->artifact && streq(obj->artifact->name, name)) return obj;
	}
	return NULL;
}

/* Earlier self-made artefacts stay valid when another is made, though the
 * artefact array moves */
static int test_three_artefacts(void *state) {
	const char *names[] = { "of Testing", "of Probing", "of Checking" };
	struct object *made[3];
	const struct artifact *old_info = a_info;
	const struct artifact *drop_art = NULL;
	struct object *floor_obj, *held_obj;
	struct monster *mon;
	struct loc floor_grid, mon_grid;
	bool dummy;
	int r, k;
	size_t i, j;

	fresh();
	empty_pack();

	/* A monster drop that names an artefact */
	for (r = 0; r < z_info->r_max && !drop_art; r++) {
		struct monster_drop *d;
		for (d = r_info[r].drops; d; d = d->next) {
			if (d->art) {
				drop_art = d->art;
				break;
			}
		}
	}
	require(drop_art);
	require(drop_art == &a_info[drop_art->aidx]);

	/* An artefact on the floor and one held by a monster */
	floor_grid = loc(0, 0);
	mon_grid = loc(0, 0);
	for (k = 0; k < 9 * 9; k++) {
		struct loc grid = loc_sum(player->grid, loc(k % 9 - 4, k / 9 - 4));
		if (!square_in_bounds_fully(cave, grid) ||
				loc_eq(grid, player->grid)) continue;
		if (!floor_grid.x && square_canputitem(cave, grid)) {
			floor_grid = grid;
		} else if (!mon_grid.x && square_isempty(cave, grid)) {
			mon_grid = grid;
		}
	}
	/* No empty grid for the monster: make one next to the player */
	for (k = 0; !mon_grid.x && k < 8; k++) {
		struct loc grid = loc_sum(player->grid, ddgrid_ddd[k]);
		if (loc_eq(grid, floor_grid) || !square_in_bounds_fully(cave, grid)
				|| square_isperm(cave, grid)) continue;
		if (square_monster(cave, grid)) delete_monster(cave, grid);
		square_excise_pile(cave, grid);
		square_destroy_trap(cave, grid);
		square_set_feat(cave, grid, FEAT_FLOOR);
		mon_grid = grid;
	}
	require(floor_grid.x && mon_grid.x);
	floor_obj = make_obj(TV_SWORD, "Dagger");
	floor_obj->artifact = lookup_artifact_name("of Fingolfin");
	require(floor_obj->artifact);
	require(floor_carry(cave, floor_grid, floor_obj, &dummy));
	mon = t_add_monster(cave, mon_grid, "Orc soldier");
	require(mon);
	held_obj = make_obj(TV_SWORD, "Dagger");
	held_obj->artifact = lookup_artifact_name("of Barahir");
	require(held_obj->artifact);
	require(monster_carry(cave, mon, held_obj));

	for (i = 0; i < N_ELEMENTS(names); i++) {
		made[i] = smith_artefact(names[i]);
		require(made[i]);
		for (j = 0; j <= i; j++) {
			ptreq(made[j]->artifact, &a_info[made[j]->artifact->aidx]);
			require(streq(made[j]->artifact->name, names[j]));
		}
	}

	/* The array has not moved, so every reference into it is valid */
	ptreq(a_info, old_info);
	ptreq(drop_art, &a_info[drop_art->aidx]);
	ptreq(floor_obj->artifact, lookup_artifact_name("of Fingolfin"));
	ptreq(held_obj->artifact, lookup_artifact_name("of Barahir"));

	square_excise_object(cave, floor_obj->grid, floor_obj);
	object_delete(cave, &floor_obj);
	delete_monster(cave, mon_grid);
	empty_pack();
	ok;
}

/* Self-made artefacts survive a save and reload, and loading them does not
 * move the artefact array (load.c rd_randarts) */
static int test_artefacts_reload(void *state) {
	const struct artifact *info;
	const struct artifact *drop_art = NULL;
	struct object *obj;
	int r, found = 0;
	struct monster_drop *d;

	require(smith_artefact("of Saving"));
	require(savefile_save("TestSmithing"));

	play_again = true;
	wipe_mon_list(cave, player);
	cleanup_angband();
	init_angband();
	play_again = false;
	info = a_info;
	require(savefile_load("TestSmithing", false));
	file_delete("TestSmithing");
	ptreq(a_info, info);

	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->artifact && obj->artifact->aidx >= z_info->a_file_max) {
			ptreq(obj->artifact, &a_info[obj->artifact->aidx]);
			if (streq(obj->artifact->name, "of Saving")) found++;
		}
	}
	eq(found, 1);
	for (r = 0; r < z_info->r_max && !drop_art; r++) {
		for (d = r_info[r].drops; d; d = d->next) {
			if (d->art) drop_art = d->art;
		}
	}
	require(drop_art);
	ptreq(drop_art, &a_info[drop_art->aidx]);
	ok;
}

static struct object *resumed_work(struct smithing_cost *cost)
{
	memset(cost, 0, sizeof(*cost));
	return &player->smith_work->obj;
}

/* Save, clear the game and load again */
static bool reload(void)
{
	if (!savefile_save("TestSmithing")) return false;
	play_again = true;
	wipe_mon_list(cave, player);
	cleanup_angband();
	init_angband();
	play_again = false;
	if (!savefile_load("TestSmithing", false)) return false;
	file_delete("TestSmithing");
	return true;
}

/* An interrupted artefact is saved and loaded with its name, properties
 * and remaining turns (Sil-Q save.c:1313-1314, load.c:1150-1159), and can
 * then be finished */
static int test_work_reload(void *state) {
	struct object *(*old_hook)(struct smithing_cost *) = smith_object_hook;
	struct object *obj = make_obj(TV_SWORD, "Dagger");
	struct object *made = NULL;
	uint16_t aidx;

	require(obj);
	wipe_smithing_work(player);
	object_copy(&player->smith_work->obj, obj);
	object_copy(&player->smith_work->plain, obj);
	object_delete(cave, &obj);
	player->smith_work->obj.att = 3;
	my_strcpy(player->smith_work->art_name, "of Resuming",
		sizeof(player->smith_work->art_name));
	player->smith_work->art.name = player->smith_work->art_name;
	player->smith_work->obj.artifact = &player->smith_work->art;
	add_artefact_details(&player->smith_work->art, &player->smith_work->obj);
	player->smithing_leftover = 7;

	require(reload());
	eq(player->smithing_leftover, 7);
	require(player->smith_work->loaded);
	require(player->smith_work->obj.kind);
	ptreq(player->smith_work->obj.kind,
		lookup_kind(TV_SWORD, lookup_sval(TV_SWORD, "Dagger")));
	eq(player->smith_work->obj.att, 3);
	ptreq(player->smith_work->obj.artifact, &player->smith_work->art);
	require(streq(player->smith_work->art.name, "of Resuming"));

	/* The smithing menu completes the artefact from the item */
	add_artefact_details(&player->smith_work->art, &player->smith_work->obj);
	eq(player->smith_work->art.att, 3);
	require(player->smith_work->plain.kind);
	eq(player->smith_work->plain.att, player->smith_work->plain.kind->att);

	/* Resuming takes the turns left and makes the artefact */
	aidx = z_info->a_max;
	eq(player->smith_work->art.aidx, aidx);
	smith_object_hook = resumed_work;
	player->upkeep->smithing = false;
	do_cmd_smith_aux(false);
	eq(cmd_get_nrepeats(), 7);
	cmd_set_repeat(1);
	do_cmd_smith_aux(false);
	cmd_cancel_repeat();
	smith_object_hook = old_hook;
	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->artifact && streq(obj->artifact->name, "of Resuming")) {
			made = obj;
		}
	}
	require(made);
	eq(made->att, 3);
	eq(z_info->a_max, aidx + 1);
	eq(player->smithing_leftover, 0);
	ok;
}

/* A ring keeps its special bonus through a reload */
static int test_work_reload_pval(void *state) {
	struct object *obj = make_obj(TV_RING, "Strength");

	require(obj);
	wipe_smithing_work(player);
	obj->pval = 2;
	obj->modifiers[OBJ_MOD_STR] = 2;
	object_copy(&player->smith_work->obj, obj);
	object_delete(cave, &obj);
	player->smithing_leftover = 4;
	require(reload());
	eq(player->smithing_leftover, 4);
	eq(player->smith_work->obj.pval, 2);
	eq(player->smith_work->obj.modifiers[OBJ_MOD_STR], 2);
	null(player->smith_work->obj.artifact);
	ok;
}

/* An artefact design keeps its slay, brand, ability and kind property
 * marks through a reload */
static int test_work_reload_props(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Dagger");
	struct smithing_work *w;
	struct ability *power = lookup_ability(SKILL_MELEE, "Power");

	require(obj);
	require(power);
	wipe_smithing_work(player);
	w = player->smith_work;
	object_copy(&w->obj, obj);
	object_copy(&w->plain, obj);
	object_delete(cave, &obj);
	w->obj.slays = mem_zalloc(z_info->slay_max * sizeof(bool));
	w->obj.slays[1] = true;
	w->obj.brands = mem_zalloc(z_info->brand_max * sizeof(bool));
	w->obj.brands[1] = true;
	add_ability(&w->obj.abilities, power);
	w->kind_prop_chosen = mem_zalloc((z_info->property_max + 1)
		* sizeof(bool));
	w->kind_prop_chosen[2] = true;
	my_strcpy(w->art_name, "of Properties", sizeof(w->art_name));
	w->art.name = w->art_name;
	w->obj.artifact = &w->art;
	player->smithing_leftover = 5;

	require(reload());
	w = player->smith_work;
	power = lookup_ability(SKILL_MELEE, "Power");
	eq(player->smithing_leftover, 5);
	require(w->obj.slays && w->obj.slays[1]);
	require(w->obj.brands && w->obj.brands[1]);
	require(locate_ability(w->obj.abilities, power));
	require(w->kind_prop_chosen);
	require(w->kind_prop_chosen[2]);
	require(!w->kind_prop_chosen[1]);
	ptreq(w->obj.artifact, &w->art);
	add_artefact_details(&w->art, &w->obj);
	require(w->art.slays && w->art.slays[1]);
	require(w->art.brands && w->art.brands[1]);
	require(locate_ability(w->art.abilities, power));
	ok;
}

/* A savefile from before the item was saved (gear block version 1) loads
 * with nothing to resume */
static int test_work_gear_v1(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Dagger");
	FILE *f;
	long len;
	char *data;
	long i;
	bool patched = false;

	require(obj);
	wipe_smithing_work(player);
	object_copy(&player->smith_work->obj, obj);
	object_delete(cave, &obj);
	player->smithing_leftover = 6;
	require(savefile_save("TestSmithing"));

	/* Mark the gear block as version 1 */
	f = fopen("TestSmithing", "r+b");
	require(f);
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	data = mem_alloc(len);
	require(fread(data, 1, len, f) == (size_t) len);
	for (i = 0; i + 20 <= len && !patched; i++) {
		if (!memcmp(data + i, "gear\0\0\0\0\0\0\0\0\0\0\0\0", 16)) {
			eq(data[i + 16], 2);
			data[i + 16] = 1;
			patched = true;
		}
	}
	require(patched);
	fseek(f, 0, SEEK_SET);
	require(fwrite(data, 1, len, f) == (size_t) len);
	fclose(f);
	mem_free(data);

	play_again = true;
	wipe_mon_list(cave, player);
	cleanup_angband();
	init_angband();
	play_again = false;
	require(savefile_load("TestSmithing", false));
	file_delete("TestSmithing");
	eq(player->smithing_leftover, 0);
	null(player->smith_work->obj.kind);
	require(!player->smith_work->loaded);
	ok;
}

/* Finished or abandoned work is not saved */
static int test_work_none(void *state) {
	struct object *obj = make_obj(TV_SWORD, "Dagger");

	require(obj);
	wipe_smithing_work(player);
	object_copy(&player->smith_work->obj, obj);
	object_delete(cave, &obj);
	player->smithing_leftover = 0;
	require(reload());
	eq(player->smithing_leftover, 0);
	null(player->smith_work->obj.kind);
	require(!player->smith_work->loaded);
	ok;
}

/* Interrupted with one turn left, the work is resumed and the item made */
static int test_interrupt_last_turn(void *state) {
	struct object *(*old_hook)(struct smithing_cost *) = smith_object_hook;
	bool made = false;
	struct object *obj;

	fresh();
	empty_pack();
	work = make_obj(TV_DIGGING, "Mattock");
	work_cost = 0;
	smith_object_hook = finished_work;
	player->upkeep->smithing = true;
	player->smithing_leftover = 1;
	cmd_set_repeat(1);
	disturb(player, false);
	require(!player->upkeep->smithing);
	eq(player->smithing_leftover, 1);
	require(!has_mattock());

	/* Resume: one more turn makes it */
	do_cmd_smith_aux(false);
	require(player->upkeep->smithing);
	eq(cmd_get_nrepeats(), 1);
	do_cmd_smith_aux(false);
	cmd_cancel_repeat();
	smith_object_hook = old_hook;
	object_delete(cave, &work);
	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->tval == TV_DIGGING) made = true;
	}
	require(made);
	eq(player->smithing_leftover, 0);
	ok;
}

struct test tests[] = {
	{ "melt_room", test_melt_room },
	{ "art_colour", test_art_colour },
	{ "three_artefacts", test_three_artefacts },
	{ "melt_overfull", test_melt_overfull },
	{ "pay_mithril", test_pay_mithril },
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
	{ "artefacts_reload", test_artefacts_reload },
	{ "interrupt_last_turn", test_interrupt_last_turn },
	{ "work_reload", test_work_reload },
	{ "work_reload_pval", test_work_reload_pval },
	{ "work_none", test_work_none },
	{ "work_reload_props", test_work_reload_props },
	{ "work_gear_v1", test_work_gear_v1 },
	{ NULL, NULL }
};
