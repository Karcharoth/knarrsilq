/* player/crown */
/* The Iron Crown, its Silmarils, and the truce in the throne room. */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-event.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-move.h"
#include "mon-make.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-info.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-history.h"
#include "player-quest.h"
#include "z-textblock.h"

static char msgs[16][256];
static int n_msg;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (data->message.msg && n_msg < 16) {
		my_strcpy(msgs[n_msg++], data->message.msg, sizeof(msgs[0]));
	}
}

/* The protection dice of the last attempt at the crown */
static int prt_dice, prt_sides;

static void damage_handler(game_event_type type, game_event_data *data,
		void *user)
{
	prt_dice = data->combat_damage.pd;
	prt_sides = data->combat_damage.ps;
}

static bool say_yes(const char *prompt)
{
	return true;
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
	player->gear = NULL;
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	event_add_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	get_check_hook = say_yes;
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	event_remove_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	cleanup_angband();
	return 0;
}

/* An unlit floor around the player, far from the edge of the map and with
 * nothing in it */
static void empty_room(void)
{
	struct loc grid, centre = loc(cave->width / 2, cave->height / 2);
	int i;

	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		if (cave_monster(cave, i)->race) delete_monster_idx(cave, i);
	}
	if (!loc_eq(player->grid, centre)) monster_swap(player->grid, centre);
	for (grid.y = 1; grid.y < cave->height - 1; grid.y++) {
		for (grid.x = 1; grid.x < cave->width - 1; grid.x++) {
			struct object *obj = square_object(cave, grid);
			while (obj) {
				struct object *next = obj->next;
				square_delete_object(cave, grid, obj, false, false);
				obj = next;
			}
			square_set_feat(cave, grid,
				distance(grid, player->grid) < 12 ?
				FEAT_FLOOR : FEAT_GRANITE);
			sqinfo_off(square(cave, grid)->info, SQUARE_GLOW);
		}
	}
	player->upkeep->generate_level = false;
}

static struct object *drop_crown(int silmarils)
{
	const struct artifact *art = lookup_artifact_name("of Morgoth");
	struct object *obj = object_new();
	bool note = false;

	object_prep(obj, lookup_kind(art->tval, art->sval), 0, RANDOMISE);
	obj->artifact = art;
	copy_artifact_data(obj, art);
	obj->number = 1;
	obj->pval = silmarils;
	object_flavor_aware(player, obj);
	object_know(obj);
	return floor_carry(cave, player->grid, obj, &note) ? obj : NULL;
}

static struct object *light(const char *name, int pval)
{
	struct object *obj = object_new();

	object_prep(obj, lookup_kind(TV_LIGHT, lookup_sval(TV_LIGHT, name)), 0,
		RANDOMISE);
	obj->number = 1;
	if (pval) obj->pval = pval;
	return obj;
}

static bool crown_text(struct object *crown, const char *text)
{
	textblock *tb = object_info(crown, OINFO_NONE);
	char buf[2048];
	bool found;

	(void) wcstombs(buf, textblock_text(tb), sizeof(buf));
	buf[sizeof(buf) - 1] = '\0';
	found = strstr(buf, text) != NULL;
	textblock_free(tb);
	return found;
}

/* lib/edit/artefact.txt N:175 to N:178, one description per state */
static int test_texts(void *state) {
	struct object *crown;

	empty_room();
	crown = drop_crown(3);
	notnull(crown);
	require(crown_text(crown, "mounted upon it the three Silmarils, greatest treasures of Middle-Earth. To attempt to cut a Silmaril from the crown, stand over it and press (k)."));
	crown->pval = 2;
	require(crown_text(crown, "Containing much of the power of he who is the mightiest among the Ainur, this plain iron crown has mounted upon it the two remaining Silmarils, greatest treasures of Middle-Earth."));
	require(!crown_text(crown, "press (k)"));
	crown->pval = 1;
	require(crown_text(crown, "Containing much of the power of he who is the mightiest among the Ainur, this plain iron crown has mounted upon it the sole remaining Silmaril, greatest treasure of Middle-Earth."));
	crown->pval = 0;
	require(crown_text(crown, "Once containing much of the power of he who is the mightiest among the Ainur, this plain iron crown now bears just three empty sockets: holes where should be stars."));
	ok;
}

/* cave.c:3303-3306: light radius 4, 5 and 6 with one to three Silmarils */
static int test_light(void *state) {
	struct object *crown;
	int i;

	empty_room();
	crown = drop_crown(3);
	notnull(crown);
	for (i = 3; i >= 0; i--) {
		int radius = i ? i + 3 : 0;

		crown->pval = i;
		update_view(cave, player);
		eq(square_light(cave, player->grid), radius ? radius + 1 : 0);
		eq(square_light(cave, loc_sum(player->grid, loc(6, 0))) > 0, i == 3);
		eq(square_light(cave, loc_sum(player->grid, loc(5, 0))) > 0, i >= 2);
		eq(square_light(cave, loc_sum(player->grid, loc(4, 0))) > 0, i >= 1);
		eq(square_light(cave, loc_sum(player->grid, loc(1, 0))) > 0, i >= 1);
	}
	ok;
}

