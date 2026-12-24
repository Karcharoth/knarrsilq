/**
 * \file obj-info.c
 * \brief Object description code.
 *
 * Copyright (c) 2010 Andi Sidwell
 * Copyright (c) 2004 Robert Ruehlmann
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
#include "effects.h"
#include "effects-info.h"
#include "game-world.h"
#include "init.h"
#include "monster.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-info.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-slays.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-calcs.h"
#include "project.h"
#include "tutorial.h"
#include "z-textblock.h"

/**
 * Describes the number of blows possible for given stat bonuses
 */
struct blow_info {
	int str_plus;
	int dex_plus;  
	int centiblows;
};

/**
 * ------------------------------------------------------------------------
 * List-writing utility code
 * ------------------------------------------------------------------------ */

/**
 * Output a list as "a", "a and b" or "a, b, and c".
 */
static void info_out_list(textblock *tb, const char *list[], size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		if (i != 0) {
			textblock_append(tb, ((i == 1) && (i == count - 1)) ? " " : ", ");
			if (i == count - 1)
				textblock_append(tb, "and ");
		}
		textblock_append(tb, "%s", list[i]);
	}
}

/**
 * Output a sentence of an intro and a list, if the list is not empty.
 */
static bool info_out_desc_list(textblock *tb, const char *intro,
		const char *list[], size_t count)
{
	if (!count) return false;
	textblock_append(tb, "%s", intro);
	info_out_list(tb, list, count);
	textblock_append(tb, ".  ");
	return true;
}


/**
 * ------------------------------------------------------------------------
 * Code that makes use of the data tables to describe aspects of an 
 * object's information
 * ------------------------------------------------------------------------ */
static const char *stat_words[STAT_MAX] = {
	"strength", "dexterity", "constitution", "grace"
};

/**
 * Describe stat modifications: the raised stats, then the lowered ones, one
 * sentence for each size of change.
 */
static bool describe_stats(textblock *tb, const struct object *obj)
{
	const char *descs[STAT_MAX];
	bool done[STAT_MAX] = { false, false, false, false };
	bool printed = false;
	int sign, i, j;

	for (sign = 1; sign >= -1; sign -= 2) {
		for (i = 0; i < STAT_MAX; i++) {
			int val = obj->modifiers[OBJ_MOD_MIN_STAT + i];
			int count = 0;
			bool zero = object_zero_mod(obj, OBJ_MOD_MIN_STAT + i) == sign;

			if (done[i] || ((val * sign <= 0) && !zero)) continue;

			/* Collect the stats changed by the same amount */
			for (j = i; j < STAT_MAX; j++) {
				if (obj->modifiers[OBJ_MOD_MIN_STAT + j] != val) continue;
				if (zero && (object_zero_mod(obj, OBJ_MOD_MIN_STAT + j)
						!= sign)) continue;
				descs[count++] = stat_words[j];
				done[j] = true;
			}

			if (count == STAT_MAX) {
				textblock_append(tb, "It %s all your stats",
					(val > 0 || (zero && sign > 0)) ? "increases" :
					"decreases");
			} else {
				textblock_append(tb, "It %s your ",
					(val > 0 || (zero && sign > 0)) ? "increases" :
					"decreases");
				info_out_list(tb, descs, count);
			}
			textblock_append(tb, " by %d.  ", ABS(val));
			printed = true;
		}
	}

	return printed;
}

/**
 * Describe skill, tunnelling and damage sides modifications.
 */
static bool describe_secondary(textblock *tb, const struct object *obj)
{
	static const struct {
		int mod;
		const char *name;
	} secondary[] = {
		{ OBJ_MOD_MELEE, "melee" },
		{ OBJ_MOD_ARCHERY, "archery" },
		{ OBJ_MOD_STEALTH, "stealth" },
		{ OBJ_MOD_PERCEPTION, "perception" },
		{ OBJ_MOD_WILL, "will" },
		{ OBJ_MOD_SMITHING, "smithing" },
		{ OBJ_MOD_SONG, "song" },
		{ OBJ_MOD_TUNNEL, "tunneling" },
		{ OBJ_MOD_DAMAGE_SIDES, "damage sides" },
	};
	const char *descs[N_ELEMENTS(secondary)];
	bool done[N_ELEMENTS(secondary)] = { false };
	bool printed = false;
	size_t i, j;

	for (i = 0; i < N_ELEMENTS(secondary); i++) {
		int val = obj->modifiers[secondary[i].mod];
		size_t count = 0;
		int zero = object_zero_mod(obj, secondary[i].mod);

		if (done[i] || (!val && !zero)) continue;

		/* Collect the skills changed by the same amount */
		for (j = i; j < N_ELEMENTS(secondary); j++) {
			if (obj->modifiers[secondary[j].mod] != val) continue;
			if (zero && (object_zero_mod(obj, secondary[j].mod) != zero))
				continue;
			descs[count++] = secondary[j].name;
			done[j] = true;
		}

		textblock_append(tb, "It %s your ",
			(val > 0 || zero > 0) ? "improves" : "worsens");
		info_out_list(tb, descs, count);
		textblock_append(tb, " by %d.  ", ABS(val));
		printed = true;
	}

	return printed;
}

