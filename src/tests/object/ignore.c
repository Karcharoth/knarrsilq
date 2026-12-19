/* object/ignore */
/* Squelching and autoinscription (Sil-Q squelch.c) */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "player.h"
#include "obj-desc.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "object.h"
#include "player-birth.h"
#include "z-quark.h"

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
	return 0;
}

int teardown_tests(void *state) {
	cleanup_angband();
	return 0;
}

static struct object *make_kind(int tval, const char *name)
{
	struct object_kind *kind = lookup_kind(tval, lookup_sval(tval, name));
	struct object *obj;

	if (!kind) return NULL;
	obj = object_new();
	object_prep(obj, kind, 0, MINIMISE);
	obj->number = 1;
	return obj;
}

/* Quality squelching at identification: average items at "average" and
 * "good", specials only at "non-artifact", artifacts and inscribed items
 * fail (squelch.c:1515-1636 with dungeon.c value_check_aux1) */
static int test_quality(void *state) {
	struct object *obj = make_kind(TV_SWORD, "Dagger");
	int type;

	require(obj);
	object_know(obj);
	obj->att = 2;
	type = ignore_type_of(obj);
	require(type != ITYPE_MAX);
	ignore_level[type] = IGNORE_NONE;
	eq(object_squelch_on_identify(obj), SQUELCH_NO);
	ignore_level[type] = IGNORE_BAD;
	eq(object_squelch_on_identify(obj), SQUELCH_NO);
	ignore_level[type] = IGNORE_AVERAGE;
	eq(object_squelch_on_identify(obj), SQUELCH_YES);
	ignore_level[type] = IGNORE_GOOD;
	eq(object_squelch_on_identify(obj), SQUELCH_YES);
	obj->note = quark_add("x");
	eq(object_squelch_on_identify(obj), SQUELCH_FAILED);
	obj->note = 0;
	obj->ego = &e_info[1];
	eq(object_squelch_on_identify(obj), SQUELCH_NO);
	ignore_level[type] = IGNORE_ALL;
	eq(object_squelch_on_identify(obj), SQUELCH_YES);
	ignore_level[type] = IGNORE_NONE;
	ego_ignore_toggle(obj->ego->eidx, type);
	eq(object_squelch_on_identify(obj), SQUELCH_YES);
	ego_ignore_toggle(obj->ego->eidx, type);
	obj->ego = NULL;
	object_delete(NULL, &obj);
	ok;
}

/* All kinds of bow are in the bow group: the groups go by tval
 * (squelch.c:102-110, 1539-1546) */
static int test_groups(void *state) {
	const char *bows[] = { "Shortbow", "Longbow", "Dragon-horn Bow" };
	size_t i;

	for (i = 0; i < N_ELEMENTS(bows); i++) {
		struct object *obj = make_kind(TV_BOW, bows[i]);

		require(obj);
		object_know(obj);
		eq(ignore_type_of(obj), ITYPE_BOW);
		ignore_level[ITYPE_BOW] = IGNORE_AVERAGE;
		eq(object_squelch_on_identify(obj), SQUELCH_YES);
		ignore_level[ITYPE_BOW] = IGNORE_NONE;
		object_delete(NULL, &obj);
	}
	ok;
}

/* Every special item type can be chosen, for each kind it occurs on, under
 * the group which that kind belongs to */
static int test_special_groups(void *state) {
	int i, n = 0;

	for (i = 0; i < z_info->e_max; i++) {
		struct ego_item *ego = &e_info[i];
		struct poss_item *poss;

		if (!ego->name) continue;
		for (poss = ego->poss_items; poss; poss = poss->next) {
			struct object_kind *kind = &k_info[poss->kidx];
			struct object *obj = object_new();
			ignore_type_t type;

			object_prep(obj, kind, 0, MINIMISE);
			type = ignore_type_of(obj);
			require(type != ITYPE_MAX);
			require(ego_has_ignore_type(ego, type));
			if (kind->tval == TV_BOW) n++;
			object_delete(NULL, &obj);
		}
	}
	require(n > 0);
	ok;
}

/* Chests are a quality group (squelch.c:108) */
static int test_chest(void *state) {
	struct object *obj = make_kind(TV_CHEST, "Small wooden chest");
	int type;

	require(obj);
	object_know(obj);
	type = ignore_type_of(obj);
	require(type == ITYPE_CHEST);
	ignore_level[type] = IGNORE_ALL;
	eq(object_squelch_on_identify(obj), SQUELCH_YES);
	ignore_level[type] = IGNORE_NONE;
	object_delete(NULL, &obj);
	ok;
}

/* Kind squelching counts only for aware kinds, never for artifacts, and
 * whatever the inscription (squelch.c:1729-1757) */
static int test_kind(void *state) {
	struct object *obj = make_kind(TV_POTION, "Healing");

	require(obj);
	obj->kind->ignore = IGNORE_IF_UNAWARE;
	obj->kind->aware = false;
	eq(object_is_ignored(obj), false);
	obj->kind->aware = true;
	obj->note = quark_add("!k");
	eq(object_is_ignored(obj), true);
	obj->kind->ignore = 0;
	eq(object_is_ignored(obj), false);
	object_delete(NULL, &obj);
	ok;
}

/* Autoinscriptions replace other inscriptions, silently, also on the floor;
 * the pack sweep leaves the equipment alone (squelch.c:1775-1795,
 * 1911-1923) */
static int test_autoinscribe(void *state) {
	struct object *obj = make_kind(TV_POTION, "Healing");
	struct object *ring = make_kind(TV_RING, "Strength");
	struct object *worn = make_kind(TV_RING, "Strength");

	require(obj && ring && worn);
	obj->kind->aware = false;
	obj->note = quark_add("mine");
	add_autoinscription(obj->kind->kidx, "x", false);
	eq(apply_autoinscription(player, obj), 1);
	require(streq(quark_str(obj->note), "x"));
	eq(apply_autoinscription(player, obj), 0);
	obliterate_autoinscription(player, obj->kind, false);
	require(!get_autoinscription(obj->kind, false));
	object_delete(NULL, &obj);

	ring->kind->aware = false;
	inven_carry(player, ring, false, false);
	inven_carry(player, worn, false, false);
	player->body.slots[slot_by_name(player, "right hand")].obj = worn;
	add_autoinscription(ring->kind->kidx, "y", false);
	autoinscribe_pack(player);
	require(ring->note && streq(quark_str(ring->note), "y"));
	require(!worn->note);
	ok;
}

const char *suite_name = "object/ignore";
struct test tests[] = {
	{ "quality", test_quality },
	{ "groups", test_groups },
	{ "special groups", test_special_groups },
	{ "chest", test_chest },
	{ "kind", test_kind },
	{ "autoinscribe", test_autoinscribe },
	{ NULL, NULL }
};
