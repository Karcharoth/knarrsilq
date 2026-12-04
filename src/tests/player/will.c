/* player/will */
/* Perception and Will abilities, and staff charges under Channeling. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "combat.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-calcs.h"
#include "mon-lore.h"
#include "mon-make.h"
#include "mon-util.h"
#include "obj-desc.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-util.h"
#include "z-rand.h"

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
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static void recalc(void)
{
	player->upkeep->update |= (PU_BONUS);
	update_stuff(player);
}

static void give_ability(int skill, const char *name)
{
	struct ability *ability = lookup_ability(skill, name);

	add_ability(&player->abilities, ability);
	locate_ability(player->abilities, ability)->active = true;
	recalc();
}

static void take_ability(int skill, const char *name)
{
	remove_ability(&player->abilities, lookup_ability(skill, name));
	recalc();
}

static void clear_area(void)
{
	int y, x;

	for (y = -3; y <= 3; y++) {
		for (x = -3; x <= 3; x++) {
			struct loc grid = loc_sum(player->grid, loc(x, y));

			if (square_monster(cave, grid)) delete_monster(cave, grid);
			if (!loc_eq(grid, player->grid)) {
				square_set_feat(cave, grid, FEAT_FLOOR);
			}
		}
	}
}

static struct object *make_staff(const char *name)
{
	struct object_kind *kind = lookup_kind(TV_STAFF,
		lookup_sval(TV_STAFF, name));
	struct object *obj;

	if (!kind) return NULL;
	obj = object_new();
	object_prep(obj, kind, 0, RANDOMISE);
	obj->number = 1;
	return obj;
}

/* Master Hunter adds kills of the race, up to half Perception
 * (Sil-Q cmd1.c master_hunter_bonus) */
static int test_master_hunter(void *state) {
	struct monster *mon;
	struct monster_lore *lore;
	int base, with;

	clear_area();
	mon = t_add_monster(cave, loc_sum(player->grid, loc(1, 0)),
		"Orc soldier");
	require(mon);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	lore = get_lore(mon->race);
	lore->pkills = 10;
	player->skill_base[SKILL_PERCEPTION] = 10;
	recalc();
	require(player->state.skill_use[SKILL_PERCEPTION] >= 10);
	base = total_player_attack(player, mon, 0);
	give_ability(SKILL_PERCEPTION, "Master Hunter");
	with = total_player_attack(player, mon, 0);
	eq(with - base,
		MIN(10, player->state.skill_use[SKILL_PERCEPTION] / 2));
	take_ability(SKILL_PERCEPTION, "Master Hunter");
	lore->pkills = 0;
	delete_monster(cave, mon->grid);
	ok;
}

/* Strength in Adversity: STR, DEX and GRA +1 at half health, +3 at a
 * quarter (Sil-Q xtra1.c calc_bonuses) */
static int test_strength_in_adversity(void *state) {
	int16_t chp = player->chp;
	int i, stats[] = { STAT_STR, STAT_DEX, STAT_GRA };
	int16_t before[3];

	player->chp = player->mhp;
	give_ability(SKILL_WILL, "Strength in Adversity");
	for (i = 0; i < 3; i++) before[i] = player->state.stat_misc_mod[stats[i]];
	player->chp = player->mhp / 2;
	recalc();
	for (i = 0; i < 3; i++) {
		eq(player->state.stat_misc_mod[stats[i]], before[i] + 1);
	}
	player->chp = player->mhp / 4;
	recalc();
	for (i = 0; i < 3; i++) {
		eq(player->state.stat_misc_mod[stats[i]], before[i] + 3);
	}
	eq(player->state.stat_misc_mod[STAT_CON], 0);
	take_ability(SKILL_WILL, "Strength in Adversity");
	player->chp = chp;
	recalc();
	ok;
}

/* Indomitable protects from fear, confusion, stun and hallucination and
 * slows hunger (Sil-Q xtra1.c calc_bonuses) */
