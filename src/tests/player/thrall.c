/* player/thrall */
/* The thrall quest: begging, gifts, rewards and the mapped level. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effect-handler.h"
#include "effects.h"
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
#include "obj-tval.h"
#include "obj-util.h"
#include "player-attack.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "target.h"
#include "z-textblock.h"

#define MAX_MSGS 16

static char msgs[MAX_MSGS][256];
static int n_msgs;
static const char *last_none;
static int n_offered;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	const char *m = data->message.msg;

	if (!m || n_msgs >= MAX_MSGS) return;
	my_strcpy(msgs[n_msgs++], m, sizeof(msgs[0]));
}

static bool always_yes(const char *prompt)
{
	return true;
}

/* Offer the first pack item the tester accepts, as a player would */
static bool pick_first(struct object **choice, const char *pmt,
		const char *str, cmd_code cmd, item_tester tester, int mode)
{
	struct object *obj;

	n_offered = 0;
	*choice = NULL;
	for (obj = player->gear; obj; obj = obj->next) {
		if (object_is_equipped(player->body, obj)) continue;
		if (tester && !tester(obj)) continue;
		n_offered++;
		if (!*choice) *choice = obj;
	}
	if (!*choice) {
		last_none = str;
		return false;
	}
	return true;
}

static void reset_msgs(void)
{
	n_msgs = 0;
	last_none = NULL;
}

