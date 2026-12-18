/* object/generation */
/* Object generation, drop types, jewellery values and chest traps
 * (Sil-Q object2.c make_object, get_obj_num_prep, a_m_aux_3; tables.c
 * chest_traps). */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "init.h"
#include "message.h"
#include "mon-util.h"
#include "monster.h"
#include "obj-chest.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "object.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "z-rand.h"

/* Defined in obj-chest.c */
extern struct chest_trap *chest_traps;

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
	Rand_quick = false;
	Rand_state_init(34);
	return 0;
}

int teardown_tests(void *state) {
	cleanup_angband();
	return 0;
}

static struct object_kind *kind_of(int tval, const char *name)
{
	int sval = lookup_sval(tval, name);

	return (sval < 0) ? NULL : lookup_kind(tval, sval);
}

static bool drop_has(const struct drop *d, const struct object_kind *k)
{
	struct poss_item *item;

	for (item = d->poss; item; item = item->next) {
		if (item->kidx == k->kidx) return true;
	}
	return false;
}

/* Drop types: "not damaged", "damaged", bows without arrows, jewellery */
static int test_drop_types(void *state) {
	struct drop *d;
	struct poss_item *item;

	require(lookup_drop("not damaged"));
	null(lookup_drop("nonesuch"));
	d = lookup_drop("damaged");
	require(d);
	eq(drop_has(d, kind_of(TV_HELM, "Rusty Helm")), true);
	eq(drop_has(d, kind_of(TV_BOOTS, "Pair of Shabby Boots")), true);
	eq(drop_has(d, kind_of(TV_SHIELD, "Broken Shield")), true);
	d = lookup_drop("bow");
	require(d);
	for (item = d->poss; item; item = item->next) {
		eq(k_info[item->kidx].tval == TV_ARROW, false);
	}
	d = lookup_drop("jewellery");
	require(d);
	eq(drop_has(d, kind_of(TV_RING, "Strength")), true);
	eq(drop_has(d, kind_of(TV_RING, "Accuracy")), true);
	eq(drop_has(d, kind_of(TV_AMULET, "Last Chances")), true);
	eq(drop_has(d, kind_of(TV_AMULET, "the Vigilant Eye")), true);
	ok;
}

/* Damaged items come only from the "damaged" drop type, without magic */
static int test_damaged(void *state) {
	int i, damaged = 0;

	player->depth = 1;
	for (i = 0; i < 20000; i++) {
		struct object *obj = make_object(NULL, 1, i % 3 == 1, i % 3 == 2,
			(i % 2) ? lookup_drop("not damaged") : NULL);

		if (!obj) continue;
		if (of_has(obj->flags, OF_DAMAGED)) damaged++;
		object_delete(NULL, &obj);
	}
	eq(damaged, 0);
	for (i = 0; i < 200; i++) {
		struct object *obj = make_object(NULL, 1, false, false,
			lookup_drop("damaged"));

		require(obj);
		if (!obj->artifact) {
			eq(of_has(obj->flags, OF_DAMAGED), true);
			null(obj->ego);
		}
		object_delete(NULL, &obj);
	}
	ok;
}

/* Good and great monster drops choose from the good and great lists */
static int test_great_override(void *state) {
	struct drop *great = lookup_drop("great");
	int i;

	require(great);
	for (i = 0; i < 2000; i++) {
		struct object *obj = make_object(NULL, 10, false, true,
			lookup_drop("not damaged"));

		if (!obj) continue;
		if (!obj->artifact || !kf_has(obj->kind->kind_flags,
				KF_INSTA_ART)) {
			struct poss_item *item;
			bool found = false;

			for (item = great->poss; item; item = item->next) {
				if (item->kidx == obj->kind->kidx) found = true;
			}
			eq(found, true);
		}
		object_delete(NULL, &obj);
	}
	ok;
}

