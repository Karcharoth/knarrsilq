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
#include "z-quark.h"

static void empty_gear(struct player *p) {
	while (p->gear) {
		struct object *curr = p->gear;
		bool none_left = false;

		if (object_is_equipped(p->body, curr)) inven_takeoff(curr);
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

const char *suite_name = "player/pickup";
struct test tests[] = {
	{ "pickup all", test_pickup_all },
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
	{ NULL, NULL }
};
