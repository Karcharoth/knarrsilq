/**
 * \file obj-ignore.c
 * \brief Item ignoring
 *
 * Copyright (c) 2007 David T. Blackston, Iain McFall, DarkGod, Jeff Greene,
 * David Vestal, Pete Mack, Andi Sidwell.
 *
 * This work is free software; you can redistribute it and/or modify it
 * under the terms of either:
 *
 * a) the GNU General Public License as published by the Free Software
 *    Foundation, version 2, or
 *
 * b) the "Angband licence":
 *    This software may be copied and distributed for educational, research,
 *    and not for profit purposes provided that this copyright and statement
 *    are included in all such copies.  Other copyrights may also apply.
 */
#include "angband.h"
#include "cmds.h"
#include "init.h"
#include "obj-desc.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "object.h"
#include "player-calcs.h"


typedef struct
{
	ignore_type_t ignore_type;
	int tval;
	const char *identifier;
} quality_ignore_struct;

/**
 * Any entry here with an identifier should appear above the entry with the
 * same tval and no identifier
 */
static quality_ignore_struct quality_mapping[] =
{
	{ ITYPE_SHARP,					TV_SWORD,		"" },
	{ ITYPE_SHARP,					TV_POLEARM,		"" },
	{ ITYPE_BLUNT,					TV_HAFTED,		"" },
	{ ITYPE_BOW,					TV_BOW,			"Bow" },
	{ ITYPE_ARROW,					TV_ARROW,		"" },
	{ ITYPE_ROBE,					TV_SOFT_ARMOR,	"Robe" },
	{ ITYPE_BODY_ARMOR,				TV_MAIL,		"" },
	{ ITYPE_BODY_ARMOR,				TV_SOFT_ARMOR,	"" },
	{ ITYPE_CLOAK,					TV_CLOAK,		"" },
	{ ITYPE_SHIELD,					TV_SHIELD,		"" },
	{ ITYPE_HEADGEAR,				TV_HELM,		"" },
	{ ITYPE_HEADGEAR,				TV_CROWN,		"" },
	{ ITYPE_HANDGEAR,				TV_GLOVES,		"" },
	{ ITYPE_FEET,					TV_BOOTS,		"" },
	{ ITYPE_DIGGER,					TV_DIGGING,		"" },
	{ ITYPE_RING,					TV_RING,		"" },
	{ ITYPE_AMULET,					TV_AMULET,		"" },
	{ ITYPE_LIGHT, 					TV_LIGHT, 		"" },
	{ ITYPE_CHEST,					TV_CHEST,		"" },
};



quality_name_struct quality_choices[] =
{
	#define ITYPE(a, b) { ITYPE_##a, b },
	#include "list-ignore-types.h"
	#undef ITYPE
};

/**
 * The names for the various kinds of quality
 */
quality_name_struct quality_values[IGNORE_MAX] =
{
	{ IGNORE_NONE,				"no ignore" },
	{ IGNORE_BAD,				"cursed (has no effect)" },
	{ IGNORE_AVERAGE,			"average" },
	{ IGNORE_GOOD,				"good (same as average)" },
	{ IGNORE_ALL,				"non-artifact" },
};

uint8_t ignore_level[ITYPE_MAX];
const size_t ignore_size = ITYPE_MAX;
bool **ego_ignore_types;
/* Hackish - ego_ignore_types should be initialised with arrays */
static int num_ego_types;


/**
 * Initialise the ignore package 
 */
static void init_ignore(void)
{
	int i;

	num_ego_types = z_info->e_max;
	ego_ignore_types = mem_zalloc(z_info->e_max * sizeof(bool*));
	for (i = 0; i < z_info->e_max; i++)
		ego_ignore_types[i] = mem_zalloc(ITYPE_MAX * sizeof(bool));
}


/**
 * Clean up the ignore package
 */
static void cleanup_ignore(void)
{
	int i;
	for (i = 0; i < num_ego_types; i++)
		mem_free(ego_ignore_types[i]);
	mem_free(ego_ignore_types);
}


/**
 * Reset the player's ignore choices for a new game.
 */
void ignore_birth_init(void)
{
	int i, j;

	/* Reset ignore bits */
	for (i = 0; i < z_info->k_max; i++) {
		k_info[i].ignore = false;
		k_info[i].pickup = KIND_PICKUP_NORMAL;
	}

	/* Clear the ignore bytes */
	for (i = ITYPE_NONE; i < ITYPE_MAX; i++)
		ignore_level[i] = IGNORE_NONE;

	/* Clear ego ignore */
	for (i = 0; i < z_info->e_max; i++)
		for (j = ITYPE_NONE; j < ITYPE_MAX; j++)
			ego_ignore_types[i][j] = 0;

	/* Opened chests are kept */
	OPT(player, squelch_opened_chests) = false;
}



/**
 * ------------------------------------------------------------------------
 * Autoinscription stuff
 * ------------------------------------------------------------------------ */


/**
 * Return an object kind autoinscription
 */
