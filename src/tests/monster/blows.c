/* monster/blows */
/* Monster blow effects on the player and pain messages (melee1.c,
 * monster2.c message_pain). */
#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-event.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-attack.h"
#include "mon-blows.h"
#include "mon-lore.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-msg.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "trap.h"

static char last_msg[256];
static int n_msgs;
static int n_hunger;
static int n_reel;
static int n_flames;
static int last_dd, last_dam, last_prt;

static void damage_handler(game_event_type type, game_event_data *data,
		void *user)
{
	last_dd = data->combat_damage.dd;
	last_dam = data->combat_damage.dam;
	last_prt = data->combat_damage.prot;
}

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	const char *m = data->message.msg;
	if (!m) return;
	my_strcpy(last_msg, m, sizeof(last_msg));
	if (streq(m, "You feel an unnatural hunger...")) n_hunger++;
	if (streq(m, "You reel in pain!")) n_reel++;
	if (streq(m, "You are enveloped in flames!")) n_flames++;
	n_msgs++;
}

static void reset_msgs(void)
{
	last_msg[0] = '\0';
	n_msgs = 0;
	n_hunger = 0;
	n_reel = 0;
	n_flames = 0;
	last_dd = last_dam = last_prt = -1;
}

static bool always_yes(const char *prompt)
{
	return true;
}

static struct loc start;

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
	start = loc(cave->width / 2, cave->height / 2);
	for (i = 0; i < 9; i++) {
		struct loc grid = loc_sum(start, ddgrid_ddd[i]);

		if (square_monster(cave, grid)) delete_monster(cave, grid);
		square_set_feat(cave, grid, FEAT_FLOOR);
		/* Nothing is dropped on a trap, so a trap here would send a
		 * disarmed weapon out of reach of the disarm test */
		square_remove_all_traps(cave, grid);
	}
	monster_swap(player->grid, start);
	get_check_hook = always_yes;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	event_add_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	event_remove_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static struct monster *wolf(void)
{
	struct loc grid = loc_sum(start, loc(1, 0));
	struct monster *mon = square_monster(cave, grid);

	if (!mon) mon = t_add_monster(cave, grid, "Wolf");
	mon->hp = mon->maxhp = 30000;
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	return mon;
}

/* Run the named blow effect with the given gross and net damage */
static bool blow(const char *name, int dam, int net)
{
	melee_effect_handler_context_t context = {
		player, wolf(), 1, NULL, "a wolf", false, false, false, dam, net
	};
	melee_effect_handler_f handler = melee_handler_for_blow_effect(name);

	if (!handler) return false;
	player->chp = player->mhp = 1000;
	reset_msgs();
	handler(&context);
	return true;
}

/* A NEVER_BLOW monster makes no attack (melee1.c:503-505) */
static int test_never_blow(void *state) {
	struct monster *mon = wolf();
	int16_t chp;

	rf_on(mon->race->flags, RF_NEVER_BLOW);
	player->chp = player->mhp = 1000;
	chp = player->chp;
	reset_msgs();
	eq(make_attack_normal(mon, player), false);
	rf_off(mon->race->flags, RF_NEVER_BLOW);
	eq(player->chp, chp);
	eq(n_msgs, 0);
	ok;
}

/* A monster with no blows attacks with an empty blow: it always connects, is
 * shown in the combat rolls, and says and does nothing (melee1.c:535-934) */
static int test_no_blows(void *state) {
	struct loc grid = loc_sum(start, loc(-1, 0));
	int ridx, n = 0;

	for (ridx = 1; ridx < z_info->r_max; ridx++) {
		struct monster_race *race = &r_info[ridx];
		struct monster *mon;
		int i, seen;

		if (!race->name || race->blow[0].method ||
			rf_has(race->flags, RF_NEVER_BLOW)) continue;
		mon = t_add_monster(cave, grid, race->name);
		require(mon);
		mflag_on(mon->mflag, MFLAG_VISIBLE);
		seen = get_lore(race)->blows[0].times_seen;
		player->chp = player->mhp = 1000;
		for (i = 0; i < 50; i++) {
			reset_msgs();
			eq(make_attack_normal(mon, player), true);
			eq(n_msgs, 0);
			eq(last_dam, 0);
			eq(player->chp, 1000);
		}
		eq(get_lore(race)->blows[0].times_seen, seen + 50);
		delete_monster(cave, grid);
		n++;
	}
	require(n > 0);
	ok;
}