/**
 * Describe slays.
 */
static bool describe_slays(textblock *tb, const struct object *obj)
{
	static const char *order[] = {
		"wolves", "orcs", "trolls", "spiders", "dragons", "raukar", "undead",
		"men", "elves"
	};
	const char *descs[N_ELEMENTS(order)];
	size_t i, count = 0;
	int j;

	if (!obj->slays) return false;

	for (i = 0; i < N_ELEMENTS(order); i++) {
		for (j = 1; j < z_info->slay_max; j++) {
			if (obj->slays[j] && streq(slays[j].name, order[i])) {
				descs[count++] = order[i];
				break;
			}
		}
	}

	return info_out_desc_list(tb, (obj->number == 1) ? "It slays " :
		"They slay ", descs, count);
}

/**
 * Describe brands.
 */
static bool describe_brands(textblock *tb, const struct object *obj)
{
	const char *descs[16];
	size_t count = 0;
	int i;

	if (!obj->brands) return false;

	for (i = 1; i < z_info->brand_max; i++) {
		if (obj->brands[i] && (count < N_ELEMENTS(descs)))
			descs[count++] = brands[i].name;
	}

	return info_out_desc_list(tb, (obj->number == 1) ?
		"It is branded with " : "They are branded with ", descs, count);
}

/**
 * Describe weapon attributes.
 */
static bool describe_weapon_attributes(textblock *tb,
		const struct object *obj, const bitflag flags[OF_SIZE])
{
	bool printed = false;

	if (of_has(flags, OF_SHARPNESS)) {
		if (obj->number == 1)
			textblock_append(tb, "It cuts easily through armour.  ");
		else
			textblock_append(tb, "They cut easily through armour.  ");
		printed = true;
	}
	if (of_has(flags, OF_SHARPNESS2)) {
		textblock_append(tb, "It cuts very easily through armour.  ");
		printed = true;
	}
	if (of_has(flags, OF_VAMPIRIC)) {
		textblock_append(tb, "It drains life from your enemies.  ");
		printed = true;
	}
	if (of_has(flags, OF_ACCURATE)) {
		if (tval_is_launcher(obj))
			textblock_append(tb, "It fires arrows with unerring precision "
				"(misses are rerolled).  ");
		else
			textblock_append(tb, "It is unusually well balanced (misses are "
				"rerolled).  ");
		printed = true;
	}
	if (of_has(flags, OF_CUMBERSOME)) {
		textblock_append(tb, "It is cumbersome (it does not score critical "
			"hits).  ");
		printed = true;
	}

	return printed;
}

/**
 * Describe resistances, protections included.
 */
static bool describe_resists(textblock *tb, const struct object *obj,
		const bitflag flags[OF_SIZE])
{
	const char *descs[10];
	size_t count = 0;

	if (obj->el_info[ELEM_COLD].res_level > 0) descs[count++] = "cold";
	if (obj->el_info[ELEM_FIRE].res_level > 0) descs[count++] = "fire";
	if (obj->el_info[ELEM_POIS].res_level > 0) descs[count++] = "poison";
	if (of_has(flags, OF_PROT_BLEED)) descs[count++] = "bleeding";
	if (of_has(flags, OF_PROT_FEAR)) descs[count++] = "fear";
	if (of_has(flags, OF_PROT_BLIND)) descs[count++] = "blindness";
	if (of_has(flags, OF_PROT_CONF)) descs[count++] = "confusion";
	if (of_has(flags, OF_PROT_STUN)) descs[count++] = "stunning";
	if (of_has(flags, OF_PROT_HALLU)) descs[count++] = "hallucination";

	return info_out_desc_list(tb, "It provides resistance to ", descs, count);
}

/**
 * Describe vulnerabilities.
 */