const char *get_autoinscription(struct object_kind *kind, bool aware)
{
	if (!kind)
		return NULL;
	else if (aware)
		return quark_str(kind->note_aware);
	else 
		return quark_str(kind->note_unaware);
}

/**
 * Put an autoinscription on an object, replacing any other inscription
 */
int apply_autoinscription(struct player *p, struct object *obj)
{
	const char *note = obj ? get_autoinscription(obj->kind, obj->kind->aware)
		: NULL;
	const char *existing = obj ? quark_str(obj->note) : NULL;

	/* No note - don't inscribe */
	if (!note)
		return 0;

	/* Don't re-inscribe if it's already inscribed */
	if (existing && streq(note, existing))
		return 0;

	obj->note = note[0] ? quark_add(note) : 0;

	return 1;
}


/**
 * Deregister an object kind autoinscription
 */
int remove_autoinscription(int16_t kind)
{
	struct object_kind *k = objkind_byid(kind);
	if (!k)
		return 0;

	/* Unaware */
	if (!k->aware) {
		if (!k->note_unaware) {
			return 0;
		} else {
			k->note_unaware = 0;
			return 1;
		}
	}

	/* Aware */
	if (!k->note_aware)
		return 0;

	k->note_aware = 0;
	return 1;
}


/**
 * Register an object kind autoinscription
 */
int add_autoinscription(int16_t kind, const char *inscription, bool aware)
{
	struct object_kind *k = objkind_byid(kind);
	if (!k)
		return 0;
	if (!inscription)
		return remove_autoinscription(kind);
	if (aware)
		k->note_aware = quark_add(inscription);
	else
		k->note_unaware = quark_add(inscription);
	return 1;
}


/**
 * Remove an object kind's autoinscription for the given awareness, both from
 * the kind and from every object of the kind inscribed with it
 */
void obliterate_autoinscription(struct player *p, struct object_kind *kind,
		bool aware)
{
	const char *note = get_autoinscription(kind, aware);
	struct object *obj;
	int i;

	if (!note)
		return;

	/* Objects in the dungeon */
	for (i = 1; cave && (i < cave->obj_max); i++) {
		obj = cave->objects[i];
		if (obj && (obj->kind == kind) && obj->note &&
				streq(note, quark_str(obj->note)))
			obj->note = 0;
	}

	/* Objects in the pack */
	for (obj = p->gear; obj; obj = obj->next) {
		if (object_is_equipped(p->body, obj) || object_is_in_quiver(p, obj))
			continue;
		if ((obj->kind == kind) && obj->note &&
				streq(note, quark_str(obj->note)))
			obj->note = 0;
	}

	if (aware)
		kind->note_aware = 0;
	else
		kind->note_unaware = 0;
}


/**
 * Put an autoinscription on all objects on the floor beneath the player
 */
void autoinscribe_ground(struct player *p)
{
	struct object *obj;

	/* Autoinscribe each object in the pile */
	for (obj = square_object(cave, p->grid); obj; obj = obj->next)
		apply_autoinscription(p, obj);
}

/**
 * Put an autoinscription on all objects in the dungeon
 */
void autoinscribe_dungeon(struct player *p)
{
	int i;

	for (i = 1; cave && (i < cave->obj_max); i++) {
		if (cave->objects[i])
			apply_autoinscription(p, cave->objects[i]);
	}
}

/**
 * Put an autoinscription on all the objects in the player's pack, leaving
 * the equipment and quiver alone
 */
void autoinscribe_pack(struct player *p)
{
	struct object *obj;

	/* Autoinscribe each object in the inventory */
	for (obj = p->gear; obj; obj = obj->next) {
		if (object_is_equipped(p->body, obj) || object_is_in_quiver(p, obj))
			continue;
		apply_autoinscription(p, obj);
	}
}

/**
 * ------------------------------------------------------------------------
 * Ignore code
 * ------------------------------------------------------------------------ */


/**
 * Ignore the flavor of an object
 */
void object_ignore_flavor_of(const struct object *obj)
{
	if (object_flavor_is_aware(obj))
		obj->kind->ignore |= IGNORE_IF_AWARE;
	else
		obj->kind->ignore |= IGNORE_IF_UNAWARE;
}


/**
 * Find the ignore type of the object, or ITYPE_MAX if none
 */
ignore_type_t ignore_type_of(const struct object *obj)
{
	size_t i;

	/* Find the appropriate ignore group */
	for (i = 0; i < N_ELEMENTS(quality_mapping); i++) {
		if (quality_mapping[i].tval == obj->tval) {
			/* If there's an identifier, it must match */
			if (quality_mapping[i].identifier[0]) {
				if (!strstr(obj->kind->name, quality_mapping[i].identifier))
					continue;
			}
			/* Otherwise we're fine */
			return quality_mapping[i].ignore_type;
		}
	}

	return ITYPE_MAX;
}

/**
 * Find whether an ignore type is valid for a given ego item
 */
