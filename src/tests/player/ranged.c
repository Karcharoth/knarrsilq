/* player/ranged */
/* Firing, throwing and Fletchery. */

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
#include "mon-move.h"
#include "mon-timed.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-util.h"
#include "target.h"
#include "z-quark.h"

static char last_msg[256];
static char have_msg[256];
static int n_cripple, n_tears, n_vulnerable, n_stop, n_hit, n_unquiver,
	n_overflow;
static int last_dam;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	const char *m = data->message.msg;

	if (!m) return;
	my_strcpy(last_msg, m, sizeof(last_msg));
	if (prefix(m, "Your shot cripples ")) n_cripple++;
	if (strstr(m, " tears into ")) n_tears++;
	if (strstr(m, " in a vulnerable spot")) n_vulnerable++;
	if (prefix(m, "You stop before you hit ")) n_stop++;
	if (prefix(m, "You have removed from your quiver an Arrow (")) n_unquiver++;
	else if (prefix(m, "You have ")) my_strcpy(have_msg, m, sizeof(have_msg));
	if (streq(m, "Your pack overflows!")) n_overflow++;
	if (strstr(m, " hits ") || strstr(m, " pierces ")) n_hit++;
}

static void damage_handler(game_event_type type, game_event_data *data,
		void *user)
{
	last_dam = data->combat_damage.dam;
}

static void reset_counts(void)
{
	n_cripple = n_tears = n_vulnerable = n_stop = n_hit = n_unquiver = 0;
	n_overflow = 0;
	last_dam = -1;
	last_msg[0] = '\0';
	have_msg[0] = '\0';
}

static bool always_yes(const char *prompt)
{
	return true;
}

/* The player stands at the west end of an open strip 10 squares long, with
 * a wall at its east end */
static struct loc start;

