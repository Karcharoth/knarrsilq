/* player/obj-props */
/* Rules of object properties: light, refuelling, Medic, Cheat Death. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effects.h"
#include "combat.h"
#include "game-event.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"

static char last_msg[256];
static int n_msg;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (data->message.msg) {
		my_strcpy(last_msg, data->message.msg, sizeof(last_msg));
	}
	n_msg++;
}

int setup_tests(void **state) {
	int i;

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
	/* Start from bare slots; the starting kit stays in the gear list */
	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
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

/* Put an object straight into an equipment slot, returning what was there */
static struct object *put_in_slot(const char *slot_name, struct object *obj)
{
	int slot = slot_by_name(player, slot_name);
	struct object *old = player->body.slots[slot].obj;

	player->body.slots[slot].obj = obj;
	return old;
}


/* A fuel-less light shines with its kind's radius, plus 1 for LIGHT
 * (Sil-Q xtra1.c calc_torch) */
static int test_jewel_radius(void *state) {
	struct object *jewel = make_obj(TV_LIGHT, "Lesser Jewel");
	struct object *old;
	bool smithing = player->upkeep->smithing;

	require(jewel);
	player->upkeep->smithing = false;
	jewel->pval = 0;
	of_on(jewel->flags, OF_LIGHT);
	old = put_in_slot("light", jewel);
	calc_light(player);
	eq(player->upkeep->cur_light, 2);
	put_in_slot("light", old);
	object_free(jewel);
	player->upkeep->smithing = smithing;
	calc_light(player);
	ok;
}

/* Torches refuel only from torches of the same kind, empty ones included
 * (Sil-Q cmd3.c item_tester_refuel_torch, item_tester_refuel_mallorn) */
static int test_torch_refuel(void *state) {
	struct object *torch = make_obj(TV_LIGHT, "Wooden Torch");
	struct object *spare = make_obj(TV_LIGHT, "Wooden Torch");
	struct object *mallorn = make_obj(TV_LIGHT, "Mallorn Torch");
	struct object *old;

	require(torch && spare && mallorn);
	old = put_in_slot("light", torch);
	spare->timeout = 0;
	eq(obj_can_refuel(spare), true);
	eq(obj_can_refuel(mallorn), false);
	eq(obj_is_mallorn_torch(mallorn), true);
	eq(obj_is_mallorn_torch(torch), false);
	put_in_slot("light", mallorn);
	eq(obj_can_refuel(spare), false);
	put_in_slot("light", old);
	object_free(torch);
	object_free(spare);
	object_free(mallorn);
	ok;
}

/* Medic adds a third of the base percentage per item (Sil-Q use-obj.c
 * medicine_bonus) */
static int test_medic(void *state) {
	expression_base_value_f half = effect_value_base_by_name("MEDIC_HEAL_HALF");
	expression_base_value_f quarter =
		effect_value_base_by_name("MEDIC_HEAL_QUARTER");
	int16_t mhp = player->mhp;
	int medic = player->state.flags[OF_MEDIC];

	require(half && quarter);
	player->mhp = 100;
	player->state.flags[OF_MEDIC] = 0;
	eq(half(), 50);
	eq(quarter(), 25);
	player->state.flags[OF_MEDIC] = 1;
	eq(half(), 66);
	eq(quarter(), 33);
	player->state.flags[OF_MEDIC] = 2;
	eq(half(), 82);
	player->mhp = 37;
	player->state.flags[OF_MEDIC] = 1;
	eq(half(), 24);
	player->mhp = mhp;
	player->state.flags[OF_MEDIC] = medic;
	ok;
}

/* Cheat Death leaves the player at 1 hp, clears ills and breaks the item
 * (Sil-Q spells1.c attempt_to_cheat_death) */
static int test_cheat_death(void *state) {
	struct object *amulet = make_obj(TV_AMULET, "Last Chances");
	struct object *old;
	int slot = slot_by_name(player, "neck");

	require(amulet);
	require(of_has(amulet->flags, OF_CHEAT_DEATH));
	old = put_in_slot("neck", amulet);
	pile_insert_end(&player->gear, amulet);
	player->chp = 5;
	player->timed[TMD_CUT] = 10;
	player->timed[TMD_POISONED] = 10;
	player->energy = 0;
	n_msg = 0;
	take_hit(player, 20, "a test");
	eq(player->is_dead, false);
	eq(player->chp, 1);
	eq(player->timed[TMD_CUT], 0);
	eq(player->timed[TMD_POISONED], 0);
	eq(player->energy, z_info->move_energy);
	null(player->body.slots[slot].obj);
	require(n_msg > 0);
	player->body.slots[slot].obj = old;
	player->chp = player->mhp;
	ok;
}

const char *suite_name = "player/obj-props";
struct test tests[] = {
	{ "jewel-radius", test_jewel_radius },
	{ "torch-refuel", test_torch_refuel },
	{ "medic", test_medic },
	{ "cheat-death", test_cheat_death },
	{ NULL, NULL }
};
