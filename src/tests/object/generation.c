/* object/generation */
/* Object generation, drop types, jewellery values and chest traps
 * (Sil-Q object2.c make_object, get_obj_num_prep, a_m_aux_3; tables.c
 * chest_traps). */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "obj-chest.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "object.h"
#include "player-birth.h"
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
	require(streq(chest_trap_name(&obj), "locked"));
	obj.pval = 17;
	require(streq(chest_trap_name(&obj), "multiple traps"));
	obj.pval = 14;
	require(streq(chest_trap_name(&obj), "poison needle"));
	obj.pval = -4;
	require(streq(chest_trap_name(&obj), "unlocked"));
	obj.pval = -1;
	require(streq(chest_trap_name(&obj), "disarmed"));
	object_wipe(&obj);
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
	{ NULL, NULL }
};