/* Poison blows poison by net damage only (spells1.c:1325-1336) */
static int test_poison(void *state) {
	player->timed[TMD_POISONED] = 0;
	require(blow("POISON", 8, 5));
	eq(player->timed[TMD_POISONED], 5);
	eq(player->chp, 1000);
	player->timed[TMD_POISONED] = 0;
	require(blow("POISON", 8, 0));
	eq(player->timed[TMD_POISONED], 0);
	ok;
}

/* Fire and cold say nothing and do nothing at net 0 (melee1.c:1340-1372) */
static int test_fire_cold(void *state) {
	require(blow("FIRE", 6, 0));
	eq(n_msgs, 0);
	eq(player->chp, 1000);
	require(blow("COLD", 6, 0));
	eq(n_msgs, 0);
	/* The flames may also burn a torch in the pack, so the flames
	 * message need not be the last one */
	require(blow("FIRE", 6, 4));
	eq(n_flames, 1);
	eq(player->chp, 996);
	ok;
}

/* Acid is always announced, but harms only at net > 0 (melee1.c:1275-1290) */
static int test_acid(void *state) {
	require(blow("ACID", 6, 0));
	eq(n_msgs, 1);
	require(streq(last_msg, "You are covered in acid!"));
	eq(player->chp, 1000);
	require(blow("ACID", 6, 3));
	eq(player->chp, 997);
	ok;
}

/* Hunger applies for a dice-less blow, not for an absorbed one
 * (melee1.c:1236-1272) */
static int test_hunger(void *state) {
	int food = PY_FOOD_FULL;

	player->state.skill_use[SKILL_WILL] = -100;
	player->timed[TMD_FOOD] = food;
	require(blow("HUNGER", 0, 0));
	require(player->timed[TMD_FOOD] < food);
	eq(n_hunger, 1);
	player->timed[TMD_FOOD] = food;
	require(blow("HUNGER", 5, 0));
	eq(player->timed[TMD_FOOD], food);
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
	ok;
}

/* An absorbed LOSE_STR_CON blow drains neither stat (melee1.c:1484-1527) */
static int test_lose_str_con(void *state) {
	int str = player->stat_drain[STAT_STR];
	int con = player->stat_drain[STAT_CON];

	player->state.skill_use[SKILL_WILL] = -100;
	require(blow("LOSE_STR_CON", 5, 0));
	eq(player->stat_drain[STAT_STR], str);
	eq(player->stat_drain[STAT_CON], con);
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
	ok;
}

/* TERRIFY: rage or a save gives "You stand your ground!", otherwise 2d4
 * fear (melee1.c:1424-1442) */
static int test_terrify(void *state) {
	player->timed[TMD_AFRAID] = 0;
	player->timed[TMD_RAGE] = 1;
	require(blow("TERRIFY", 0, 0));
	require(streq(last_msg, "You stand your ground!"));
	eq(player->timed[TMD_AFRAID], 0);
	player->timed[TMD_RAGE] = 0;
	player->state.skill_use[SKILL_WILL] = -100;
	require(blow("TERRIFY", 0, 0));
	require(player->timed[TMD_AFRAID] >= 2);
	require(player->timed[TMD_AFRAID] <= 8);
	player->timed[TMD_AFRAID] = 0;
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
	ok;
}

/* A disarmed weapon lands around the player, not only underfoot
 * (melee1.c:1600-1613) */