static void make_strip(void)
{
	int y, x;

	for (y = -2; y <= 2; y++) {
		for (x = -2; x <= 11; x++) {
			struct loc grid = loc_sum(start, loc(x, y));

			if (square_monster(cave, grid)) delete_monster(cave, grid);
			while (square_object(cave, grid)) {
				struct object *obj = square_object(cave, grid);
				square_excise_object(cave, grid, obj);
				delist_object(cave, obj);
				object_delete(cave, &obj);
			}
			/* An object cannot come to rest on a trap */
			square_destroy_trap(cave, grid);
			if (loc_eq(grid, player->grid)) continue;
			square_set_feat(cave, grid, (x == 10 || x == -2 || y == -2 ||
							y == 2) ? FEAT_GRANITE : FEAT_FLOOR);
		}
	}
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
	start = loc(cave->width / 2 - 5, cave->height / 2);
	if (square_monster(cave, start)) delete_monster(cave, start);
	square_set_feat(cave, start, FEAT_FLOOR);
	monster_swap(player->grid, start);
	/* No swap is made, and no update asked for, if the player was there */
	player->upkeep->update |= (PU_UPDATE_VIEW | PU_DISTANCE);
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

static struct object *make_obj(int tval, const char *name, int number)
{
	struct object_kind *kind = lookup_kind(tval, lookup_sval(tval, name));
	struct object *obj;

	if (!kind) return NULL;
	obj = object_new();
	object_prep(obj, kind, 0, MINIMISE);
	obj->number = number;
	object_know(obj);
	object_flavor_aware(player, obj);
	return obj;
}

static void give_ability(int skill, const char *name)
{
	struct ability *ability = lookup_ability(skill, name);

	add_ability(&player->abilities, ability);
	locate_ability(player->abilities, ability)->active = true;
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
}

static void take_ability(int skill, const char *name)
{
	remove_ability(&player->abilities, lookup_ability(skill, name));
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
}

/* Wield a longbow and put arrows in the first quiver */
static struct object *arm(int arrows)
{
	struct object *bow = make_obj(TV_BOW, "Longbow", 1);
	struct object *ammo = make_obj(TV_ARROW, "Arrow", arrows);

	gear_insert_end(player, bow);
	player->body.slots[slot_by_name(player, "shooting")].obj = bow;
	gear_insert_end(player, ammo);
	player->body.slots[slot_by_name(player, "first quiver")].obj = ammo;
	player->upkeep->equip_cnt += 2;
	player->upkeep->update |= (PU_BONUS | PU_INVEN);
	update_stuff(player);
	return ammo;
}

static void disarm(void)
{
	int i;

	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	while (player->gear) {
		struct object *obj = player->gear;
		pile_excise(&player->gear, obj);
		object_delete(NULL, &obj);
	}
	player->upkeep->equip_cnt = 0;
	player->upkeep->update |= (PU_BONUS | PU_INVEN);
	update_stuff(player);
}

static struct monster *add_monster(int x, const char *race)
{
	struct loc grid = loc_sum(start, loc(x, 0));
	struct monster *mon = t_add_monster(cave, grid, race);

	mon->hp = mon->maxhp = 30000;
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	mon->alertness = ALERTNESS_ALERT;
	return mon;
}

static void fire_at(struct object *ammo, int dir)
{
	player->upkeep->energy_use = 0;
	cmdq_push(CMD_FIRE);
	cmd_set_arg_item(cmdq_peek(), "item", ammo);
	cmd_set_arg_target(cmdq_peek(), "target", dir);
	cmdq_pop(CTX_GAME);
}

static void throw_at(struct object *obj, int dir)
{
	player->upkeep->energy_use = 0;
	cmdq_push(CMD_THROW);
	cmd_set_arg_item(cmdq_peek(), "item", obj);
	cmd_set_arg_target(cmdq_peek(), "target", dir);
	cmdq_pop(CTX_GAME);
}

/* Breakage chances: arrows 10%, everything ordinary 5% (cmd2.c:3436-3497) */
static int test_breakage(void *state) {
	struct object *arrow = make_obj(TV_ARROW, "Arrow", 1);
	struct object *dagger = make_obj(TV_SWORD, "Dagger", 1);

	eq(breakage_chance(arrow, false), 10);
	eq(breakage_chance(arrow, true), 20);
	eq(kb_info[TV_USELESS].break_perc, 5);
	eq(breakage_chance(dagger, false), 0);
	object_delete(NULL, &arrow);
	object_delete(NULL, &dagger);
	ok;
}

/* An arrow aimed at an empty square flies on to the wall; firing is
 * archery, which is not movement */
static int test_fly_past(void *state) {
	struct object *ammo;
	int brk;
	int x;
	bool found = false;

	make_strip();
	ammo = arm(5);
	brk = ammo->kind->base->break_perc;
	ammo->kind->base->break_perc = 0;
	target_set_location(loc_sum(start, loc(2, 0)));
	fire_at(ammo, DIR_TARGET);
	eq(player->upkeep->energy_use, z_info->move_energy);
	eq(player->previous_action[0], ACTION_ARCHERY);
	require(!player_action_is_movement(player, 0));
	for (x = 4; x < 10; x++) {
		int y;
		for (y = -1; y <= 1; y++) {
			if (square_object(cave, loc_sum(start, loc(x, y)))) found = true;
		}
	}
	require(found);
	ammo->kind->base->break_perc = brk;
	disarm();
	make_strip();
	ok;
}

/* Peaceful monsters in the line of fire are never hit, and a throw at a
 * peaceful target is refused */
static int test_peaceful(void *state) {
	struct monster *mon;
	struct object *dagger;
	int i;

	make_strip();
	mon = add_monster(1, "Wolf");
	rf_on(mon->race->flags, RF_PEACEFUL);
	player->state.skill_use[SKILL_MELEE] = 200;
	reset_counts();
	for (i = 0; i < 10; i++) {
		dagger = make_obj(TV_SWORD, "Dagger", 1);
		gear_insert_end(player, dagger);
		throw_at(dagger, 6);
	}
	eq(mon->hp, 30000);
	eq(n_hit, 0);

	/* A peaceful monster cannot be targeted as a monster */
	target_set_monster(mon);
	require(!target_okay(10));

	/* Look still stops on it (xtra2.c:3280-3287); `*` does not */
	{
		struct point_set *look = target_get_monsters(TARGET_LOOK, NULL,
			false);
		struct point_set *kill = target_get_monsters(TARGET_KILL, NULL,
			false);
		require(point_set_contains(look, mon->grid));
		require(!point_set_contains(kill, mon->grid));
		point_set_dispose(look);
		point_set_dispose(kill);
	}

	/* Aimed at the peaceful monster's grid: refused, no turn, nothing
	 * thrown */
	dagger = make_obj(TV_SWORD, "Dagger", 1);
	gear_insert_end(player, dagger);
	target_set_location(mon->grid);
	require(target_okay(10));
	reset_counts();
	throw_at(dagger, DIR_TARGET);
	eq(n_stop, 1);
	require(streq(last_msg, "You stop before you hit the Wolf."));
	eq(player->upkeep->energy_use, 0);
	require(object_is_carried(player, dagger));
	rf_off(mon->race->flags, RF_PEACEFUL);
	disarm();
	make_strip();
	ok;
}

/* The closest-target choice only takes monsters within the aim range, and
 * keeps the old target when there are none (xtra2.c:4950-4959, 3373-3385) */
static int test_closest_range(void *state) {
	struct monster *near, *far;

	make_strip();
	near = add_monster(4, "Wolf");
	far = add_monster(9, "Wolf");
	target_set_monster(NULL);
	require(target_set_closest(TARGET_KILL, NULL, 0));
	require(target_okay(0));
	{
		struct loc t;
		target_get(&t);
		require(loc_eq(t, near->grid));
	}
	target_set_monster(far);
	require(!target_set_closest(TARGET_KILL, NULL, 3));
	require(target_okay(0));
	{
		struct loc t;
		target_get(&t);
		require(loc_eq(t, far->grid));
	}
	require(target_set_closest(TARGET_KILL, NULL, 4));
	{
		struct loc t;
		target_get(&t);
		require(loc_eq(t, near->grid));
	}
	target_set_monster(NULL);
	make_strip();
	ok;
}

/* Crippling Shot slows the monster without a crash (cmd2.c:4261-4283) */
static int test_crippling(void *state) {
	struct monster *mon;
	struct object *ammo;
	int i;

	make_strip();
	give_ability(SKILL_ARCHERY, "Crippling Shot");
	ammo = arm(40);
	mon = add_monster(2, "Wolf");
	reset_counts();
	/* Fixed seed: hits, criticals and the will check are random */
	Rand_quick = false;
	state_i = 0;
	Rand_state_init(1);
	for (i = 0; i < 30 && !n_cripple; i++) {
		player->state.skill_use[SKILL_ARCHERY] = 200;
		mon->m_timed[MON_TMD_SLOW] = 0;
		target_set_monster(mon);
		fire_at(ammo, DIR_TARGET);
	}
	require(n_cripple > 0);
	require(streq(last_msg, "Your shot cripples the Wolf!"));
	require(mon->m_timed[MON_TMD_SLOW] >= 2);
	eq(mon->m_timed[MON_TMD_FAST], 0);
	take_ability(SKILL_ARCHERY, "Crippling Shot");
	disarm();
	make_strip();
	ok;
}

/* Puncture: an arrow stopped by armour deals 5 (cmd2.c:4122-4141) */
static int test_puncture(void *state) {
	struct monster *mon;
	struct object *ammo;
	int pd, ps, i;

	make_strip();
	give_ability(SKILL_ARCHERY, "Puncture");
	ammo = arm(20);
	mon = add_monster(2, "Wolf");
	pd = mon->race->pd;
	ps = mon->race->ps;
	mon->race->pd = 100;
	mon->race->ps = 100;
	reset_counts();
	for (i = 0; i < 10 && !n_vulnerable; i++) {
		player->state.skill_use[SKILL_ARCHERY] = 200;
		target_set_monster(mon);
		fire_at(ammo, DIR_TARGET);
	}
	require(n_vulnerable > 0);
	eq(last_dam, 5);
	mon->race->pd = pd;
	mon->race->ps = ps;
	take_ability(SKILL_ARCHERY, "Puncture");
	disarm();
	make_strip();
	ok;
}

/* Deadly Hail uses up the bonus from a kill (cmd2.c:3815-3820, 4170) */
static int test_deadly_hail(void *state) {
	struct monster *mon;
	struct object *ammo;
	int i;

	make_strip();
	ammo = arm(20);
	mon = add_monster(2, "Wolf");

	/* Without the ability, no bonus but the flag is still cleared */
	reset_counts();
	player->killed_enemy_with_arrow = true;
	player->state.skill_use[SKILL_ARCHERY] = 200;
	target_set_monster(mon);
	fire_at(ammo, DIR_TARGET);
	eq(n_tears, 0);
	require(!player->killed_enemy_with_arrow);

	give_ability(SKILL_ARCHERY, "Deadly Hail");
	for (i = 0; i < 10 && !n_tears; i++) {
		player->killed_enemy_with_arrow = true;
		player->state.skill_use[SKILL_ARCHERY] = 200;
		target_set_monster(mon);
		fire_at(ammo, DIR_TARGET);
	}
	eq(n_tears, 1);
	require(!player->killed_enemy_with_arrow);
	take_ability(SKILL_ARCHERY, "Deadly Hail");
	disarm();
	make_strip();
	ok;
}

/* Empty quiver messages (cmd2.c:3722-3743) */
static int test_empty_quiver(void *state) {
	struct object *ammo;

	make_strip();
	ammo = arm(1);
	player->body.slots[slot_by_name(player, "first quiver")].obj = NULL;
	reset_counts();
	do_cmd_fire_quiver1();
	require(streq(last_msg, "You have no arrows in your 1st quiver."));
	do_cmd_fire_quiver2();
	require(streq(last_msg, "You have no arrows in your 2nd quiver."));
	(void) ammo;
	disarm();
	ok;
}

/* Automatic throwing picks the nearest monster (cmd2.c:4651-4674) */
static int test_auto_throw_nearest(void *state) {
	struct monster *near, *far;
	struct object *dagger;

	make_strip();
	dagger = make_obj(TV_SWORD, "Dagger", 1);
	gear_insert_end(player, dagger);
	player->upkeep->update |= (PU_INVEN);
	update_stuff(player);
	near = add_monster(2, "Wolf");
	far = add_monster(5, "Wolf");
	player->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);
	update_stuff(player);
	mflag_on(near->mflag, MFLAG_VISIBLE);
	mflag_on(far->mflag, MFLAG_VISIBLE);
	target_set_monster(NULL);
	do_cmd_automatic_throw();
	cmdq_flush();
	ptreq(target_get_monster(), near);
	disarm();
	make_strip();
	ok;
}