static bool describe_vulnerabilities(textblock *tb, const struct object *obj)
{
	const char *descs[3];
	size_t count = 0;

	if (obj->el_info[ELEM_COLD].res_level < 0) descs[count++] = "cold";
	if (obj->el_info[ELEM_FIRE].res_level < 0) descs[count++] = "fire";
	if (obj->el_info[ELEM_POIS].res_level < 0) descs[count++] = "poison";

	return info_out_desc_list(tb, "It makes you more vulnerable to ", descs,
		count);
}

/**
 * Describe stat sustains.
 */
static bool describe_sustains(textblock *tb, const bitflag flags[OF_SIZE])
{
	const char *descs[STAT_MAX];
	int i, count = 0;

	for (i = 0; i < STAT_MAX; i++) {
		if (of_has(flags, sustain_flag(i)))
			descs[count++] = stat_words[i];
	}

	if (count == STAT_MAX) {
		textblock_append(tb, "It sustains all your stats.  ");
		return true;
	}
	return info_out_desc_list(tb, "It sustains your ", descs, count);
}

/**
 * Describe miscellaneous powers, then granted powers, penalties and curses.
 */
static bool describe_misc_magic(textblock *tb, const struct object *obj,
		const bitflag flags[OF_SIZE], bool known)
{
	const char *good[10], *bad[8];
	char throw_desc[60];
	size_t gc = 0, bc = 0;
	bool printed = false;

	if (of_has(flags, OF_THROWING)) {
		strnfmt(throw_desc, sizeof(throw_desc),
			"can be thrown effectively (%d squares)", throwing_range(obj));
		good[gc++] = throw_desc;
	}
	if ((tval_is_light(obj) && obj->artifact) ||
			(!tval_is_light(obj) && of_has(flags, OF_LIGHT)))
		good[gc++] = "lights the dungeon around you";
	if (of_has(flags, OF_LIGHT) && tval_is_light(obj))
		good[gc++] = "burns brightly, increasing your light radius by an "
			"additional square";
	if (of_has(flags, OF_SLOW_DIGEST))
		good[gc++] = "reduces your need for food";
	if (of_has(flags, OF_RADIANCE) && tval_is_launcher(obj))
		good[gc++] = "fires shining arrows";
	if (of_has(flags, OF_RADIANCE) && (obj->tval == TV_BOOTS))
		good[gc++] = "lights your path behind you";
	if (of_has(flags, OF_REGEN))
		good[gc++] = "speeds your regeneration (which increases your hunger "
			"while active)";
	if (of_has(flags, OF_CHEAT_DEATH))
		good[gc++] = "preserves you from death once";
	if (of_has(flags, OF_STAND_FAST))
		good[gc++] = "lets you stand fast against your foes";
	if (of_has(flags, OF_AVOID_TRAPS))
		good[gc++] = "lets you step on traps without triggering them";
	if (of_has(flags, OF_MEDIC))
		good[gc++] = "increases the health you get from healing items";
	printed = info_out_desc_list(tb, "It ", good, gc);

	/* Granted powers */
	gc = 0;
	if (of_has(flags, OF_SPEED))
		good[gc++] = "great speed";
	if (of_has(flags, OF_FREE_ACT))
		good[gc++] = "freedom of movement";
	if (of_has(flags, OF_SEE_INVIS))
		good[gc++] = "the ability to see invisible creatures";

	/* Penalties */
	if (of_has(flags, OF_DANGER))
		bad[bc++] = "makes you encounter more dangerous creatures (even when "
			"not worn)";
	if (of_has(flags, OF_COWARDICE))
		bad[bc++] = "causes you to panic in combat";
	if (of_has(flags, OF_HUNGER))
		bad[bc++] = "increases your hunger";
	if (of_has(flags, OF_DARKNESS))
		bad[bc++] = "creates an unnatural darkness";
	if (of_has(flags, OF_AGGRAVATE))
		bad[bc++] = "enrages nearby creatures";
	if (of_has(flags, OF_HAUNTED))
		bad[bc++] = "draws wraiths to your level";
	if (of_has(flags, OF_TRAITOR))
		bad[bc++] = "may betray you when you need it most";
	if (object_is_cursed(obj) && known)
		bad[bc++] = "is cursed";

	if (gc) {
		textblock_append(tb, "It grants you ");
		info_out_list(tb, good, gc);
		if (!bc)
			textblock_append(tb, ".  ");
	}
	if (bc) {
		textblock_append(tb, gc ? ", but it also " : "It ");
		info_out_list(tb, bad, bc);
		textblock_append(tb, ".  ");
	}

	return printed || gc || bc;
}

/**
 * Describe immunity to the elements.
 */