/* Ring of Strength at level 10: (10 + 1d15) / 20, 1 in 40 % */
static int test_ring_strength(void *state) {
	struct object_kind *k = kind_of(TV_RING, "Strength");
	int i, ones = 0;

	require(k);
	for (i = 0; i < 10000; i++) {
		struct object obj;
		int v;

		object_prep(&obj, k, 10, RANDOMISE);
		apply_magic(&obj, 10, false, false, false);
		v = obj.modifiers[OBJ_MOD_STR];
		require((v == 0) || (v == 1));
		if (v == 1) ones++;
		eq(of_has(obj.flags, OF_CURSED), false);
		object_wipe(&obj);
	}
	/* 40 % of 10000, binomial sd about 49 */
	require(ones > 3800 && ones < 4200);
	ok;
}

/* Accuracy, Protection, Ered Luin, Vigilant Eye at fixed levels */
static int test_jewellery_values(void *state) {
	int i;

	for (i = 0; i < 2000; i++) {
		struct object obj;

		object_prep(&obj, kind_of(TV_RING, "Accuracy"), 1, RANDOMISE);
		apply_magic(&obj, 1, false, false, false);
		eq(obj.att, 1);
		object_wipe(&obj);

		object_prep(&obj, kind_of(TV_RING, "Accuracy"), 20, RANDOMISE);
		apply_magic(&obj, 20, false, false, false);
		require(obj.att == 2 || obj.att == 3);
		object_wipe(&obj);

		object_prep(&obj, kind_of(TV_RING, "Protection"), 1, RANDOMISE);
		apply_magic(&obj, 1, false, false, false);
		eq(obj.pd, 1);
		eq(obj.ps, 1);
		object_wipe(&obj);

		object_prep(&obj, kind_of(TV_RING, "Protection"), 20, RANDOMISE);
		apply_magic(&obj, 20, false, false, false);
		require(obj.ps == 2 || obj.ps == 3);
		object_wipe(&obj);

		object_prep(&obj, kind_of(TV_AMULET, "the Vigilant Eye"), 10,
			RANDOMISE);
		apply_magic(&obj, 10, false, false, false);
		require(obj.modifiers[OBJ_MOD_PERCEPTION] == 2
			|| obj.modifiers[OBJ_MOD_PERCEPTION] == 3);
		object_wipe(&obj);

		object_prep(&obj, kind_of(TV_RING, "Ered Luin"), 1, RANDOMISE);
		apply_magic(&obj, 1, false, false, false);
		eq(obj.modifiers[OBJ_MOD_WILL], 1);
		object_wipe(&obj);
	}
	ok;
}

/* Mallorn torches: 50 turns, or 20-50 on 1 in 3 */
static int test_mallorn(void *state) {
	struct object_kind *k = kind_of(TV_LIGHT, "Mallorn Torch");
	int i, under = 0;

	require(k);
	for (i = 0; i < 3000; i++) {
		struct object obj;

		object_prep(&obj, k, 5, RANDOMISE);
		apply_magic(&obj, 5, false, false, false);
		require(obj.timeout >= 20 && obj.timeout <= 50);
		if (obj.timeout < 50) under++;
		object_wipe(&obj);
	}
	/* (1/3) * (30/31) of 3000 = 968 */
	require(under > 880 && under < 1060);
	ok;
}

/* Arrows: 20 + 1d(30 - depth), doubled with an empty quiver */
static int test_arrows(void *state) {
	int i, n = 0;

	player->depth = 20;
	for (i = 0; i < 20000 && n < 200; i++) {
		struct object *obj = make_object(NULL, 20, false, false, NULL);

		if (!obj) continue;
		if (tval_is_ammo(obj)) {
			/* Artefact arrows come singly */
			if (obj->artifact) {
				object_delete(NULL, &obj);
				continue;
			}
			n++;
			/* Unhalved 2 * (21..30); fine or special arrows are halved */
			require(obj->number >= 21 && obj->number <= 60);
			if (!obj->ego && !obj->artifact && obj->att == obj->kind->att) {
				require(obj->number >= 42);
			}
		}
		object_delete(NULL, &obj);
	}
	require(n > 0);
	ok;
}

/* Skeletons are made unsearched */
static int test_skeleton(void *state) {
	struct object obj;

	object_prep(&obj, kind_of(TV_USELESS, "Orc Skeleton"), 1, RANDOMISE);
	apply_magic(&obj, 1, false, false, false);
	eq(obj.pval, 1);
	object_wipe(&obj);
	ok;
}