/* The radiance stun helper adds to the stun counter up to its limit */
static int test_add_stun(void *state) {
	struct monster *mon;

	make_strip();
	mon = add_monster(2, "Wolf");
	mon->m_timed[MON_TMD_STUN] = 10;
	require(mon_add_stun(mon, 7));
	eq(mon->m_timed[MON_TMD_STUN], 17);
	mon_add_stun(mon, 500);
	eq(mon->m_timed[MON_TMD_STUN], 255);
	make_strip();
	ok;
}

/* Throwing from the quiver takes off one arrow only (cmd2.c:4687-4694,
 * object2.c:5180-5199) */
static int test_throw_quiver(void *state) {
	struct object *ammo;

	make_strip();
	ammo = arm(20);
	reset_counts();
	throw_at(ammo, 6);
	eq(n_unquiver, 1);
	ptreq(equipped_item_by_slot_name(player, "first quiver"), ammo);
	eq(ammo->number, 19);
	/* What is left in the quiver is not counted (cmd2.c:4764-4769) */
	require(prefix(have_msg, "You have no more Arrows ("));

	/* Like arrows in the pack are */
	gear_insert_end(player, make_obj(TV_ARROW, "Arrow", 5));
	player->upkeep->update |= (PU_INVEN);
	update_stuff(player);
	reset_counts();
	throw_at(ammo, 6);
	eq(ammo->number, 18);
	require(prefix(have_msg, "You have 5 Arrows ("));

	/* The last one: the quiver slot is left empty */
	ammo->number = 1;
	reset_counts();
	throw_at(ammo, 6);
	eq(n_unquiver, 1);
	null(equipped_item_by_slot_name(player, "first quiver"));
	disarm();
	make_strip();
	ok;
}