static int test_indomitable(void *state) {
	int hunger;

	recalc();
	hunger = player->state.flags[OF_HUNGER];
	eq(player->state.flags[OF_PROT_FEAR], 0);
	give_ability(SKILL_WILL, "Indomitable");
	eq(player->state.flags[OF_PROT_FEAR], 1);
	eq(player->state.flags[OF_PROT_CONF], 1);
	eq(player->state.flags[OF_PROT_STUN], 1);
	eq(player->state.flags[OF_PROT_HALLU], 1);
	eq(player->state.flags[OF_HUNGER], hunger - 1);
	take_ability(SKILL_WILL, "Indomitable");
	ok;
}

/* Vengeance adds its counter to the melee dice, only with the ability
 * (Sil-Q xtra1.c total_mdd) */
static int test_vengeance_dice(void *state) {
	int dd;

	player->vengeance = 0;
	recalc();
	dd = player->state.mdd;
	player->vengeance = 1;
	recalc();
	eq(player->state.mdd, dd);
	give_ability(SKILL_WILL, "Vengeance");
	eq(player->state.mdd, dd + 1);
	player->vengeance = 0;
	recalc();
	eq(player->state.mdd, dd);
	take_ability(SKILL_WILL, "Vengeance");
	ok;
}

/* Formidable: the player's wounds give monsters no morale
 * (Sil-Q melee2.c calc_morale) */
static int test_formidable_morale(void *state) {
	struct monster *mon;
	int16_t chp = player->chp;
	int healthy, hurt;

	clear_area();
	mon = t_add_monster(cave, loc_sum(player->grid, loc(2, 0)),
		"Orc soldier");
	require(mon);
	player->chp = player->mhp;
	calc_morale(mon);
	healthy = mon->morale;
	player->chp = 1;
	calc_morale(mon);
	hurt = mon->morale;
	eq(hurt, healthy + 80);
	give_ability(SKILL_WILL, "Formidable");
	calc_morale(mon);
	eq(mon->morale, healthy);
	take_ability(SKILL_WILL, "Formidable");
	player->chp = chp;
	delete_monster(cave, mon->grid);
	ok;
}

/* Keen Senses: any lit square that is not a wall, closed door or rubble
 * lights up a dark neighbour (Sil-Q cave.c seen_by_keen_senses) */
static int test_keen_senses(void *state) {
	struct loc dark = loc_sum(player->grid, loc(2, 0));
	struct loc door = loc_sum(player->grid, loc(2, 1));
	int d;

	clear_area();
	give_ability(SKILL_PERCEPTION, "Keen Senses");
	for (d = 0; d < 8; d++) {
		struct loc g = loc_sum(dark, ddgrid_ddd[d]);

		cave->squares[g.y][g.x].light = 0;
		sqinfo_off(square(cave, g)->info, SQUARE_VIEW);
	}
	square_set_feat(cave, door, FEAT_OPEN);
	sqinfo_on(square(cave, dark)->info, SQUARE_VIEW);
	sqinfo_on(square(cave, door)->info, SQUARE_VIEW);
	cave->squares[dark.y][dark.x].light = 0;
	cave->squares[door.y][door.x].light = 1;
	require(square_seen_by_keen_senses(cave, dark));
	square_set_feat(cave, door, FEAT_CLOSED);
	require(!square_seen_by_keen_senses(cave, dark));
	square_set_feat(cave, door, FEAT_FLOOR);
	take_ability(SKILL_PERCEPTION, "Keen Senses");
	ok;
}

/* A skill check with given rolls uses them, and the curse alternates */
static int test_skill_check_rolled(void *state) {
	int s[2] = { 7, 2 }, d[2] = { 3, 9 };
	bool cursed = player->cursed;

	player->cursed = false;
	eq(skill_check_rolled(source_player(), 5, 4, source_none(), s, d),
		(7 + 5) - (3 + 4));
	player->cursed = true;
	eq(skill_check_rolled(source_player(), 5, 4, source_none(), s, d),
		(2 + 5) - (3 + 4));
	player->cursed = cursed;
	ok;
}