static bool describe_ignores(textblock *tb, const struct object *obj)
{
	if ((obj->el_info[ELEM_ACID].flags & EL_INFO_IGNORE) &&
			(obj->el_info[ELEM_FIRE].flags & EL_INFO_IGNORE) &&
			(obj->el_info[ELEM_COLD].flags & EL_INFO_IGNORE)) {
		textblock_append(tb, "It cannot be harmed by the elements.  ");
		return true;
	}

	return false;
}

/**
 * Describe abilities granted by an object.
 */
static bool describe_abilities(textblock *tb, const struct object *obj)
{
	const char *name[8];
	int ac = 0;
	struct ability *ability;

	for (ability = obj->abilities; ability; ability = ability->next) {
		assert(ac < (int)N_ELEMENTS(name));
		name[ac++] = ability->name;
	}

	return info_out_desc_list(tb, (ac == 1) ? "It grants you the ability: " :
		"It grants you the abilities: ", name, ac);
}

/**
 * Describe how a weapon is wielded.
 */
static bool describe_handedness(textblock *tb, const struct object *obj,
		const bitflag flags[OF_SIZE])
{
	if ((obj->tval != TV_DIGGING) && (obj->tval != TV_HAFTED) &&
			(obj->tval != TV_POLEARM) && (obj->tval != TV_SWORD))
		return false;

	if (of_has(flags, OF_HAND_AND_A_HALF))
		textblock_append(tb, "It does extra damage when wielded with both "
			"hands.  ");
	else if (of_has(flags, OF_TWO_HANDED))
		textblock_append(tb, "It requires both hands to wield it properly.  ");
	else
		return false;

	return true;
}

/**
 * Describe whether an object counts as a polearm.
 */
static bool describe_polearm(textblock *tb, const bitflag flags[OF_SIZE])
{
	if (!of_has(flags, OF_POLEARM)) return false;
	textblock_append(tb, "It counts as a type of polearm.  ");
	return true;
}

/**
 * Describe attributes of bows and arrows.
 */
static bool describe_archery(textblock *tb, const struct object *obj)
{
	if (tval_is_launcher(obj)) {
		textblock_append(tb, "It can shoot arrows %d squares (with "
			"your current strength).", archery_range(obj));
		return true;
	}
	if (tval_is_ammo(obj)) {
		struct object *bow = equipped_item_by_slot_name(player, "shooting");
		if (bow) {
			if (obj->number == 1) {
				textblock_append(tb, "It can be shot %d "
					"squares (with your current strength "
					"and bow).", archery_range(bow));
			} else {
				textblock_append(tb, "They can be shot %d "
					"squares (with your current strength "
					"and bow).", archery_range(bow));
			}
		} else {
			if (obj->number == 1) {
				textblock_append(tb, "It can be shot by a bow.");
			} else {
				textblock_append(tb, "They can be shot by a bow.");
			}
		}
		return true;
	}
	
	/* Not archery related */
	return false;
}

/**
 * Print an item's flavour text.
 *
 * \param tb is the textblock to which we are adding.
 * \param obj is the object we are describing.
 * \param ego is whether we're describing an ego template (as opposed to a
 * real object)
 * \param smith is whether we're describing an object for smithing
 * \param known is whether the object counts as known
 * \return whether any text was printed
 */
static bool describe_flavor_text(textblock *tb, const struct object *obj,
								 bool ego, bool smith, bool known)
{
	bool did_desc = false;

	/* Display the known artifact or object description */
	if (obj->artifact && known && obj->artifact->text) {
		const struct artifact_pval_text *alt = obj->artifact->pval_texts;

		/* Some artefacts look different as their pval changes */
		while (alt && (alt->pval != obj->pval)) alt = alt->next;
		textblock_append(tb, "%s\n\n",
			alt ? alt->text : obj->artifact->text);
		did_desc = true;
	} else if (obj->kind->tval == TV_NOTE && in_tutorial()) {
		/*
		 * Tutorial notes don't have a static description
		 * available in obj->kind->text.  Use
		 * tutorial_expand_message() instead.
		 */
		textblock *note_tb = tutorial_expand_message(obj->pval,
			false);

		textblock_append_textblock(tb, note_tb);
		textblock_free(note_tb);
		did_desc = true;
	} else if (object_flavor_is_aware(obj) || known || ego || smith) {
		if (!ego && obj->kind->text) {
			textblock_append(tb, "%s", obj->kind->text);
			did_desc = true;
		}

		/* Display an additional ego-item description */
		if ((ego || ((obj->ego != NULL) && known)) && obj->ego->text) {
			if (did_desc) textblock_append(tb, "  ");
			textblock_append(tb, "%s\n\n", obj->ego->text);
			did_desc = true;
		} else if (did_desc) {
			textblock_append(tb, "\n\n");
		}
	}

	return did_desc;
}