/* Chest traps: the table bits, which chests are trapped, trap names */
static int test_chest_traps(void *state) {
	struct object obj;
	struct chest_trap *trap = chest_traps;
	int flags[] = { 0, CHEST_GAS_CONF, CHEST_GAS_STUN, CHEST_GAS_POISON,
		CHEST_NEEDLE_HALLU, CHEST_NEEDLE_ENTRANCE, CHEST_NEEDLE_LOSE_STR };
	size_t i;

	for (i = 0; i < N_ELEMENTS(flags); i++) {
		require(trap);
		eq(trap->flag, flags[i]);
		trap = trap->next;
	}
	object_prep(&obj, kind_of(TV_CHEST, "Small wooden chest"), 1, RANDOMISE);
	obj.pval = 1;
	eq(is_trapped_chest(&obj), true);
	obj.pval = 4;
	eq(is_trapped_chest(&obj), false);
	require(streq(chest_trap_name(&obj), "Locked"));
	obj.pval = 17;
	require(streq(chest_trap_name(&obj), "Multiple Traps"));
	obj.pval = 14;
	require(streq(chest_trap_name(&obj), "Poison Needle"));
	obj.pval = -4;
	require(streq(chest_trap_name(&obj), "unlocked"));
	obj.pval = -1;
	require(streq(chest_trap_name(&obj), "disarmed"));
	object_wipe(&obj);
	ok;
}

/* A random artefact counts towards too_many_artefacts (object2.c:2671-2673) */
static int test_artefact_count(void *state) {
	int i, j;

	player->depth = 20;
	for (i = 0; i < z_info->a_max; i++) {
		const struct artifact *art = &a_info[i];
		struct object_kind *kind;
		bool made = false;

		if (!art->name || of_has(art->flags, OF_NO_RANDOM)) continue;
		kind = lookup_kind(art->tval, art->sval);
		if (!kind || kf_has(kind->kind_flags, KF_INSTA_ART)) continue;

		player->num_artefacts = 0;
		for (j = 0; j < 20000 && !made; j++) {
			struct object obj;

			object_prep(&obj, kind, 20, RANDOMISE);
			apply_magic(&obj, 20, true, true, true);
			if (obj.artifact) {
				made = true;
				eq(player->num_artefacts, 1);
				mark_artifact_created(obj.artifact, false);
			}
			object_wipe(&obj);
		}
		eq(made, true);
		break;
	}
	ok;
}

/* The recount on load: random artefacts only (load.c:86-102) */
static int test_artefact_recount(void *state) {
	const struct artifact *normal = NULL, *special = NULL, *chosen = NULL;
	int i;

	for (i = 0; i < z_info->a_max; i++) {
		const struct artifact *art = &a_info[i];
		struct object_kind *kind;

		if (!art->name) continue;
		kind = lookup_kind(art->tval, art->sval);
		if (!kind) continue;
		mark_artifact_created(art, false);
		if (of_has(art->flags, OF_NO_RANDOM)) {
			if (!chosen) chosen = art;
		} else if (kf_has(kind->kind_flags, KF_INSTA_ART)) {
			if (!special) special = art;
		} else if (!normal) {
			normal = art;
		}
	}
	require(normal && special && chosen);
	mark_artifact_created(normal, true);
	mark_artifact_created(special, true);
	mark_artifact_created(chosen, true);
	player->num_artefacts = 7;
	recount_artefacts(player);
	eq(player->num_artefacts, 1);
	mark_artifact_created(normal, false);
	mark_artifact_created(special, false);
	mark_artifact_created(chosen, false);
	recount_artefacts(player);
	eq(player->num_artefacts, 0);
	ok;
}

/* An arena with the player outside it; cave is the arena */
static struct chunk *arena(int size)
{
	struct chunk *c = t_build_arena(size, size);

	cave = c;
	return c;
}

/* Put a filler object (dried meat, which a torch never merges with) */
static void put_filler(struct chunk *c, struct loc grid)
{
	struct object *obj = object_new();
	bool dummy = true;

	object_prep(obj, kind_of(TV_FOOD, "Strip of Dried Meat"), 1, RANDOMISE);
	floor_carry(c, grid, obj, &dummy);
}

