/* object/desc */
/* Object names (Sil-Q object1.c object_desc) */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "player.h"
#include "obj-desc.h"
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

static struct object *make_art(const char *name, int tval)
{
	struct object *obj = object_new();
	int i;

	for (i = 0; i < z_info->a_max; i++) {
		if (a_info[i].name && streq(a_info[i].name, name) &&
				a_info[i].tval == tval) {
			make_fake_artifact(obj, &a_info[i]);
			return obj;
		}
	}
	object_delete(NULL, &obj);
	return NULL;
}

/* Known artefacts take "The" and are never pluralised; unknown ones are
 * named like ordinary objects (object1.c:809-853, 869-882) */
static int test_artefact_prefix(void *state) {
	struct object *obj = make_art("'Thorn'", TV_SWORD);
	char buf[200];

	require(obj);
	obj->notice &= ~(OBJ_NOTICE_KNOWN);
	obj->number = 0;
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_BASE, player);
	require(streq(buf, "no more Daggers"));
	obj->number = 1;
	object_know(obj);
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_BASE, player);
	require(streq(buf, "The Dagger 'Thorn'"));
	object_delete(NULL, &obj);
	ok;
}

/* Melian's ring is "The Ring of Melian"; Barahir's keeps its kind name
 * (Sil-Q object.txt N:1, N:2, N:3, N:7) */
static int test_jewellery_names(void *state) {
	struct object *obj = make_art("of Melian", TV_RING);
	char buf[200];

	require(obj);
	object_flavor_aware(player, obj);
	object_know(obj);
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_BASE, player);
	require(streq(buf, "The Ring of Melian"));
	object_delete(NULL, &obj);
	obj = make_art("of Tinfang Gelion", TV_AMULET);
	require(obj);
	object_flavor_aware(player, obj);
	object_know(obj);
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_BASE, player);
	require(streq(buf, "The Amulet of Tinfang Gelion"));
	object_delete(NULL, &obj);
	obj = make_art("of Barahir", TV_RING);
	require(obj);
	object_flavor_aware(player, obj);
	object_know(obj);
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_BASE, player);
	require(streq(buf, "The Serpentine Ring of Barahir"));
	object_delete(NULL, &obj);
	ok;
}

/* Staffs are "Staffs" (object1.c:712-722) */
static int test_staffs(void *state) {
	struct object *obj = make_kind(TV_STAFF, "Light");
	char buf[200];

	require(obj);
	object_flavor_aware(player, obj);
	obj->number = 2;
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_BASE, player);
	require(strstr(buf, "Staffs of Light"));
	object_delete(NULL, &obj);
	ok;
}

/* Spoiler names have no flavour and count as known (object1.c:607-616) */
static int test_spoil(void *state) {
	struct object *obj = make_kind(TV_RING, "Strength");
	char buf[200];

	require(obj);
	obj->modifiers[OBJ_MOD_STR] = 2;
	object_desc(buf, sizeof(buf), obj,
		ODESC_PREFIX | ODESC_FULL | ODESC_SPOIL, player);
	require(streq(buf, "a Ring of Strength <+2>"));
	object_delete(NULL, &obj);
	ok;
}

/* Chest tails: only when known, never on presents (object1.c:953-1032) */
static int test_chest_tails(void *state) {
	struct object *obj = make_kind(TV_CHEST, "Small wooden chest");
	char buf[200];

	require(obj);
	obj->pval = 0;
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_FULL, player);
	require(streq(buf, "a Small wooden chest"));
	object_know(obj);
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_FULL, player);
	require(streq(buf, "a Small wooden chest (empty)"));
	obj->pval = 2;
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_FULL, player);
	require(streq(buf, "a Small wooden chest (Gas Trap)"));
	obj->pval = 4;
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_FULL, player);
	require(streq(buf, "a Small wooden chest (Locked)"));
	object_delete(NULL, &obj);
	obj = make_kind(TV_CHEST, "Finely wrapped present");
	require(obj);
	object_know(obj);
	obj->pval = 2;
	object_desc(buf, sizeof(buf), obj, ODESC_PREFIX | ODESC_FULL, player);
	require(streq(buf, "a Finely wrapped present"));
	object_desc(buf, sizeof(buf), obj,
		ODESC_PREFIX | ODESC_FULL | ODESC_CAPITAL, player);
	require(streq(buf, "A Finely wrapped present"));
	object_delete(NULL, &obj);
	ok;
}