static int test_disarm(void *state) {
	struct object_kind *kind = lookup_kind(TV_SWORD,
		lookup_sval(TV_SWORD, "Dagger"));
	bool seen[9] = { false };
	int i, j, n = 0;

	require(kind);
	for (i = 0; i < 200; i++) {
		struct object *obj = object_new();
		bool found = false;

		object_prep(obj, kind, 0, MINIMISE);
		object_know(obj);
		gear_insert_end(player, obj);
		player->body.slots[slot_by_name(player, "weapon")].obj = obj;
		player->upkeep->equip_cnt++;
		player->state.stat_use[STAT_STR] = -20;
		require(blow("DISARM", 0, 0));
		for (j = 0; j < 9; j++) {
			struct loc grid = loc_sum(start, ddgrid_ddd[j]);

			while (square_object(cave, grid)) {
				struct object *o = square_object(cave, grid);
				square_excise_object(cave, grid, o);
				delist_object(cave, o);
				object_delete(cave, &o);
				seen[j] = true;
				found = true;
			}
		}
		if (player->body.slots[slot_by_name(player, "weapon")].obj) {
			/* Kept a grip; take it off again */
			struct object *o = player->body.slots[slot_by_name(player,
				"weapon")].obj;
			player->body.slots[slot_by_name(player, "weapon")].obj = NULL;
			pile_excise(&player->gear, o);
			object_delete(NULL, &o);
			player->upkeep->equip_cnt--;
		} else {
			require(found);
		}
	}
	for (j = 0; j < 9; j++) {
		if (seen[j]) n++;
	}
	require(n >= 5);
	player->upkeep->update |= (PU_BONUS | PU_INVEN);
	update_stuff(player);
	ok;
}

/* Pain cries: unseen only, first cry at 0 damage, printed at once
 * (monster2.c:3559-3660) */
static int test_pain(void *state) {
	struct monster *mon = wolf();

	reset_msgs();
	message_pain(mon, 0);
	eq(n_msgs, 0);
	mflag_off(mon->mflag, MFLAG_VISIBLE);
	message_pain(mon, 0);
	eq(n_msgs, 1);
	require(streq(last_msg, mon->race->base->pain->messages[0]));
	message_pain(mon, 0);
	eq(n_msgs, 2);
	mon->hp = 10;
	message_pain(mon, 90);
	require(streq(last_msg, mon->race->base->pain->messages[2]));
	mon->hp = mon->maxhp;
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	ok;
}

/* Kind of outcome watched by crit_run() */
enum { WATCH_CUT, WATCH_STUN, WATCH_CONF };

/*
 * Make many strong HIT blows against an armoured player and check every
 * cut, stun or Cruel Blow confusion against the rolled damage, protection
 * and critical dice reported for that blow.  Returns the number of blows
 * that produced the watched outcome, or -1 on a mismatch.
 */
