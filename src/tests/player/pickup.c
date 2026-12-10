/* player/pickup.c */
/* Exercise the 'g' pickup, automatic pickup and the first turn of a rest. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "cmds.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-util.h"
#include "player-birth.h"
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

const char *suite_name = "player/pickup";
struct test tests[] = {
	{ "pickup all", test_pickup_all },
	{ "pickup nothing", test_pickup_nothing },
	{ "autopickup", test_autopickup },
	{ "rest first turn", test_rest_first_turn },
	{ NULL, NULL }
};