/* files.c:4062-4080 */
static int test_possessed(void *state) {
	struct object *crown, *lamp, *sil;

	empty_room();
	eq(silmarils_possessed(player), 0);

	/* A lamp that shines as brightly is no Silmaril */
	lamp = light("Feanorian Lamp", 7);
	require(of_has(lamp->flags, OF_NO_FUEL));
	gear_insert_end(player, lamp);
	eq(silmarils_possessed(player), 0);
	sil = light("Silmaril", 0);
	sil->number = 2;
	gear_insert_end(player, sil);
	eq(silmarils_possessed(player), 2);
	crown = drop_crown(1);
	notnull(crown);
	square_excise_object(cave, player->grid, crown);
	delist_object(cave, crown);
	gear_insert_end(player, crown);
	eq(silmarils_possessed(player), 3);
	crown->pval = 0;
	eq(silmarils_possessed(player), 2);

	gear_excise_object(player, crown);
	gear_excise_object(player, sil);
	gear_excise_object(player, lamp);
	object_free(crown);
	object_free(sil);
	object_free(lamp);
	ok;
}

/* Make the next attempt at the crown certain to succeed or to fail */
static void set_strength(bool strong)
{
	player->state.skill_use[SKILL_MELEE] = strong ? 200 : -200;
	player->state.mdd = 50;
	player->state.mds = 50;
	n_msg = 0;
}

static int note_count(const char *text)
{
	struct history_info *list;
	size_t i, n = history_get_list(player, &list);
	int count = 0;

	for (i = 0; i < n; i++) {
		if (streq(list[i].event, text)) count++;
	}
	return count;
}

/* cmd3.c:965-1195 and xtra1.c:3112-3150 */
static int test_prise(void *state) {
	const char *note = "Cut a Silmaril from Morgoth's crown";
	struct object *crown;
	struct object *weapon = object_new();
	int notes;
	int32_t exp;

	empty_room();
	crown = drop_crown(3);
	notnull(crown);
	player->crown_seen = 0;
	player->crown_shatter = true;
	player->truce = false;
	object_prep(weapon, lookup_kind(TV_SWORD, lookup_sval(TV_SWORD,
		"Longsword")), 0, RANDOMISE);
	weapon->number = 1;
	gear_insert_end(player, weapon);
	player->body.slots[slot_by_name(player, "weapon")].obj = weapon;

	/* Failing says one thing */
	set_strength(false);
	prise_silmaril(player);
	eq(crown->pval, 3);
	eq(n_msg, 1);
	require(streq(msgs[0], "Try though you might, you were unable to free a Silmaril."));

	set_strength(true);
	prt_dice = prt_sides = 0;
	prise_silmaril(player);
	eq(crown->pval, 2);
	eq(prt_dice, 10);
	eq(prt_sides, 4);
	require(streq(msgs[0], "You have freed a Silmaril!"));
	eq(note_count(note), 1);
	eq(player->crown_seen, 1 << 2);

	/* Each new state of the crown is worth 100 experience, and no note */
	notes = note_count("Found The Massive Iron Crown of Morgoth");
	exp = player->ident_exp;
	set_strength(true);
	prt_dice = prt_sides = 0;
	prise_silmaril(player);
	eq(crown->pval, 1);
	eq(prt_dice, 10);
	eq(prt_sides, 4);
	require(streq(msgs[0], "The fates be damned! You free a second Silmaril."));
	eq(player->ident_exp, exp + 100);
	eq(player->cursed, false);
	update_player_object_knowledge(player);
	eq(player->ident_exp, exp + 100);

	set_strength(true);
	prt_dice = prt_sides = 0;
	prise_silmaril(player);
	eq(crown->pval, 0);
	eq(prt_dice, 10);
	eq(prt_sides, 4);
	eq(player->cursed, true);
	eq(player->ident_exp, exp + 200);
	eq(n_msg, 5);
	require(streq(msgs[0], "Looking into the hallowed light of the final Silmaril, you are filled with a strange dread."));
	require(streq(msgs[1], "You free the final Silmaril. You have a very bad feeling about this."));
	require(prefix(msgs[2], "You have "));
	require(streq(msgs[3], "You hear a cry of vengeance echo through the Iron Hells."));
	require(streq(msgs[4], "You feel your doom awaiting you."));
	eq(player->morgoth_state, 2);
	eq(silmarils_possessed(player), 3);
	eq(note_count(note), 3);
	eq(note_count("Found The Massive Iron Crown of Morgoth"), notes);
	ok;
}