/**
 * ------------------------------------------------------------------------
 * Output code
 * ------------------------------------------------------------------------ */
/**
 * Output object information
 */
static textblock *object_info_out(const struct object *obj, int mode)
{
	bitflag flags[OF_SIZE], full_flags[OF_SIZE];
	bool something = false, has_desc = false;

	bool terse = mode & OINFO_TERSE ? true : false;
	bool ego = mode & OINFO_EGO ? true : false;
	bool smith = mode & OINFO_SMITH ? true : false;
	bool known;
	textblock *tb = textblock_new();

	assert(obj);

	/* Unaware objects get simple descriptions */
	if (!obj->kind) {
		textblock_append(tb, "\n\nYou do not know what this is.\n");
		return tb;
	}
	known = object_is_known(obj) || ego || smith || (mode & OINFO_SPOIL);

	/* Properties are described only when known; how the object is
	 * wielded is always described */
	object_flags(obj, full_flags);
	if (known)
		of_copy(flags, full_flags);
	else
		of_wipe(flags);

	if (!terse) has_desc = describe_flavor_text(tb, obj, ego, smith, known);

	if (known) {
		if (describe_stats(tb, obj)) something = true;
		if (describe_secondary(tb, obj)) something = true;
		if (describe_slays(tb, obj)) something = true;
		if (describe_brands(tb, obj)) something = true;
		if (describe_weapon_attributes(tb, obj, flags)) something = true;
		if (describe_resists(tb, obj, flags)) something = true;
		if (describe_vulnerabilities(tb, obj)) something = true;
		if (describe_sustains(tb, flags)) something = true;
	}
	if (describe_misc_magic(tb, obj, flags, known)) something = true;
	if (known) {
		if (describe_ignores(tb, obj)) something = true;
		if (describe_abilities(tb, obj)) something = true;
	}
	if (describe_handedness(tb, obj, full_flags)) something = true;
	if (describe_polearm(tb, full_flags)) something = true;
	if (describe_archery(tb, obj)) something = true;
	if (something) textblock_append(tb, "\n");

	/* The closing line is only for the description screen */
	if (!terse && !smith) {
		if (!known) {
			textblock_append(tb, "\nThis item has not been identified.");
		} else if (!has_desc && !something) {
			textblock_append(tb, "\nThis item does not seem to possess any "
				"special abilities.");
		}
	}

	return tb;
}


/**
 * Provide information on an item, including how it would affect the current
 * player's state.
 *
 * returns true if anything is printed.
 */
textblock *object_info(const struct object *obj, oinfo_detail_t mode)
{
	mode |= OINFO_SUBJ;
	return object_info_out(obj, mode);
}

/**
 * Provide information on an ego-item type
 */
textblock *object_info_ego(struct ego_item *ego)
{
	struct object_kind *kind = NULL;
	struct object obj = OBJECT_NULL;
	textblock *result;

	if (ego->poss_items) {
		size_t i;

		for (i = 0; i < z_info->k_max; i++) {
			kind = &k_info[i];
			if (!kind->name)
				continue;
			if (i == ego->poss_items->kidx)
				break;
		}
	}
	if (!kind) {
		result = textblock_new();
		if (ego->poss_items) {
			textblock_append(result, "Bug: the array of kinds of "
				"objects no longer contains the first kind "
				"that can have this ego.");
		} else {
			textblock_append(result,
				"This ego does not appear on any items.");
		}
		return result;
	}

	obj.kind = kind;
	obj.tval = kind->tval;
	obj.sval = kind->sval;
	obj.ego = ego;
	ego_apply_magic(&obj, 0);


	result = object_info_out(&obj, OINFO_NONE | OINFO_EGO);
	object_wipe(&obj);
	return result;
}



/**
 * Provide information on an item suitable for writing to the character dump
 * - keep it brief.
 */
void object_info_chardump(ang_file *f, const struct object *obj, int indent,
						  int wrap)
{
	textblock *tb = object_info_out(obj, OINFO_TERSE | OINFO_SUBJ);
	textblock_to_file(tb, f, indent, wrap);
	textblock_free(tb);
}


/**
 * Provide spoiler information on an item.
 *
 * Practically, this means that we should not print anything which relies upon
 * the player's current state, since that is not suitable for spoiler material.
 */
void object_info_spoil(ang_file *f, const struct object *obj, int wrap)
{
	textblock *tb = object_info_out(obj, OINFO_SPOIL);
	textblock_to_file(tb, f, 0, wrap);
	textblock_free(tb);
}