static bool saw(const char *m)
{
	int i;

	for (i = 0; i < n_msgs; i++) {
		if (streq(msgs[i], m)) return true;
	}
	return false;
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
	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	get_check_hook = always_yes;
	get_item_hook = pick_first;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static struct object *make_obj(int tval, const char *name, int num)
{
	struct object_kind *kind = lookup_kind(tval, lookup_sval(tval, name));
	struct object *obj;

	if (!kind) return NULL;
	obj = object_new();
	object_prep(obj, kind, 0, MINIMISE);
	obj->number = num;
	object_know(obj);
	return obj;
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

static void carry(struct object *obj)
{
	inven_carry(player, obj, true, false);
}

static struct monster *place_thrall(const char *name)
{
	struct loc grid = loc_sum(player->grid, loc(1, 0));

	struct monster_group_info info = { 0, 0 };
	struct monster *mon;

	if (square_monster(cave, grid)) delete_monster(cave, grid);
	square_set_feat(cave, grid, FEAT_FLOOR);
	place_new_monster_one(cave, grid, lookup_monster(name), false, true,
		info, ORIGIN_DROP);
	mon = square_monster(cave, grid);
	player->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);
	update_stuff(player);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	return mon;
}

static void bump(void)
{
	player->attacked = false;
	player->upkeep->energy_use = 0;
	player->upkeep->skip_next_turn = false;
	reset_msgs();
	py_attack(player, loc_sum(player->grid, loc(1, 0)), ATT_MAIN);
}

/* The elf begs for food, takes one of a stack and rewards with two turns:
 * cmd1.c:112-158, 70-106 */
static int test_elf_gift(void *state) {
	struct object *bread;

	empty_pack();
	place_thrall("Alert elven thrall");
	player->chp = player->mhp;
	bread = make_obj(TV_FOOD, "Piece of Dark Bread", 3);
	carry(bread);
	carry(make_obj(TV_HERB, "Rage", 1));
	player->thrall_quest = THRALL_QUEST_GIVER_PRESENT;
	bump();
	require(streq(msgs[0], "Looking up at you, the Alert elven thrall begs "
		"you for something to eat."));
	eq(n_offered, 1);
	eq(bread->number, 2);
	require(streq(msgs[2], "The Alert elven thrall begins eating it and "
		"thanks you."));
	require(player->thrall_quest == THRALL_QUEST_COMPLETE ||
		player->thrall_quest == THRALL_QUEST_REWARD_MAP);
	eq(player->upkeep->energy_use, z_info->move_energy);
	require(player->upkeep->skip_next_turn);

	/* Afterwards only thanks, and no turn */
	bump();
	eq(n_msgs, 1);
	require(streq(msgs[0], "The Alert elven thrall thanks you again."));
	eq(player->upkeep->energy_use, 0);
	require(!player->upkeep->skip_next_turn);
	eq(bread->number, 2);
	empty_pack();
	ok;
}

/* With nothing suitable, the requirement line and no turn: herbs are not
 * food, an empty torch is not a light (spells2.c:2107-2127) */
static int test_nothing_to_give(void *state) {
	struct object *torch;

	empty_pack();
	carry(make_obj(TV_HERB, "Rage", 1));
	torch = make_obj(TV_LIGHT, "Wooden Torch", 1);
	torch->timeout = 0;
	carry(torch);
	player->thrall_quest = THRALL_QUEST_NOT_STARTED;

	place_thrall("Alert elven thrall");
	bump();
	require(last_none && streq(last_none, "You have no food."));
	eq(player->upkeep->energy_use, 0);
	eq(player->thrall_quest, THRALL_QUEST_NOT_STARTED);

	place_thrall("Alert human thrall");
	bump();
	require(streq(msgs[0], "Looking up at you, the Alert human thrall begs "
		"you for something to lighten the darkness."));
	require(last_none && streq(last_none, "You have no spare light."));
	eq(player->upkeep->energy_use, 0);

	/* A torch with turns left is accepted */
	torch->timeout = 100;
	bump();
	require(streq(msgs[2], "The Alert human thrall hides it among their "
		"rags and thanks you."));
	eq(player->upkeep->energy_use, z_info->move_energy);
	empty_pack();
	ok;
}

/* The elf heals a player under half health: cmd1.c:75-85 */
static int test_elf_heals(void *state) {
	int expect, points;

	empty_pack();
	place_thrall("Alert elven thrall");
	carry(make_obj(TV_FOOD, "Fragment of Lembas", 1));
	player->thrall_quest = THRALL_QUEST_GIVER_PRESENT;
	player->chp = player->mhp / 2 - 1;
	expect = player->chp + (player->mhp * 50) / 100;
	if (expect > player->mhp) expect = player->mhp;
	player->timed[TMD_CUT] = 10;
	bump();
	require(streq(msgs[3], "The Alert elven thrall murmurs the song of "
		"staunching."));
	require(saw("The bleeding stops."));
	points = (player->mhp * 50) / 100;
	require(streq(msgs[n_msgs - 1], points < 5 ? "You feel a little better." :
		points < 10 ? "You feel better." : points < 25 ?
		"You feel much better." : "You feel very good."));
	eq(player->chp, expect);
	eq(player->timed[TMD_CUT], 0);
	eq(player->thrall_quest, THRALL_QUEST_COMPLETE);
	player->chp = player->mhp;
	empty_pack();
	ok;
}

/* The three rewards come about equally often: cmd1.c:87-106 */
static int test_reward_odds(void *state) {
	int i, n_rage = 0, n_terror = 0, n_map = 0;
	int rage = lookup_sval(TV_HERB, "Rage");
	int terror = lookup_sval(TV_HERB, "Terror");

	place_thrall("Alert elven thrall");
	player->chp = player->mhp;
	for (i = 0; i < 300; i++) {
		struct object *obj;

		empty_pack();
		carry(make_obj(TV_FOOD, "Strip of Dried Meat", 1));
		player->thrall_quest = THRALL_QUEST_NOT_STARTED;
		bump();
		if (player->thrall_quest == THRALL_QUEST_REWARD_MAP) {
			require(saw("The Alert elven thrall tells you about some "
				"passages a little way off."));
			n_map++;
			continue;
		}
		eq(player->thrall_quest, THRALL_QUEST_COMPLETE);
		require(saw("The Alert elven thrall gives you a ragged herb."));
		for (obj = player->gear; obj; obj = obj->next) {
			if (obj->tval != TV_HERB) continue;
			eq(obj->number, 1);
			if (obj->sval == rage) n_rage++;
			if (obj->sval == terror) n_terror++;
		}
	}
	eq(n_rage + n_terror + n_map, 300);
	require(n_rage > 70 && n_rage < 130);
	require(n_terror > 70 && n_terror < 130);
	require(n_map > 70 && n_map < 130);
	empty_pack();
	ok;
}

/* Thralls cannot be targeted: xtra2.c:2957-2959 */
static int test_not_targetable(void *state) {
	struct monster *mon = place_thrall("Dejected human thrall");

	require(!target_able(mon));
	reset_msgs();
	bump();
	require(streq(msgs[0], "You stop before you bump into the Dejected "
		"human thrall."));
	eq(player->upkeep->energy_use, 0);
	delete_monster(cave, mon->grid);
	ok;
}

/* Self knowledge mentions the directions: spells2.c:875-880 */
static int test_self_knowledge(void *state) {
	textblock *tb;
	bool identify[20] = { false };

	player->thrall_quest = THRALL_QUEST_REWARD_MAP;
	tb = textblock_new();
	self_knowledge_text(player, tb, identify);
	require(wcsstr(textblock_text(tb),
		L"You remember being told of some passages nearby") != NULL);
	textblock_free(tb);
	player->thrall_quest = THRALL_QUEST_COMPLETE;
	tb = textblock_new();
	self_knowledge_text(player, tb, identify);
	require(wcsstr(textblock_text(tb),
		L"You remember being told of some passages") == NULL);
	textblock_free(tb);
	ok;
}

/* The next level generated is mapped: generate.c:4196-4201 */
static int test_map_next_level(void *state) {
	int x, y, n_marked = 0;

	player->thrall_quest = THRALL_QUEST_REWARD_MAP;
	reset_msgs();
	prepare_next_level(player);
	on_new_level();
	require(saw("You remember the thrall told you of the passages here."));
	eq(player->thrall_quest, THRALL_QUEST_COMPLETE);
	for (y = 0; y < cave->height; y++) {
		for (x = 0; x < cave->width; x++) {
			if (square_ismark(cave, loc(x, y))) n_marked++;
		}
	}
	require(n_marked > 100);
	reset_msgs();
	prepare_next_level(player);
	on_new_level();
	require(!saw("You remember the thrall told you of the passages here."));
	ok;
}

const char *suite_name = "player/thrall";
struct test tests[] = {
	{ "elf gift", test_elf_gift },
	{ "nothing to give", test_nothing_to_give },
	{ "elf heals", test_elf_heals },
	{ "reward odds", test_reward_odds },
	{ "not targetable", test_not_targetable },
	{ "self knowledge", test_self_knowledge },
	{ "map next level", test_map_next_level },
	{ NULL, NULL }
};