static int crit_run(int watch, int will, int mon_will, int *with_prt)
{
	struct monster *mon = wolf();
	struct monster_race *race = mon->race;
	struct monster_blow saved0 = race->blow[0];
	struct blow_method *saved1 = race->blow[1].method;
	int saved_wil = race->wil;
	struct object_kind *kind = lookup_kind(TV_MAIL,
		lookup_sval(TV_MAIL, "Mail Corslet"));
	struct object *armour = object_new();
	int i, n = 0, bad = 0;

	object_prep(armour, kind, 0, MINIMISE);
	object_know(armour);
	gear_insert_end(player, armour);
	player->body.slots[slot_by_name(player, "body")].obj = armour;
	player->upkeep->equip_cnt++;
	player->upkeep->update |= (PU_BONUS | PU_INVEN);
	update_stuff(player);

	race->blow[0].method = &blow_methods[1];
	while (race->blow[0].method && !streq(race->blow[0].method->name, "HIT"))
		race->blow[0].method = race->blow[0].method->next;
	race->blow[0].effect = &blow_effects[1];
	while (!streq(race->blow[0].effect->name, "HURT"))
		race->blow[0].effect = race->blow[0].effect->next;
	race->blow[0].dice.base = 60;
	race->blow[0].dice.dice = 4;
	race->blow[0].dice.sides = 6;
	race->blow[1].method = NULL;
	race->wil = mon_will;
	if (watch == WATCH_CONF) rf_on(race->flags, RF_CRUEL_BLOW);
	cave->mon_current = mon->midx;

	*with_prt = 0;
	for (i = 0; i < 3000; i++) {
		int net, crit;

		player->chp = player->mhp = 30000;
		player->state.skill_use[SKILL_EVASION] = -50;
		player->state.skill_use[SKILL_WILL] = will;
		player->state.flags[OF_PROT_BLEED] = 0;
		player->state.flags[OF_PROT_STUN] = 0;
		player->state.flags[OF_PROT_CONF] = 0;
		player->timed[TMD_CUT] = 0;
		player->timed[TMD_STUN] = 0;
		player->timed[TMD_CONFUSED] = 0;
		player->timed[TMD_AFRAID] = 0;
		reset_msgs();
		make_attack_normal(mon, player);
		if (last_dam < 0) continue;
		net = MAX(last_dam - last_prt, 0);
		crit = last_dd - 4;
		if (watch == WATCH_CUT && player->timed[TMD_CUT]) {
			n++;
			if (last_prt > 0) (*with_prt)++;
			if (player->timed[TMD_CUT] != net / 2) bad++;
		} else if (watch == WATCH_STUN && player->timed[TMD_STUN]) {
			n++;
			if (last_prt > 0) (*with_prt)++;
			if (player->timed[TMD_STUN] != net) bad++;
		} else if (watch == WATCH_CONF && n_reel) {
			n++;
			if (player->timed[TMD_CONFUSED] != crit) bad++;
		}
	}

	cave->mon_current = -1;
	rf_off(race->flags, RF_CRUEL_BLOW);
	race->blow[0] = saved0;
	race->blow[1].method = saved1;
	race->wil = saved_wil;
	player->timed[TMD_CUT] = 0;
	player->timed[TMD_STUN] = 0;
	player->timed[TMD_CONFUSED] = 0;
	player->timed[TMD_AFRAID] = 0;
	player->body.slots[slot_by_name(player, "body")].obj = NULL;
	pile_excise(&player->gear, armour);
	object_delete(NULL, &armour);
	player->upkeep->equip_cnt--;
	player->upkeep->update |= (PU_BONUS | PU_INVEN);
	update_stuff(player);
	return bad ? -1 : n;
}

/* Cuts from monster criticals are half the net damage (melee1.c:1687-1702) */
static int test_crit_cut(void *state) {
	int with_prt;
	int n = crit_run(WATCH_CUT, -100, 0, &with_prt);

	require(n > 0);
	require(with_prt > 0);
	ok;
}

/* Stuns from monster criticals are the net damage (melee1.c:1704-1714) */
static int test_crit_stun(void *state) {
	int with_prt;
	int n = crit_run(WATCH_STUN, -100, 0, &with_prt);

	require(n > 0);
	require(with_prt > 0);
	ok;
}

/* The stun save is against difficulty 10, not the attacker's Will
 * (xtra2.c:1181-1184): Will 40 always saves even against a monster of
 * Will 200 */
static int test_crit_stun_save(void *state) {
	int with_prt;

	eq(crit_run(WATCH_STUN, 40, 200, &with_prt), 0);
	ok;
}

/* Cruel Blow confusion rises by the critical dice with no further save
 * (melee1.c:1717-1740): the attacker's Will is too low for its own save
 * ever to work, yet every "You reel in pain!" confuses */
static int test_cruel_blow(void *state) {
	int with_prt;
	int n = crit_run(WATCH_CONF, 0, -100, &with_prt);

	require(n > 0);
	ok;
}

const char *suite_name = "monster/blows";
struct test tests[] = {
	{ "never_blow", test_never_blow },
	{ "no_blows", test_no_blows },
	{ "poison", test_poison },
	{ "fire_cold", test_fire_cold },
	{ "acid", test_acid },
	{ "hunger", test_hunger },
	{ "lose_str_con", test_lose_str_con },
	{ "terrify", test_terrify },
	{ "disarm", test_disarm },
	{ "pain", test_pain },
	{ "crit_cut", test_crit_cut },
	{ "crit_stun", test_crit_stun },
	{ "crit_stun_save", test_crit_stun_save },
	{ "cruel_blow", test_cruel_blow },
	{ NULL, NULL }
};
