/* player/pickup.c */
/* Exercise the 'g' pickup, automatic pickup and the first turn of a rest. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "cmd-core.h"
#include "cmds.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "message.h"
#include "mon-make.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-util.h"
#include "trap.h"
#include "z-quark.h"

static void empty_gear(struct player *p) {
	while (p->gear) {
		struct object *curr = p->gear;
		bool none_left = false;

		if (object_is_equipped(p->body, curr)) curr = inven_takeoff(curr);
		curr = gear_object_for_use(p, curr, curr->number, false,
			&none_left);
		object_free(curr);
	}
	p->upkeep->total_weight = 0;
}

static struct object *floor_object(int tval, int sval, int num) {
	struct object_kind *kind = lookup_kind(tval, sval);
	struct object *obj;
	bool dummy;

	if (!kind) return NULL;
	obj = object_new();
	object_prep(obj, kind, 0, RANDOMISE);
	obj->number = num;
	object_know(obj);
	object_flavor_aware(player, obj);
	if (!floor_carry(cave, player->grid, obj, &dummy)) return NULL;
	return obj;
}

/*
 * Leave nothing on the level that could disturb the player: searching while
 * resting may find a hidden trap or door, and a monster may come into view
 */
static void quiet_level(void) {
	struct loc grid;
	int i;

	for (i = cave_monster_max(cave) - 1; i > 0; i--) {
		if (cave_monster(cave, i)->race) delete_monster_idx(cave, i);
	}
	for (grid.y = 0; grid.y < cave->height; grid.y++) {
		for (grid.x = 0; grid.x < cave->width; grid.x++) {
			if (square_issecretdoor(cave, grid)) {
				square_set_feat(cave, grid, FEAT_CLOSED);
			}
			square_destroy_trap(cave, grid);
		}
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
	prepare_next_level(player);
	on_new_level();
	object_pile_free(cave, square_object(cave, player->grid));
	square_set_obj(cave, player->grid, NULL);
	quiet_level();
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

/* 'g' takes the whole pile in one turn */
static int test_pickup_all(void *state) {
	empty_gear(player);
	require(floor_object(TV_CLOAK, 1, 1));
	require(floor_object(TV_FLASK, 1, 3));
	require(floor_object(TV_SWORD, 1, 1));
	player->upkeep->energy_use = 0;
	player_pickup_all(player);
	null(square_object(cave, player->grid));
	eq(pack_slots_used(player), 3);
	eq(player->upkeep->energy_use, z_info->move_energy);
	ok;
}

/* 'g' with nothing to take uses no time */
static int test_pickup_nothing(void *state) {
	empty_gear(player);
	null(square_object(cave, player->grid));
	player->upkeep->energy_use = 0;
	player_pickup_all(player);
	eq(player->upkeep->energy_use, 0);
	ok;
}

/* Automatic pickup: kind settings and thrown objects, not inscriptions */
static int test_autopickup(void *state) {
	struct object *obj;

	empty_gear(player);
	player->previous_action[0] = ACTION_MISC;

	/* Inscribed =g, normal setting: left */
	obj = floor_object(TV_FLASK, 1, 1);
	require(obj);
	obj->kind->pickup = KIND_PICKUP_NORMAL;
	obj->note = quark_add("=g");
	player_autopickup_top(player);
	ptreq(square_object(cave, player->grid), obj);

	/* Always pickup: taken, for free */
	obj->kind->pickup = KIND_PICKUP_ALWAYS;
	player->upkeep->energy_use = 0;
	player_autopickup_top(player);
	null(square_object(cave, player->grid));
	eq(player->upkeep->energy_use, 0);
	eq(pack_slots_used(player), 1);

	/* Thrown by the player, never pickup: left */
	obj = floor_object(TV_SWORD, 1, 1);
	require(obj);
	obj->notice |= OBJ_NOTICE_PICKUP;
	obj->kind->pickup = KIND_PICKUP_NEVER;
	player_autopickup_top(player);
	ptreq(square_object(cave, player->grid), obj);

	/* Thrown by the player, normal setting: taken */
	obj->kind->pickup = KIND_PICKUP_NORMAL;
	player_autopickup_top(player);
	null(square_object(cave, player->grid));
	eq(pack_slots_used(player), 2);
	ok;
}

/* The first turn of a rest neither counts down nor searches */
static int test_rest_first_turn(void *state) {
	player_resting_set_count(player, 5);
	player_resting_step_turn(player, true);
	eq(player_resting_count(player), 5);
	player_resting_step_turn(player, false);
	eq(player_resting_count(player), 4);
	player_resting_cancel(player, false);
	ok;
}

/* Empty the player's square */
static void empty_square(void) {
	object_pile_free(cave, square_object(cave, player->grid));
	square_set_obj(cave, player->grid, NULL);
}

/* Put an object in the pack */
static struct object *pack_object(int tval, int sval, int num) {
	struct object *obj = object_new();

	object_prep(obj, lookup_kind(tval, sval), 0, RANDOMISE);
	obj->number = num;
	object_know(obj);
	object_flavor_aware(player, obj);
	inven_carry(player, obj, false, false);
	return obj;
}

/* Fill the pack's free slots with things that do not stack */
static void fill_pack(void) {
	while (pack_slots_used(player) < z_info->pack_size) {
		pack_object(TV_STAFF, 3, 1);
	}
}

/* Check that a recent message, 0 being the newest, starts with a text */
static bool msg_is(int age, const char *text) {
	return prefix(message_str(age), text);
}

/* 'g' with a full pack refuses what does not fit, and takes no time */
static int test_pickup_no_room(void *state) {
	struct object *obj;

	empty_gear(player);
	empty_square();
	fill_pack();
	player->upkeep->total_weight = 0;
	obj = floor_object(TV_FLASK, 1, 3);
	require(obj);
	player->upkeep->energy_use = 0;
	player_pickup_all(player);
	ptreq(square_object(cave, player->grid), obj);
	eq(player->upkeep->energy_use, 0);
	require(msg_is(0, "You have no room for 3 Flasks of oil."));

	/* Ammunition gets an empty quiver slot only if the player fired it */
	empty_square();
	obj = floor_object(TV_ARROW, 1, 3);
	require(obj);
	player_pickup_all(player);
	ptreq(square_object(cave, player->grid), obj);
	obj->notice |= OBJ_NOTICE_PICKUP;
	player_pickup_all(player);
	null(square_object(cave, player->grid));
	require(object_is_in_quiver(player, obj));
	eq(obj->number, 3);
	require(!(obj->notice & OBJ_NOTICE_PICKUP));
	eq(player->upkeep->energy_use, z_info->move_energy);
	eq(pack_slots_used(player), z_info->pack_size);
	ok;
}

/* 'g' tests the weight of one of a stack, not of the whole stack */
static int test_pickup_weight(void *state) {
	int limit = (weight_limit(player->state) * 3) / 2;
	struct object *obj;

	empty_gear(player);
	empty_square();
	obj = floor_object(TV_FLASK, 1, 5);
	require(obj);

	player->upkeep->total_weight = limit - obj->weight + 1;
	player->upkeep->energy_use = 0;
	player_pickup_all(player);
	ptreq(square_object(cave, player->grid), obj);
	eq(player->upkeep->energy_use, 0);
	require(msg_is(0, "You cannot lift 5 Flasks of oil."));

	player->upkeep->total_weight = limit - obj->weight;
	player_pickup_all(player);
	null(square_object(cave, player->grid));
	eq(obj->number, 5);
	eq(player->upkeep->energy_use, z_info->move_energy);
	ok;
}

/* Automatic pickup takes the whole stack whatever it weighs */
static int test_autopickup_weight(void *state) {
	struct object *obj;

	empty_gear(player);
	empty_square();
	obj = floor_object(TV_FLASK, 1, 5);
	require(obj);
	obj->kind->pickup = KIND_PICKUP_NORMAL;
	obj->notice |= OBJ_NOTICE_PICKUP;
	player->upkeep->total_weight = 2 * weight_limit(player->state);
	require(player_autopickup_top(player));
	null(square_object(cave, player->grid));
	eq(obj->number, 5);
	require(!(obj->notice & OBJ_NOTICE_PICKUP));
	ok;
}

/* What does not fit in a stack overflows a full pack and is dropped */
static int test_pickup_overflow(void *state) {
	struct object *carried, *obj;
	int weight;

	empty_gear(player);
	empty_square();
	carried = pack_object(TV_FLASK, 1, 97);
	fill_pack();
	player->upkeep->total_weight = 0;
	obj = floor_object(TV_FLASK, 1, 5);
	require(obj);
	weight = obj->weight;
	player_pickup_all(player);
	null(square_object(cave, player->grid));
	eq(carried->number, 99);
	eq(obj->number, 3);
	eq(player->upkeep->total_weight, 5 * weight);
	require(msg_is(2, "You combine them with some items in your pack."));
	require(msg_is(1, "You have 99 Flasks of oil ("));
	require(msg_is(0, "You have 3 Flasks of oil ("));

	/* The newest item is the one that is dropped */
	require(pack_is_overfull());
	ptreq(player->upkeep->inven[z_info->pack_size], obj);
	pack_overflow(NULL);
	eq(pack_slots_used(player), z_info->pack_size);
	eq(player->upkeep->total_weight, 2 * weight);
	require(msg_is(2, "Your pack overflows!"));
	require(msg_is(1, "You drop 3 Flasks of oil ("));
	require(msg_is(0, "You have no more Flasks of oil ("));
	eq(carried->number, 99);
	empty_square();
	ok;
}

/* The mark of a thrown object does not spread or last */
static int test_thrown_mark(void *state) {
	struct object *carried, *obj;

	empty_gear(player);
	empty_square();
	carried = pack_object(TV_FLASK, 1, 1);
	obj = floor_object(TV_FLASK, 1, 2);
	require(obj);
	obj->notice |= OBJ_NOTICE_PICKUP;
	require(player_autopickup_top(player));
	eq(carried->number, 3);
	require(!(carried->notice & OBJ_NOTICE_PICKUP));
	ok;
}

/* An "always pickup" object stays where the player has just dropped it */
static int test_drop_always(void *state) {
	struct object *obj;

	empty_gear(player);
	empty_square();
	obj = pack_object(TV_FLASK, 1, 2);
	obj->kind->pickup = KIND_PICKUP_ALWAYS;
	player->upkeep->playing = true;
	cmdq_push(CMD_DROP);
	cmd_set_arg_item(cmdq_peek(), "item", obj);
	cmd_set_arg_number(cmdq_peek(), "quantity", 2);
	process_player();
	ptreq(square_object(cave, player->grid), obj);

	/* The next command takes it */
	cmdq_push(CMD_HOLD);
	process_player();
	null(square_object(cave, player->grid));
	obj->kind->pickup = KIND_PICKUP_NORMAL;
	ok;
}

/* The first turn of a counted command is followed by automatic pickup */
static int test_autopickup_counted(void *state) {
	struct object *first, *second;

	empty_gear(player);
	empty_square();
	second = floor_object(TV_FLASK, 1, 1);
	first = floor_object(TV_CLOAK, 1, 1);
	require(first && second);
	first->notice |= OBJ_NOTICE_PICKUP;
	second->notice |= OBJ_NOTICE_PICKUP;
	player->upkeep->playing = true;
	cmdq_push_repeat(CMD_HOLD, 3);
	process_player();
	eq(cmd_get_nrepeats(), 2);
	ptreq(square_object(cave, player->grid), second);

	/* The repeats are not */
	process_player();
	process_player();
	eq(cmd_get_nrepeats(), 0);
	ptreq(square_object(cave, player->grid), second);
	ok;
}

/* So is a command that the interface handles by itself, but not an idle turn */
static int test_autopickup_interface(void *state) {
	struct object *obj;

	empty_gear(player);
	empty_square();
	obj = floor_object(TV_FLASK, 1, 1);
	require(obj);
	obj->notice |= OBJ_NOTICE_PICKUP;
	player->upkeep->playing = true;
	player->upkeep->key_handled = false;
	process_player();
	ptreq(square_object(cave, player->grid), obj);
	run_game_loop();
	null(square_object(cave, player->grid));
	eq(player->upkeep->energy_use, 0);
	ok;
}

/* A new character starts without pickup settings */
static int test_birth_resets(void *state) {
	struct object_kind *kind = lookup_kind(TV_FLASK, 1);

	kind->pickup = KIND_PICKUP_ALWAYS;
	ignore_birth_init();
	eq(kind->pickup, KIND_PICKUP_NORMAL);
	ok;
}

/* Count the turns of the rest that is in the command queue */
static int rest_turns(void) {
	int n = 0;

	while (n < 50) {
		process_player();
		if (!player->upkeep->energy_use) break;
		n++;
	}
	return n;
}

/* A rest of n turns takes n + 1, for 1 too, and can be repeated */
static int test_rest_count(void *state) {
	empty_gear(player);
	empty_square();
	player->upkeep->playing = true;
	cmdq_push(CMD_REST);
	cmd_set_arg_choice(cmdq_peek(), "choice", 5);
	eq(rest_turns(), 6);
	cmdq_push(CMD_REPEAT);
	eq(rest_turns(), 6);
	cmdq_push(CMD_REST);
	cmd_set_arg_choice(cmdq_peek(), "choice", 1);
	eq(rest_turns(), 2);
	cmdq_push(CMD_REPEAT);
	eq(rest_turns(), 2);
	ok;
}

/* A full stack neither makes room nor combines */
static int test_pickup_full_stack(void *state) {
	struct object *carried, *obj;

	/* With a free slot the objects become a new pack item */
	empty_gear(player);
	empty_square();
	carried = pack_object(TV_FLASK, 1, 99);
	player->upkeep->total_weight = 0;
	obj = floor_object(TV_FLASK, 1, 5);
	require(obj);
	msg("Mark.");
	player_pickup_all(player);
	null(square_object(cave, player->grid));
	eq(carried->number, 99);
	eq(obj->number, 5);
	eq(pack_slots_used(player), 2);
	require(msg_is(0, "You have 5 Flasks of oil ("));
	require(msg_is(1, "Mark."));

	/* With a full pack they are refused */
	empty_gear(player);
	carried = pack_object(TV_FLASK, 1, 99);
	fill_pack();
	player->upkeep->total_weight = 0;
	obj = floor_object(TV_FLASK, 1, 5);
	require(obj);
	player->upkeep->energy_use = 0;
	player_pickup_all(player);
	ptreq(square_object(cave, player->grid), obj);
	eq(player->upkeep->energy_use, 0);
	require(msg_is(0, "You have no room for 5 Flasks of oil."));
	obj->notice |= OBJ_NOTICE_PICKUP;
	require(!player_autopickup_top(player));

	/* A full stack from the floor stays whole */
	empty_gear(player);
	empty_square();
	carried = pack_object(TV_FLASK, 1, 5);
	player->upkeep->total_weight = 0;
	obj = floor_object(TV_FLASK, 1, 99);
	require(obj);
	player_pickup_all(player);
	require(msg_is(0, "You have 99 Flasks of oil ("));
	combine_pack(player);
	eq(carried->number, 5);
	eq(obj->number, 99);
	ok;
}

/* A full stack in the quiver takes no more ammunition */
static int test_full_quiver(void *state) {
	struct object *quiver, *obj;

	empty_gear(player);
	empty_square();
	quiver = pack_object(TV_ARROW, 1, 99);
	inven_wield(quiver, wield_slot(quiver));
	require(object_is_in_quiver(player, quiver));
	obj = floor_object(TV_ARROW, 1, 5);
	require(obj);
	require(!inven_combine(player, obj, true));
	player->upkeep->total_weight = 0;
	player_pickup_all(player);
	eq(quiver->number, 99);
	eq(obj->number, 5);
	require(!object_is_in_quiver(player, obj));
	ok;
}

/* Fired ammunition returns to the quiver before the pack overflows */
static int test_fired_before_overflow(void *state) {
	struct object *arrows, *obj;

	empty_gear(player);
	empty_square();
	pack_object(TV_FLASK, 1, 97);
	fill_pack();
	player->upkeep->total_weight = 0;
	arrows = floor_object(TV_ARROW, 1, 3);
	obj = floor_object(TV_FLASK, 1, 5);
	require(arrows && obj);
	arrows->notice |= OBJ_NOTICE_PICKUP;
	player_pickup_all(player);
	require(object_is_in_quiver(player, arrows));
	require(msg_is(1, "You have 3 Flasks of oil ("));
	require(msg_is(0, "In your quiver you have 3 Arrows"));
	require(pack_is_overfull());
	pack_overflow(NULL);
	require(msg_is(1, "You drop 3 Flasks of oil ("));
	empty_square();
	ok;
}

/* Wear an object which has just been put in the pack */
static struct object *worn_object(int tval, const char *name) {
	struct object *obj = pack_object(tval, lookup_sval(tval, name), 1);

	inven_wield(obj, wield_slot(obj));
	return obj;
}

/* An item taken off with a full pack is the one that is dropped */
static int test_takeoff_overflow(void *state) {
	struct object *sword;
	char label;

	empty_gear(player);
	empty_square();
	sword = worn_object(TV_SWORD, "Longsword");
	fill_pack();
	ptreq(inven_takeoff(sword), sword);
	label = gear_to_label(player, sword);
	ptreq(player->upkeep->inven[z_info->pack_size], sword);
	require(suffix(message_str(0), format("(%c).", label)));
	pack_overflow(NULL);
	ptreq(square_object(cave, player->grid), sword);
	require(msg_is(1, "You drop a Longsword"));
	require(suffix(message_str(1), format("(%c).", label)));
	require(suffix(message_str(0), format("(%c).", label)));
	ok;
}

/* An item taken off joins a similar stack in the pack, unless it is full */
static int test_takeoff_combine(void *state) {
	struct object *worn, *stack;

	empty_gear(player);
	stack = pack_object(TV_CLOAK, 1, 3);
	inven_wield(stack, wield_slot(stack));
	worn = slot_object(player, wield_slot(stack));
	require(worn && worn != stack);
	eq(stack->number, 2);
	ptreq(inven_takeoff(worn), stack);
	eq(stack->number, 3);
	eq(pack_slots_used(player), 1);
	eq(player->upkeep->total_weight, 3 * stack->weight);
	eq(player->upkeep->equip_cnt, 0);
	require(msg_is(0, "You were wearing a "));

	inven_wield(stack, wield_slot(stack));
	worn = slot_object(player, wield_slot(stack));
	stack->number = 99;
	ptreq(inven_takeoff(worn), worn);
	eq(stack->number, 99);
	eq(worn->number, 1);
	ok;
}

/* Wielding from the floor with a full pack drops what was wielded */
static int test_wield_overflow(void *state) {
	struct object *sword, *shield, *axe;

	empty_gear(player);
	empty_square();
	sword = worn_object(TV_SWORD, "Longsword");
	shield = worn_object(TV_SHIELD, "Round Shield");
	fill_pack();
	axe = floor_object(TV_SWORD, lookup_sval(TV_SWORD, "Greatsword"), 1);
	require(axe);
	inven_wield(axe, wield_slot(axe));

	/* The sword makes way for the shield; the shield waits for a turn */
	require(msg_is(5, "You were wielding a Longsword"));
	require(msg_is(4, "Your pack overflows!"));
	require(msg_is(3, "You drop a Longsword"));
	require(msg_is(2, "You have no more Longswords"));
	require(msg_is(1, "You were wearing a Round Shield"));
	require(msg_is(0, "You are wielding a Greatsword"));
	require(object_is_equipped(player->body, axe));
	ptreq(square_object(cave, player->grid), sword);
	ptreq(player->upkeep->inven[z_info->pack_size], shield);
	pack_overflow(NULL);
	require(msg_is(1, "You drop a Round Shield"));
	require(!object_is_carried(player, shield));
	eq(pack_slots_used(player), z_info->pack_size);
	empty_square();
	ok;
}

/* The replaced item is labelled with its place once the new one has left */
static int test_wield_label(void *state) {
	struct object *sword, *dagger;

	empty_gear(player);
	sword = worn_object(TV_SWORD, "Longsword");
	dagger = pack_object(TV_SWORD, lookup_sval(TV_SWORD, "Dagger"), 1);
	inven_wield(dagger, wield_slot(dagger));
	ptreq(player->upkeep->inven[0], sword);
	require(msg_is(1, "You were wielding a Longsword"));
	require(suffix(message_str(1), "(a)."));
	ok;
}

/* Give the command to wield an object */
static void command_wield(struct object *obj) {
	cmdq_push(CMD_WIELD);
	cmd_set_arg_item(cmdq_peek(), "item", obj);
	cmdq_pop(CTX_GAME);
}

/* Wielding ammunition takes the whole stack if one of it can be lifted */
static int test_wield_ammo_weight(void *state) {
	int limit = (weight_limit(player->state) * 3) / 2;
	struct object *quiver, *obj;
	int weight;

	empty_gear(player);
	empty_square();
	quiver = floor_object(TV_ARROW, 1, 40);
	require(quiver);
	weight = quiver->weight;
	player->upkeep->total_weight = limit - weight;
	command_wield(quiver);
	require(object_is_in_quiver(player, quiver));
	eq(quiver->number, 40);
	null(square_object(cave, player->grid));
	eq(player->upkeep->total_weight, limit + 39 * weight);

	/* The same when it joins a stack in the quiver */
	player->upkeep->total_weight = limit - weight;
	obj = floor_object(TV_ARROW, 1, 30);
	require(obj);
	command_wield(obj);
	eq(quiver->number, 70);
	null(square_object(cave, player->grid));
	eq(player->upkeep->total_weight, limit + 29 * weight);

	/* Moving arrows from the pack does not change the weight */
	obj = pack_object(TV_ARROW, 1, 10);
	player->upkeep->total_weight = 80 * weight;
	command_wield(obj);
	eq(quiver->number, 80);
	eq(player->upkeep->total_weight, 80 * weight);
	ok;
}

/* The Iron Crown cannot be chosen to be worn */
static int test_wear_crown(void *state) {
	struct object *obj = object_new();

	object_prep(obj, lookup_kind(TV_CROWN, 1), 0, RANDOMISE);
	require(obj_can_wear(obj));
	obj->artifact = lookup_artifact_name("of Morgoth");
	require(obj->artifact);
	require(!obj_can_wear(obj));
	obj->artifact = NULL;
	object_free(obj);
	ok;
}

/* What is left of a completed rest does not pick anything up */
static int test_rest_end_pickup(void *state) {
	struct object *first, *second;

	empty_gear(player);
	empty_square();
	second = floor_object(TV_FLASK, 1, 1);
	first = floor_object(TV_CLOAK, 1, 1);
	require(first && second);
	first->notice |= OBJ_NOTICE_PICKUP;
	second->notice |= OBJ_NOTICE_PICKUP;
	player->upkeep->playing = true;
	player->upkeep->key_handled = false;
	player->chp = player->mhp - 1;
	cmdq_push(CMD_REST);
	cmd_set_arg_choice(cmdq_peek(), "choice", REST_COMPLETE);
	process_player();
	require(player_is_resting(player));
	ptreq(square_object(cave, player->grid), second);
	player->chp = player->mhp;
	player->csp = player->msp;
	process_player();
	require(!player_is_resting(player));
	ptreq(square_object(cave, player->grid), second);
	empty_square();
	ok;
}

static int gear_weight(void) {
	struct object *obj;
	int weight = 0;

	for (obj = player->gear; obj; obj = obj->next) {
		weight += obj->number * obj->weight;
	}
	return weight;
}

/* Arrows dropped from the quiver are taken off it first; only like arrows in
 * the pack are described as left (object2.c:5233-5262) */
static int test_drop_quiver(void *state) {
	int sval = lookup_sval(TV_ARROW, "Arrow");
	struct object *ammo;

	empty_gear(player);
	empty_square();
	ammo = worn_object(TV_ARROW, "Arrow");
	ammo->number = 20;
	player->upkeep->total_weight = gear_weight();
	inven_drop(ammo, 5);
	require(msg_is(2, "You have removed from your quiver 5 Arrows ("));
	require(msg_is(1, "You drop 5 Arrows ("));
	require(msg_is(0, "You have no more Arrows ("));
	eq(ammo->number, 15);
	eq(square_object(cave, player->grid)->number, 5);
	eq(player->upkeep->total_weight, gear_weight());

	/* With some in the pack too */
	ammo->number = 99;
	pack_object(TV_ARROW, sval, 60);
	inven_drop(ammo, 49);
	require(msg_is(2, "You have removed from your quiver 49 Arrows ("));
	require(msg_is(1, "You drop 49 Arrows ("));
	require(msg_is(0, "You have 60 Arrows ("));
	eq(ammo->number, 50);

	/* All of them */
	inven_drop(ammo, 50);
	require(msg_is(2, "You have removed from your quiver 50 Arrows ("));
	require(msg_is(1, "You drop 50 Arrows ("));
	require(msg_is(0, "You have 60 Arrows ("));
	null(equipped_item_by_slot_name(player, "first quiver"));
	empty_gear(player);
	empty_square();
	ok;
}

/* A lantern emptied from a stack goes back to the pack, overfilling a full
 * one, without changing the burden (cmd3.c:1695-1724) */
static int test_refuel_lantern_stack(void *state) {
	int sval = lookup_sval(TV_LIGHT, "Brass Lantern");
	struct object *lamp, *stack;

	empty_gear(player);
	empty_square();
	lamp = worn_object(TV_LIGHT, "Brass Lantern");
	stack = pack_object(TV_LIGHT, sval, 2);
	stack->timeout = 500;
	lamp->timeout = 1000;
	fill_pack();
	player->upkeep->total_weight = gear_weight();
	cmdq_push(CMD_USE);
	cmd_set_arg_item(cmdq_peek(), "item", stack);
	cmdq_pop(CTX_GAME);
	require(msg_is(0, "You fuel your lamp."));
	eq(lamp->timeout, 1500);
	eq(stack->number, 1);
	null(square_object(cave, player->grid));
	eq(pack_slots_used(player), z_info->pack_size + 1);
	eq(player->upkeep->total_weight, gear_weight());
	pack_overflow(NULL);
	require(msg_is(2, "Your pack overflows!"));
	require(msg_is(1, "You drop a Brass Lantern (0 turns) ("));
	require(msg_is(0, "You have no more Brass Lanterns (0 turns) ("));
	eq(player->upkeep->total_weight, gear_weight());
	empty_gear(player);
	empty_square();
	ok;
}

/* Pickup does not combine with the item in the overflow slot
 * (object2.c:4764, 4905) */
static int test_pickup_not_overflow(void *state) {
	struct object *obj;

	empty_gear(player);
	empty_square();
	pack_object(TV_FLASK, 1, 97);
	fill_pack();
	player->upkeep->total_weight = 0;
	require(floor_object(TV_FLASK, 1, 60));
	player_pickup_all(player);
	require(pack_is_overfull());
	eq(player->upkeep->inven[z_info->pack_size]->number, 58);
	obj = floor_object(TV_FLASK, 1, 60);
	require(obj);
	player_pickup_all(player);
	ptreq(square_object(cave, player->grid), obj);
	eq(obj->number, 60);
	require(msg_is(0, "You have no room for 60 Flasks of oil."));
	empty_gear(player);
	empty_square();
	ok;
}

/* An item taken off that joins a pack stack leaves the overflow waiting */
static int test_takeoff_joins_overfull(void *state) {
	struct object *worn, *stack, *extra;

	empty_gear(player);
	empty_square();
	stack = pack_object(TV_CLOAK, 1, 3);
	inven_wield(stack, wield_slot(stack));
	worn = slot_object(player, wield_slot(stack));
	require(worn && worn != stack);
	fill_pack();
	extra = pack_object(TV_FLASK, 1, 1);
	require(pack_is_overfull());
	ptreq(inven_takeoff(worn), stack);
	eq(stack->number, 3);
	require(pack_is_overfull());
	ptreq(player->upkeep->inven[z_info->pack_size], extra);
	null(square_object(cave, player->grid));
	require(msg_is(0, "You were wearing a "));
	empty_gear(player);
	empty_square();
	ok;
}

/* Inscriptions must match to stack; combining the pack fills stacks and says
 * so even when the merge is partial */
static int test_combine_inscribed(void *state) {
	struct object *a, *b;

	empty_gear(player);
	a = pack_object(TV_FLASK, 1, 60);
	a->note = quark_add("x");
	b = pack_object(TV_FLASK, 1, 60);
	eq(pack_slots_used(player), 2);
	require(!object_stackable(a, b, OSTACK_PACK));
	a->note = 0;
	require(object_stackable(a, b, OSTACK_PACK));
	combine_pack(player);
	eq(pack_slots_used(player), 2);
	eq(a->number + b->number, 120);
	require(a->number == 99 || b->number == 99);
	require(msg_is(0, "You combine some items in your pack."));
	empty_gear(player);
	ok;
}

static struct object *loose_object(int tval, const char *name)
{
	struct object *obj = object_new();

	object_prep(obj, lookup_kind(tval, lookup_sval(tval, name)), 0,
		MINIMISE);
	obj->number = 1;
	return obj;
}

/* Skeletons never stack; rings, amulets and lights stack only when both
 * are known (Sil-Q object2.c:1240-1247, 1271-1282) */
static int test_stacking_rules(void *state) {
	struct object *a = loose_object(TV_USELESS, "Human Skeleton");
	struct object *b = loose_object(TV_USELESS, "Human Skeleton");
	int tvals[] = { TV_RING, TV_AMULET };
	const char *names[] = { "Free Action", "Constitution" };
	size_t i;

	object_know(a);
	object_know(b);
	require(!object_stackable(a, b, OSTACK_PACK));
	require(!object_stackable(a, b, OSTACK_FLOOR));
	object_delete(NULL, &a);
	object_delete(NULL, &b);

	for (i = 0; i < N_ELEMENTS(tvals); i++) {
		bool aware;

		a = loose_object(tvals[i], names[i]);
		b = loose_object(tvals[i], names[i]);
		aware = a->kind->aware;
		a->kind->aware = false;
		require(!object_is_known(a));
		require(!object_stackable(a, b, OSTACK_PACK));
		require(!object_stackable(a, b, OSTACK_FLOOR));
		a->kind->aware = true;
		object_know(a);
		object_know(b);
		require(object_stackable(a, b, OSTACK_PACK));
		a->kind->aware = aware;
		object_delete(NULL, &a);
		object_delete(NULL, &b);
	}
	ok;
}

/*
 * Searching marks an object on an adjacent dark floor square even when the
 * floor itself is remembered (Sil-Q only remembers glowing floor); on a
 * remembered glowing floor it does not
 */
static int test_search_marks_dark_object(void *state) {
	struct loc grid = loc_sum(player->grid, loc(1, 0));
	struct object *obj = object_new();
	bool dummy;

	square_set_feat(cave, grid, FEAT_FLOOR);
	sqinfo_off(square(cave, grid)->info, SQUARE_GLOW);
	square_mark(cave, grid);
	object_prep(obj, lookup_kind(TV_FLASK, 1), 0, RANDOMISE);
	require(floor_carry(cave, grid, obj, &dummy));
	obj->marked = false;
	search(player);
	require(obj->marked);

	obj->marked = false;
	sqinfo_on(square(cave, grid)->info, SQUARE_GLOW);
	square_mark(cave, grid);
	search(player);
	require(!obj->marked);
	sqinfo_off(square(cave, grid)->info, SQUARE_GLOW);
	square_excise_object(cave, grid, obj);
	object_delete(cave, &obj);
	ok;
}

const char *suite_name = "player/pickup";
struct test tests[] = {
	{ "pickup all", test_pickup_all },
	{ "stacking rules", test_stacking_rules },
	{ "pickup nothing", test_pickup_nothing },
	{ "autopickup", test_autopickup },
	{ "rest first turn", test_rest_first_turn },
	{ "pickup no room", test_pickup_no_room },
	{ "pickup weight", test_pickup_weight },
	{ "autopickup weight", test_autopickup_weight },
	{ "pickup overflow", test_pickup_overflow },
	{ "thrown mark", test_thrown_mark },
	{ "drop always pickup", test_drop_always },
	{ "autopickup counted", test_autopickup_counted },
	{ "autopickup interface", test_autopickup_interface },
	{ "birth resets", test_birth_resets },
	{ "rest count", test_rest_count },
	{ "pickup full stack", test_pickup_full_stack },
	{ "full quiver", test_full_quiver },
	{ "fired before overflow", test_fired_before_overflow },
	{ "takeoff overflow", test_takeoff_overflow },
	{ "takeoff combine", test_takeoff_combine },
	{ "wield overflow", test_wield_overflow },
	{ "wield label", test_wield_label },
	{ "wield ammo weight", test_wield_ammo_weight },
	{ "wear crown", test_wear_crown },
	{ "rest end pickup", test_rest_end_pickup },
	{ "drop quiver", test_drop_quiver },
	{ "refuel lantern stack", test_refuel_lantern_stack },
	{ "pickup not overflow", test_pickup_not_overflow },
	{ "takeoff joins overfull", test_takeoff_joins_overfull },
	{ "combine inscribed", test_combine_inscribed },
	{ "search marks dark object", test_search_marks_dark_object },
	{ NULL, NULL }
};