/* The thrown weapon has left the pack before the off-hand weapon it allowed is
 * taken off (cmd2.c:4690, 4764-4769, 4829), so a full pack does not overflow.
 * With a similar weapon underfoot an overflow would merge the two. */
static int test_throw_two_weapon(void *state) {
	int underfoot;

	for (underfoot = 0; underfoot < 2; underfoot++) {
		struct object *dagger = make_obj(TV_SWORD, "Dagger", 1);
		struct object *sword = make_obj(TV_SWORD, "Curved Sword", 1);
		struct object *obj;
		int i, n_floor = 0;

		make_strip();
		disarm();
		for (i = 0; i < z_info->pack_size; i++) {
			obj = make_obj(TV_POTION, "Clarity", 1);
			notnull(obj);
			/* Inscribe it so it doesn't stack */
			obj->note = quark_add(format("%d", i));
			gear_insert_end(player, obj);
		}
		add_ability(&dagger->abilities,
					lookup_ability(SKILL_MELEE, "Two Weapon Fighting"));
		if (underfoot) {
			obj = object_new();
			object_copy(obj, dagger);
			drop_near(cave, &obj, 0, player->grid, false, false);
		}
		gear_insert_end(player, dagger);
		inven_wield(dagger, slot_by_name(player, "weapon"));
		update_stuff(player);
		gear_insert_end(player, sword);
		inven_wield(sword, slot_by_name(player, "arm"));
		update_stuff(player);
		ptreq(equipped_item_by_slot_name(player, "arm"), sword);
		eq(pack_slots_used(player), z_info->pack_size);

		reset_counts();
		throw_at(dagger, 6);
		eq(n_overflow, 0);
		null(equipped_item_by_slot_name(player, "weapon"));
		null(equipped_item_by_slot_name(player, "arm"));
		require(object_is_carried(player, sword));
		eq(pack_slots_used(player), z_info->pack_size + 1);
		for (obj = player->gear; obj; obj = obj->next) {
			require(obj->kind != lookup_kind(TV_SWORD,
				lookup_sval(TV_SWORD, "Dagger")));
		}

		/* The thrown one lies further along the strip, in any row of it */
		for (i = 1; i < 10; i++) {
			int y;
			for (y = -1; y <= 1; y++) {
				obj = square_object(cave, loc_sum(start, loc(i, y)));
				if (obj && obj->tval == TV_SWORD) n_floor += obj->number;
			}
		}
		eq(n_floor, 1);
		obj = square_object(cave, player->grid);
		eq(obj ? obj->number : 0, underfoot);
		disarm();
		make_strip();
	}
	ok;
}