bool ego_has_ignore_type(struct ego_item *ego, ignore_type_t itype)
{
	struct poss_item *poss;

	/* Go through all the possible items */
	for (poss = ego->poss_items; poss; poss = poss->next) {
		size_t i;
		struct object_kind *kind = &k_info[poss->kidx];

		/* Check the appropriate ignore group */
		for (i = 0; i < N_ELEMENTS(quality_mapping); i++)
			if ((quality_mapping[i].tval == kind->tval) &&
				(quality_mapping[i].ignore_type == itype) &&
				strstr(kind->name, quality_mapping[i].identifier))
				return true;
	}

	return false;
}


/**
 * Determine the ignore level of an object
 *
 * An identified object is "average" unless it is a special item or an
 * artifact; unknown objects get the maximum value.
 */
uint8_t ignore_level_of(const struct object *obj)
{
	if (!object_is_known(obj) || obj->artifact)
		return IGNORE_MAX;
	if (obj->ego)
		return IGNORE_ALL;
	return IGNORE_AVERAGE;
}

/**
 * Remove any ignoring of a particular flavor
 */
void kind_ignore_clear(struct object_kind *kind)
{
	kind->ignore = 0;
	player->upkeep->notice |= PN_IGNORE;
}

void ego_ignore(struct object *obj)
{
	assert(obj->ego);
	ego_ignore_types[obj->ego->eidx][ignore_type_of(obj)] = true;
	player->upkeep->notice |= PN_IGNORE;
}

void ego_ignore_clear(struct object *obj)
{
	assert(obj->ego);
	ego_ignore_types[obj->ego->eidx][ignore_type_of(obj)] = false;
	player->upkeep->notice |= PN_IGNORE;
}

void ego_ignore_toggle(int e_idx, int itype)
{
	ego_ignore_types[e_idx][itype] = !ego_ignore_types[e_idx][itype];
	player->upkeep->notice |= PN_IGNORE;
}

bool ego_is_ignored(int e_idx, int itype)
{
	return ego_ignore_types[e_idx][itype];
}

bool kind_is_ignored_aware(const struct object_kind *kind)
{
	return (kind->ignore & IGNORE_IF_AWARE) ? true : false;
}

bool kind_is_ignored_unaware(const struct object_kind *kind)
{
	return (kind->ignore & IGNORE_IF_UNAWARE) ? true : false;
}

void kind_ignore_when_aware(struct object_kind *kind)
{
	kind->ignore |= IGNORE_IF_AWARE;
	player->upkeep->notice |= PN_IGNORE;
}

void kind_ignore_when_unaware(struct object_kind *kind)
{
	kind->ignore |= IGNORE_IF_UNAWARE;
	player->upkeep->notice |= PN_IGNORE;
}


/**
 * Determines if an object is ignored: its kind is ignored and known.
 * Artifacts are never ignored.
 */
bool object_is_ignored(const struct object *obj)
{
	if (obj->artifact || !object_flavor_is_aware(obj))
		return false;

	return obj->kind->ignore ? true : false;
}

/**
 * Determines whether the identify effect squelches an object, by its special
 * type or by the quality setting of its ignore type.  Squelching fails on an
 * artifact or an inscribed object.
 */
enum squelch_result object_squelch_on_identify(const struct object *obj)
{
	uint8_t type = ignore_type_of(obj);
	uint8_t level;

	if (type == ITYPE_MAX)
		return SQUELCH_NO;

	/* Ignored special items */
	if (obj->ego && ego_is_ignored(obj->ego->eidx, type))
		return obj->note ? SQUELCH_FAILED : SQUELCH_YES;

	/* Quality */
	level = ignore_level[type];
	if (level == IGNORE_NONE)
		return SQUELCH_NO;
	if ((level != IGNORE_ALL) && (ignore_level_of(obj) > level))
		return SQUELCH_NO;

	return (obj->artifact || obj->note) ? SQUELCH_FAILED : SQUELCH_YES;
}

/**
 * Determines if an object is eligible for ignoring.
 */
bool ignore_item_ok(const struct player *p, const struct object *obj)
{
	return object_is_ignored(obj);
}

/**
 * Determines if the known version of an object is eligible for ignoring.
 *
 * This function should only be called on known version of items which have a
 * (real or imaginary) listed base item in the current level
 */
bool ignore_known_item_ok(const struct player *p, const struct object *obj)
{
	struct object *base_obj = cave->objects[obj->oidx];

	/* Get the real object and check its ignore properties */
	assert(base_obj);
	return object_is_ignored(base_obj);
}

/**
 * Return the name of an ignore type.
 */
const char *ignore_name_for_type(ignore_type_t type)
{
	size_t i;

	for (i = ITYPE_NONE + 1; i < ITYPE_MAX; i++) {
		if (quality_choices[i].enum_val == type)
			return quality_choices[i].name;
	}

	return "unknown";
}

struct init_module ignore_module = {
	.name = "ignore",
	.init = init_ignore,
	.cleanup = cleanup_ignore
};