static struct object *new_torch(int timeout)
{
	struct object *obj = object_new();

	object_prep(obj, kind_of(TV_LIGHT, "Wooden Torch"), 1, RANDOMISE);
	obj->timeout = timeout;
	return obj;
}

static int count_objects(struct chunk *c)
{
	struct loc g;
	int n = 0;
	struct object *obj;

	for (g.y = 0; g.y < c->height; g.y++) {
		for (g.x = 0; g.x < c->width; g.x++) {
			for (obj = square_object(c, g); obj; obj = obj->next) n++;
		}
	}
	return n;
}

/* Find the grid holding a torch */
static bool find_torch(struct chunk *c, struct loc *where)
{
	struct loc g;

	for (g.y = 0; g.y < c->height; g.y++) {
		for (g.x = 0; g.x < c->width; g.x++) {
			struct object *obj = square_object(c, g);

			if (obj && tval_is_light(obj)) {
				*where = g;
				return true;
			}
		}
	}
	return false;
}

/* Drops search up to distance squared 17 (object2.c:3839-3855) */
static int test_drop_radius(void *state) {
	struct chunk *c = arena(15);
	struct loc start = loc(7, 7), g, where;
	struct object *torch = new_torch(1000);
	int dx, dy;

	for (dy = -4; dy <= 4; dy++) {
		for (dx = -4; dx <= 4; dx++) {
			if (dy * dy + dx * dx <= 16) put_filler(c, loc_sum(start, loc(dx, dy)));
		}
	}
	drop_near(c, &torch, 0, start, false, false);
	require(find_torch(c, &where));
	g = loc_diff(where, start);
	eq(g.x * g.x + g.y * g.y, 17);
	ok;
}

/* One object per grid (object2.c:3893-3917) */
static int test_drop_no_stacking(void *state) {
	struct chunk *c = arena(11);
	struct loc start = loc(5, 5), g;
	int i;

	for (i = 0; i < 3; i++) {
		struct object *torch = new_torch(1000 + i);

		drop_near(c, &torch, 0, start, false, false);
	}
	eq(count_objects(c), 3);
	for (g.y = 0; g.y < c->height; g.y++) {
		for (g.x = 0; g.x < c->width; g.x++) {
			struct object *obj = square_object(c, g);

			if (obj) null(obj->next);
		}
	}
	ok;
}

/* Nothing lands under a peaceful monster (object2.c:3885-3887) */
static int test_drop_peaceful(void *state) {
	struct chunk *c = arena(11);
	struct loc start = loc(5, 5), where;
	struct object *torch = new_torch(1000);
	struct monster_race *race = lookup_monster("Orc soldier");
	bool was_peaceful;

	require(race);
	was_peaceful = rf_has(race->flags, RF_PEACEFUL);
	rf_on(race->flags, RF_PEACEFUL);
	t_add_monster(c, start, "Orc soldier");
	drop_near(c, &torch, 0, start, false, false);
	if (!was_peaceful) rf_off(race->flags, RF_PEACEFUL);
	require(find_torch(c, &where));
	eq(loc_eq(where, start), false);
	eq(distance(where, start), 1);
	ok;
}

/* Equally good grids are chosen evenly (object2.c:3920-3931) */
static int test_drop_ties(void *state) {
	struct chunk *c = arena(11);
	struct loc start = loc(5, 5);
	int counts[4] = { 0, 0, 0, 0 };
	int i, k;
	struct loc orth[4] = { { 5, 4 }, { 6, 5 }, { 5, 6 }, { 4, 5 } };

	put_filler(c, start);
	for (i = 0; i < 4000; i++) {
		struct object *torch = new_torch(1000);
		struct loc where;

		drop_near(c, &torch, 0, start, false, false);
		require(find_torch(c, &where));
		for (k = 0; k < 4; k++) {
			if (loc_eq(where, orth[k])) counts[k]++;
		}
		square_delete_object(c, where, square_object(c, where), false, false);
	}
	/* 1000 each, binomial sd about 27 */
	for (k = 0; k < 4; k++) {
		require(counts[k] > 900 && counts[k] < 1100);
	}
	ok;
}

