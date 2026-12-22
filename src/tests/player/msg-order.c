/* player/msg-order */
/* Messages and their order around monster alertness, spider eggs, taking
 * off cursed items and death. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "cmd-core.h"
#include "cmds.h"
#include "game-event.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-calcs.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-spell.h"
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
#include "player-util.h"
#include "player-timed.h"

#define MAX_MSGS 16
static char msgs[MAX_MSGS][256];
static int n_msg;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (data->message.msg && n_msg < MAX_MSGS) {
		my_strcpy(msgs[n_msg++], data->message.msg, sizeof(msgs[0]));
	}
}

/* The index of the first message containing text, or -1 */
static int msg_index(const char *text)
{
	int i;

	for (i = 0; i < n_msg; i++) {
		if (strstr(msgs[i], text)) return i;
	}
	return -1;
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
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static struct monster *add_neighbour(const char *race)
{
	int i;

	for (i = 0; i < 8; i++) {
		struct loc grid = loc_sum(player->grid, ddgrid_ddd[i]);
		if (square_isempty(cave, grid)) {
			return t_add_monster(cave, grid, race);
		}
	}
	return NULL;
}

/* A monster waking and noticing is announced before the work stops
 * (Sil-Q cmd1.c:405-447: message, then disturb) */
static int test_notice_before_interrupt(void *state) {
	struct monster *mon = add_neighbour("Orc soldier");
	int seen, stopped;

	require(mon);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	mon->alertness = ALERTNESS_MIN;
	player->upkeep->smithing = true;
	player->smithing_leftover = 0;
	cmd_set_repeat(5);
	n_msg = 0;
	set_alertness(mon, ALERTNESS_ALERT);
	seen = msg_index("wakes up and notices you.");
	stopped = msg_index("Your work is interrupted!");
	require(seen >= 0);
	require(stopped > seen);
	require(!player->upkeep->smithing);
	cmd_cancel_repeat();
	delete_monster(cave, mon->grid);
	ok;
}

/* An egg hatching is told only when the spider is seen (Sil-Q
 * spells1.c:5005-5013) */
static int test_hatch_unseen(void *state) {
	struct monster *mon = add_neighbour("Brood spider");
	int i;

	require(mon);
	mflag_off(mon->mflag, MFLAG_VISIBLE);
	n_msg = 0;
	do_mon_spell(RSF_HATCH_SPIDER, mon);
	eq(msg_index("hatches"), -1);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	n_msg = 0;
	do_mon_spell(RSF_HATCH_SPIDER, mon);
	require(msg_index("back hatches.") >= 0);
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		if (cave_monster(cave, i)->race) delete_monster_idx(cave, i);
	}
	ok;
}

static struct object *wear_cursed_ring(void)
{
	struct object *obj = object_new();

	object_prep(obj, lookup_kind(TV_RING, lookup_sval(TV_RING, "Cowardice")),
		0, MINIMISE);
	obj->number = 1;
	of_on(obj->flags, OF_CURSED);
	inven_carry(player, obj, false, false);
	inven_wield(obj, wield_slot(obj));
	return obj;
}

static void take_off(struct object *obj)
{
	struct command cmd;

	memset(&cmd, 0, sizeof(cmd));
	cmd.code = CMD_TAKEOFF;
	cmd_set_arg_item(&cmd, "item", obj);
	player->upkeep->energy_use = 0;
	n_msg = 0;
	do_cmd_takeoff(&cmd);
}

/* A cursed item chosen for taking off is refused and takes no turn, or the
 * curse is broken (Sil-Q cmd3.c:754-805) */
static int test_takeoff_cursed(void *state) {
	struct object *obj = wear_cursed_ring();
	struct ability *cb = lookup_ability(SKILL_WILL, "Curse Breaking");

	require(object_is_equipped(player->body, obj));
	take_off(obj);
	require(msg_index("You cannot bear to part with it.") >= 0);
	eq(player->upkeep->energy_use, 0);
	require(object_is_equipped(player->body, obj));

	require(cb);
	add_ability(&player->abilities, cb);
	locate_ability(player->abilities, cb)->active = true;
	take_off(obj);
	require(msg_index("With a great strength of will, you break the curse!")
		>= 0);
	require(!object_is_equipped(player->body, obj));
	remove_ability(&player->abilities, cb);
	ok;
}

/* Death identifies nothing and gives no experience (Sil-Q files.c
 * close_game_aux) */
static int test_death_no_ident(void *state) {
	struct object *obj = object_new();
	int32_t exp = player->exp;

	object_prep(obj, lookup_kind(TV_RING,
		lookup_sval(TV_RING, "Free Action")), 0, MINIMISE);
	obj->number = 1;
	obj->kind->aware = false;
	inven_carry(player, obj, false, false);
	require(!object_is_known(obj));
	death_knowledge(player);
	require(!object_is_known(obj));
	require(!obj->kind->aware);
	eq(player->exp, exp);
	ok;
}

/* A monster exchanging places is announced before the attack of
 * opportunity (Sil-Q melee2.c:3790-3806) */
static int test_exchange_order(void *state) {
	struct monster *mon = add_neighbour("Cat warrior");
	struct loc grid = player->grid;
	int i, swap, attack;

	require(mon);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	player->timed[TMD_AFRAID] = 0;
	player->timed[TMD_ENTRANCED] = 0;
	player->timed[TMD_STUN] = 0;
	n_msg = 0;
	process_move_exchange_places(mon);
	require(!loc_eq(grid, player->grid));
	swap = msg_index("exchanges places with you.");
	attack = msg_index("slips past.");
	require(swap >= 0);
	require(attack > swap);
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		if (cave_monster(cave, i)->race) delete_monster_idx(cave, i);
	}
	ok;
}

const char *suite_name = "player/msg-order";
struct test tests[] = {
	{ "notice before interrupt", test_notice_before_interrupt },
	{ "hatch unseen", test_hatch_unseen },
	{ "takeoff cursed", test_takeoff_cursed },
	{ "death no ident", test_death_no_ident },
	{ "exchange order", test_exchange_order },
	{ NULL, NULL }
};