/* One pval in the name (object1.c:1182-1201) */
static int test_pval(void *state) {
	struct object *obj = make_kind(TV_GLOVES, "Set of Gloves");
	char buf[200];

	require(obj);
	object_know(obj);
	/* Ironfists: CON | NEG_DEX, pval 1 */
	obj->modifiers[OBJ_MOD_CON] = 1;
	obj->modifiers[OBJ_MOD_DEX] = -1;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(strstr(buf, " <+1>"));
	require(!strstr(buf, "-1"));
	/* Agarlhang: pval -2, WILL | PERCEPTION | NEG_CON */
	memset(obj->modifiers, 0, sizeof(obj->modifiers));
	obj->modifiers[OBJ_MOD_WILL] = -2;
	obj->modifiers[OBJ_MOD_PERCEPTION] = -2;
	obj->modifiers[OBJ_MOD_CON] = 2;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(strstr(buf, " <-2>"));
	require(!strstr(buf, "+2"));
	/* of Utumno: CON | NEG_GRA, pval 2 */
	memset(obj->modifiers, 0, sizeof(obj->modifiers));
	obj->modifiers[OBJ_MOD_CON] = 2;
	obj->modifiers[OBJ_MOD_GRA] = -2;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(strstr(buf, " <+2>"));
	require(!strstr(buf, "-2"));
	object_delete(NULL, &obj);
	ok;
}

/* At most one game inscription; none for average (object1.c:1214-1306) */
static int test_inscriptions(void *state) {
	struct object *obj = make_kind(TV_SWORD, "Dagger");
	char buf[200];

	require(obj);
	obj->pseudo = OBJ_PSEUDO_AVERAGE;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(!strchr(buf, '{'));
	obj->pseudo = OBJ_PSEUDO_SPECIAL;
	obj->note = quark_add("x");
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(strstr(buf, " {x, special}"));
	obj->pseudo = OBJ_PSEUDO_NONE;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(strstr(buf, " {x}"));
	/* Mode 2 (the smithing preview) stops before inscriptions
	 * (object1.c:1211-1213) */
	object_desc(buf, sizeof(buf), obj,
		ODESC_BASE | ODESC_EXTRA | ODESC_NOINSCRIP, player);
	require(!strchr(buf, '{'));
	object_delete(NULL, &obj);
	ok;
}

/* "{empty}" only once a staff is found empty, while not known
 * (object1.c:1246-1250) */
static int test_empty(void *state) {
	struct object *obj = make_kind(TV_STAFF, "Light");
	char buf[200];

	require(obj);
	obj->pval = 0;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(!strstr(buf, "empty"));
	obj->notice |= OBJ_NOTICE_EMPTY;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(strstr(buf, "{empty}"));
	object_know(obj);
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_EXTRA, player);
	require(!strstr(buf, "empty"));
	object_delete(NULL, &obj);
	ok;
}

/* Light turns come after the evasion and only with the details
 * (object1.c:1038-1180) */
static int test_light_turns(void *state) {
	struct object *obj = make_kind(TV_LIGHT, "Brass Lantern");
	char buf[200];

	require(obj);
	object_know(obj);
	obj->timeout = 100;
	obj->evn = 1;
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_COMBAT, player);
	require(!strstr(buf, "turns"));
	object_desc(buf, sizeof(buf), obj, ODESC_BASE | ODESC_FULL, player);
	require(strstr(buf, " [+1] (100 turns)"));
	object_delete(NULL, &obj);
	ok;
}

const char *suite_name = "object/desc";
struct test tests[] = {
	{ "artefact-prefix", test_artefact_prefix },
	{ "jewellery-names", test_jewellery_names },
	{ "staffs", test_staffs },
	{ "spoil", test_spoil },
	{ "chest-tails", test_chest_tails },
	{ "pval", test_pval },
	{ "inscriptions", test_inscriptions },
	{ "empty", test_empty },
	{ "light-turns", test_light_turns },
	{ NULL, NULL }
};
