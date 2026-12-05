/* object/info */
/* Object descriptions (Sil-Q obj-info.c object_info_out) */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "player.h"
#include "obj-desc.h"
#include "obj-info.h"
#include "z-textblock.h"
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


static char text[4096];

static const char *info(const struct object *obj, int mode)
{
	textblock *tb = object_info(obj, mode);

	wcstombs(text, textblock_text(tb), sizeof(text) - 1);
	text[sizeof(text) - 1] = 0;
	textblock_free(tb);
	return text;
}

/* Unknown objects: no properties, handedness still, and the closing line
 * (obj-info.c:422-454, 1006-1009) */
static int test_unknown(void *state) {
	struct object *obj = make_kind(TV_SWORD, "Greatsword");

	require(obj);
	info(obj, OINFO_NONE);
	require(strstr(text, "It requires both hands to wield it properly."));
	require(strstr(text, "This item has not been identified."));
	require(!strstr(text, "full extent"));
	object_delete(NULL, &obj);
	obj = make_kind(TV_SWORD, "Dagger");
	require(obj);
	info(obj, OINFO_NONE);
	require(!strstr(text, "thrown"));
	object_know(obj);
	info(obj, OINFO_NONE);
	require(strstr(text, "It can be thrown effectively ("));
	require(!strstr(text, "This item has not been identified."));
	object_delete(NULL, &obj);
	obj = make_kind(TV_POLEARM, "Spear");
	require(obj);
	info(obj, OINFO_NONE);
	require(strstr(text, "It does extra damage when wielded with both "
		"hands.  It counts as a type of polearm."));
	object_delete(NULL, &obj);
	ok;
}

/* Stat sentences (obj-info.c:69-160) and skills (165-207) */
static int test_stats(void *state) {
	struct object *obj = make_kind(TV_GLOVES, "Set of Gloves");

	require(obj);
	object_know(obj);
	obj->modifiers[OBJ_MOD_CON] = 1;
	obj->modifiers[OBJ_MOD_DEX] = -1;
	info(obj, OINFO_NONE);
	require(strstr(text, "It increases your constitution by 1.  It "
		"decreases your dexterity by 1."));
	memset(obj->modifiers, 0, sizeof(obj->modifiers));
	obj->modifiers[OBJ_MOD_STR] = 2;
	obj->modifiers[OBJ_MOD_DEX] = 2;
	obj->modifiers[OBJ_MOD_CON] = 2;
	obj->modifiers[OBJ_MOD_GRA] = 2;
	obj->modifiers[OBJ_MOD_TUNNEL] = 2;
	obj->modifiers[OBJ_MOD_DAMAGE_SIDES] = 2;
	obj->modifiers[OBJ_MOD_MELEE] = 2;
	info(obj, OINFO_NONE);
	require(strstr(text, "It increases all your stats by 2.  It improves "
		"your melee, tunneling, and damage sides by 2."));
	object_delete(NULL, &obj);
	ok;
}

/* Combined granted powers and penalties sentence (obj-info.c:568-641) */
static int test_dugrakh(void *state) {
	struct object *obj = make_art("'Dugrakh'", TV_POLEARM);

	require(obj);
	object_know(obj);
	info(obj, OINFO_NONE);
	require(strstr(text, "It grants you freedom of movement and the ability "
		"to see invisible creatures, but it also enrages nearby "
		"creatures."));
	require(strstr(text, "It slays raukar, men, and elves."));
	require(strstr(text, "It cannot be harmed by the elements."));
	object_delete(NULL, &obj);
	ok;
}

/* One resistance sentence (obj-info.c:355-391) */
static int test_resists(void *state) {
	struct object *obj = make_kind(TV_HELM, "Helm");

	require(obj);
	object_know(obj);
	of_on(obj->flags, OF_PROT_CONF);
	of_on(obj->flags, OF_PROT_STUN);
	of_on(obj->flags, OF_PROT_HALLU);
	obj->el_info[ELEM_FIRE].res_level = 1;
	info(obj, OINFO_NONE);
	require(strstr(text, "It provides resistance to fire, confusion, "
		"stunning, and hallucination."));
	object_delete(NULL, &obj);
	ok;
}

/* The closing line for a known item with nothing to say
 * (obj-info.c:1010-1014) */
static int test_nothing(void *state) {
	struct object *obj = make_kind(TV_HELM, "Helm");

	require(obj);
	object_know(obj);
	info(obj, OINFO_NONE);
	require(strstr(text, "This item does not seem to possess any special "
		"abilities."));
	info(obj, OINFO_TERSE);
	require(!strstr(text, "special abilities"));
	object_delete(NULL, &obj);
	ok;
}

const char *suite_name = "object/info";
struct test tests[] = {
	{ "unknown", test_unknown },
	{ "stats", test_stats },
	{ "dugrakh", test_dugrakh },
	{ "resists", test_resists },
	{ "nothing", test_nothing },
	{ NULL, NULL }
};