static void fletch_start(struct object *obj)
{
	player->upkeep->energy_use = 0;
	cmdq_push(CMD_FLETCH);
	cmd_set_arg_item(cmdq_peek(), "item", obj);
	cmdq_pop(CTX_GAME);
}

/* Fletchery (cmd2.c:1870-1952, dungeon.c:1833-1852, cave.c:5056-5068) */
static int test_fletchery(void *state) {
	struct object *ammo;
	struct object *obj;
	int turns = 0, total = 0, improved = 0;

	make_strip();
	ammo = arm(5);

	/* Without the ability */
	reset_counts();
	fletch_start(ammo);
	require(streq(last_msg,
				  "You need the ability 'fletchery' to use this command."));
	eq(player->upkeep->energy_use, 0);

	/* Uninterrupted: one turn to start and one per arrow */
	give_ability(SKILL_ARCHERY, "Fletchery");
	reset_counts();
	fletch_start(ammo);
	eq(player->upkeep->energy_use, z_info->move_energy);
	eq(player->upkeep->fletching, 5);
	turns = 1;
	while (cmd_get_nrepeats() > 0) {
		cmdq_pop(CTX_GAME);
		turns++;
	}
	eq(turns, 6);
	eq(player->upkeep->fletching, 0);
	require(streq(last_msg, "You improve 5 arrows."));
	/* The whole stack leaves the quiver for the pack (cmd2.c:1925-1935) */
	null(equipped_item_by_slot_name(player, "first quiver"));
	obj = NULL;
	for (ammo = player->gear; ammo; ammo = ammo->next) {
		if (ammo->tval == TV_ARROW) obj = ammo;
	}
	notnull(obj);
	require(!object_is_equipped(player->body, obj));
	eq(obj->att, 3);
	eq(obj->number, 5);
	obj = NULL;

	/* An improved stack cannot be fletched again */
	require(!player->upkeep->fletching);
	disarm();

	/* Interrupted after two turns: two arrows improved */
	ammo = arm(5);
	fletch_start(ammo);
	cmdq_pop(CTX_GAME);
	cmdq_pop(CTX_GAME);
	disturb(player, false);
	require(streq(last_msg, "You improve 2 arrows."));
	eq(player->upkeep->fletching, 0);
	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->tval != TV_ARROW) continue;
		total += obj->number;
		if (obj->att == 3) improved += obj->number;
	}
	eq(total, 5);
	eq(improved, 2);
	disarm();

	/* Interrupted at once: none improved */
	ammo = arm(1);
	fletch_start(ammo);
	disturb(player, false);
	require(streq(last_msg, "You did not manage to improve any arrows."));
	eq(ammo->att, 0);

	/* One arrow: singular message */
	fletch_start(ammo);
	cmdq_pop(CTX_GAME);
	require(streq(last_msg, "You improve 1 arrow."));
	take_ability(SKILL_ARCHERY, "Fletchery");
	disarm();
	ok;
}

const char *suite_name = "player/ranged";
struct test tests[] = {
	{ "breakage", test_breakage },
	{ "fly-past", test_fly_past },
	{ "peaceful", test_peaceful },
	{ "closest-range", test_closest_range },
	{ "crippling", test_crippling },
	{ "puncture", test_puncture },
	{ "deadly-hail", test_deadly_hail },
	{ "empty-quiver", test_empty_quiver },
	{ "auto-throw-nearest", test_auto_throw_nearest },
	{ "add-stun", test_add_stun },
	{ "throw-quiver", test_throw_quiver },
	{ "throw-two-weapon", test_throw_two_weapon },
	{ "fletchery", test_fletchery },
	{ NULL, NULL }
};