/* No room: lost silently, unless a Silmaril (object2.c:3943-4011) */
static int test_drop_no_room(void *state) {
	struct chunk *c = arena(11);
	struct loc start = loc(5, 5), g;
	struct object *torch = new_torch(1000);
	struct object *sil;
	int before;

	for (g.y = 1; g.y < 10; g.y++) {
		for (g.x = 1; g.x < 10; g.x++) put_filler(c, g);
	}
	before = count_objects(c);
	drop_near(c, &torch, 0, start, false, false);
	eq(count_objects(c), before);
	null(torch);

	sil = object_new();
	object_prep(sil, kind_of(TV_LIGHT, "Silmaril"), 20, RANDOMISE);
	drop_near(c, &sil, 0, start, false, false);
	eq(count_objects(c), before);
	require(square_object(c, start));
	eq(tval_is_light(square_object(c, start)), true);
	ok;
}

/* The Iron Crown is never lost for want of room, whatever its Silmarils */
static int test_drop_crown(void *state) {
	struct chunk *c = arena(11);
	struct loc start = loc(5, 5), g;
	const struct artifact *art = lookup_artifact_name("of Morgoth");
	struct object *crown = object_new();
	bool found = false;

	for (g.y = 1; g.y < 10; g.y++) {
		for (g.x = 1; g.x < 10; g.x++) put_filler(c, g);
	}
	require(art);
	make_fake_artifact(crown, art);
	crown->pval = 1;
	drop_near(c, &crown, 0, start, false, false);
	for (g.y = 1; g.y < 10; g.y++) {
		for (g.x = 1; g.x < 10; g.x++) {
			struct object *obj;

			for (obj = square_object(c, g); obj; obj = obj->next)
				if (obj->artifact == art) found = true;
		}
	}
	eq(found, true);
	ok;
}

/* Opening a chest that yields nothing: 100 tries per item, then "The chest
 * is empty." and the chest is known (cmd2.c:677-718) */
static int test_chest_empty(void *state) {
	struct chunk *c = arena(11);
	struct loc start = loc(5, 5);
	struct object *chest = object_new();
	bool dummy = true;
	bool old_no_arts = OPT(player, birth_no_artifacts);
	struct poss_item never = { kind_of(TV_CROWN, "Crown")->kidx, NULL };
	struct poss_item *saved[64];
	struct drop *d;
	int i;

	object_prep(chest, kind_of(TV_CHEST, "Small wooden chest"), 1, RANDOMISE);
	chest->pval = -1;
	floor_carry(c, start, chest, &dummy);

	/* Nothing can be made: every chest theme holds only the unallocated
	 * Crown, and no special artefact can be rolled */
	OPT(player, birth_no_artifacts) = true;
	for (d = drops, i = 0; d && i < 64; d = d->next, i++) {
		saved[i] = d->poss;
		if (d->chest) d->poss = &never;
	}
	do_cmd_open_chest(start, chest);
	for (d = drops, i = 0; d && i < 64; d = d->next, i++) {
		d->poss = saved[i];
	}
	OPT(player, birth_no_artifacts) = old_no_arts;

	eq(chest->pval, 0);
	eq(object_is_known(chest), true);
	require(streq(message_str(0), "The chest is empty."));
	eq(count_objects(c), 1);
	ok;
}

const char *suite_name = "object/generation";
struct test tests[] = {
	{ "drop-types", test_drop_types },
	{ "damaged", test_damaged },
	{ "great-override", test_great_override },
	{ "ring-strength", test_ring_strength },
	{ "jewellery-values", test_jewellery_values },
	{ "mallorn", test_mallorn },
	{ "arrows", test_arrows },
	{ "skeleton", test_skeleton },
	{ "chest-traps", test_chest_traps },
	{ "artefact-count", test_artefact_count },
	{ "artefact-recount", test_artefact_recount },
	{ "drop-radius", test_drop_radius },
	{ "drop-no-stacking", test_drop_no_stacking },
	{ "drop-peaceful", test_drop_peaceful },
	{ "drop-ties", test_drop_ties },
	{ "drop-no-room", test_drop_no_room },
	{ "drop-crown", test_drop_crown },
	{ "chest-empty", test_chest_empty },
	{ NULL, NULL }
};