/* With Morgoth dead the last Silmaril brings no cry of vengeance (DEVIATIONS);
 * waking and anger_morgoth(2) still happen, as cmd3.c:1185-1191 */
static int test_prise_morgoth_dead(void *state) {
	struct object *crown;

	empty_room();
	crown = drop_crown(1);
	notnull(crown);
	player->truce = false;
	player->morgoth_slain = true;
	player->morgoth_state = 1;
	set_strength(true);
	prise_silmaril(player);
	player->morgoth_slain = false;
	eq(crown->pval, 0);
	eq(n_msg, 3);
	require(prefix(msgs[2], "You have "));
	eq(player->morgoth_state, 2);
	ok;
}

static struct monster *place(const char *name, int dx, int dy, int alertness)
{
	struct monster_group_info info = { 0, 0 };
	struct loc grid = loc_sum(player->grid, loc(dx, dy));

	if (!place_new_monster_one(cave, grid, lookup_monster(name), false, true,
		info, ORIGIN_DROP)) return NULL;
	square_monster(cave, grid)->alertness = alertness;
	return square_monster(cave, grid);
}

/* A dead monster does not stop a weapon from shattering (cmd3.c:946-962) */
static int test_shatter(void *state) {
	struct monster *dead;

	empty_room();
	notnull(equipped_item_by_slot_name(player, "weapon"));
	dead = place("Orc soldier", 3, 0, ALERTNESS_UNWARY);
	notnull(dead);
	notnull(place("Orc soldier", 4, 0, ALERTNESS_UNWARY));
	delete_monster_idx(cave, dead->midx);
	null(dead->race);
	n_msg = 0;
	shatter_weapon(player, 2);
	eq(n_msg, 2);
	null(equipped_item_by_slot_name(player, "weapon"));
	ok;
}

/* The noise of the cry comes from the monster that lets it out */
static int test_cry(void *state) {
	struct monster *unwary, *crier;

	empty_room();
	unwary = place("Orc soldier", -3, 0, ALERTNESS_UNWARY);
	crier = place("Orc soldier", 5, 0, ALERTNESS_VERY_ALERT);
	require(unwary && crier);
	mflag_off(crier->mflag, MFLAG_VISIBLE);
	player->truce = true;
	n_msg = 0;
	break_truce(player, false);
	eq(player->truce, false);
	require(n_msg >= 1);
	require(!monster_is_visible(crier));
	require(streq(msgs[0], "Something lets out a cry! The tension is broken."));
	require(loc_eq(cave->monster_noise.centre, crier->grid));
	ok;
}

/* The knocked-off crown goes through drop_near, one object to a square,
 * and is not lost (Sil-Q cmd1.c:328-355, xtra2.c:1964, object2.c:3904) */
static int test_crown_drop(void *state) {
	const struct artifact *art = lookup_artifact_name("of Morgoth");
	struct monster *morgoth;
	struct object *crown = NULL;
	struct loc grid;
	int i, piles = 0;

	empty_room();
	mark_artifact_created(art, false);
	morgoth = place("Morgoth, Lord of Darkness", 1, 0, 0);
	require(morgoth);

	/* Something on every square around him, the player's included */
	for (i = 0; i < 8; i++) {
		struct object *obj = object_new();
		bool note;

		grid = loc_sum(morgoth->grid, ddgrid_ddd[i]);
		object_prep(obj, lookup_kind(TV_SWORD, lookup_sval(TV_SWORD,
			"Dagger")), 0, MINIMISE);
		obj->number = 1;
		require(floor_carry(cave, grid, obj, &note));
	}
	grid = player->grid;
	require(square_object(cave, grid));

	drop_iron_crown(morgoth, "His crown falls.");
	for (grid.y = 1; grid.y < cave->height - 1; grid.y++) {
		for (grid.x = 1; grid.x < cave->width - 1; grid.x++) {
			struct object *obj = square_object(cave, grid);
			if (obj && obj->next) piles++;
			for (; obj; obj = obj->next) {
				if (obj->artifact == art) crown = obj;
			}
		}
	}
	notnull(crown);
	eq(piles, 0);
	require(is_artifact_created(art));
	delete_monster(cave, morgoth->grid);
	ok;
}

const char *suite_name = "player/crown";
struct test tests[] = {
	{ "texts", test_texts },
	{ "light", test_light },
	{ "silmarils possessed", test_possessed },
	{ "prise", test_prise },
	{ "prise morgoth dead", test_prise_morgoth_dead },
	{ "shatter", test_shatter },
	{ "cry", test_cry },
	{ "crown drop", test_crown_drop },
	{ NULL, NULL }
};