/* Staffs are generated with doubled charges (Sil-Q object2.c charge_staff),
 * Self Knowledge, Dismay and Shadows included */
static int test_staff_generation(void *state) {
	const char *names[] = { "Light", "Shadows", "Self Knowledge", "Dismay" };
	int lo[] = { 8, 8, 4, 4 }, hi[] = { 16, 16, 8, 8 };
	int i, n;

	for (i = 0; i < 4; i++) {
		for (n = 0; n < 200; n++) {
			struct object *obj = make_staff(names[i]);

			require(obj);
			require(obj->pval % 2 == 0);
			require(obj->pval >= lo[i] && obj->pval <= hi[i]);
			object_delete(NULL, &obj);
		}
	}
	ok;
}

/* Without Channeling a use costs two charges and one charge is empty; with
 * it a use costs one (Sil-Q cmd6.c do_cmd_activate_staff, object1.c,
 * object2.c inven_item_charges) */
static int test_channeling_charges(void *state) {
	struct object *obj = make_staff("Light");
	char buf[80];

	require(obj);
	object_know(obj);
	obj->pval = 1;
	require(!obj_has_charges(obj));
	obj->pval = 3;
	require(obj_has_charges(obj));
	eq(staff_charge_cost(player), 2);
	eq(staff_charges_shown(player, obj), 1);
	obj->pval = 2;
	object_desc(buf, sizeof(buf), obj, ODESC_FULL, player);
	require(strstr(buf, "(1 charge)"));
	give_ability(SKILL_WILL, "Channeling");
	obj->pval = 1;
	require(obj_has_charges(obj));
	eq(staff_charge_cost(player), 1);
	obj->pval = 2;
	eq(staff_charges_shown(player, obj), 2);
	object_desc(buf, sizeof(buf), obj, ODESC_FULL, player);
	require(strstr(buf, "(2 charges)"));
	obj->pval = 0;
	require(!obj_has_charges(obj));
	take_ability(SKILL_WILL, "Channeling");
	object_delete(NULL, &obj);
	ok;
}

/* The player's light changes no square when it is 0; Inner Light adds 2
 * and sunlight 3 to the player's own light (Sil-Q cave.c update_view) */
static int test_player_light(void *state) {
	int plain, inner, sun;

	clear_area();
	player->upkeep->cur_light = 0;
	square_set_feat(cave, player->grid, FEAT_FLOOR);
	sqinfo_off(square(cave, player->grid)->info, SQUARE_GLOW);
	update_view(cave, player);
	eq(square_light(cave, player->grid), 0);
	give_ability(SKILL_WILL, "Inner Light");
	player->upkeep->cur_light = 0;
	update_view(cave, player);
	eq(square_light(cave, player->grid), 0);
	take_ability(SKILL_WILL, "Inner Light");

	player->upkeep->cur_light = 1;
	update_view(cave, player);
	plain = square_light(cave, player->grid);
	give_ability(SKILL_WILL, "Inner Light");
	player->upkeep->cur_light = 1;
	update_view(cave, player);
	inner = square_light(cave, player->grid);
	eq(inner, plain + 2);
	square_set_feat(cave, player->grid, FEAT_SUNLIGHT);
	player->upkeep->cur_light = 1;
	update_view(cave, player);
	sun = square_light(cave, player->grid);
	eq(sun, inner + 3);
	square_set_feat(cave, player->grid, FEAT_FLOOR);
	take_ability(SKILL_WILL, "Inner Light");
	ok;
}

const char *suite_name = "player/will";
struct test tests[] = {
	{ "master hunter", test_master_hunter },
	{ "strength in adversity", test_strength_in_adversity },
	{ "indomitable", test_indomitable },
	{ "vengeance dice", test_vengeance_dice },
	{ "formidable morale", test_formidable_morale },
	{ "keen senses", test_keen_senses },
	{ "skill check rolled", test_skill_check_rolled },
	{ "staff generation", test_staff_generation },
	{ "channeling charges", test_channeling_charges },
	{ "player light", test_player_light },
	{ NULL, NULL }
};
