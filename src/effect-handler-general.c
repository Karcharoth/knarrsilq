/**
 * \file effect-handler-general.c
 * \brief Handler functions for general effects
 *
 * Copyright (c) 2007 Andi Sidwell
 * Copyright (c) 2016 Ben Semmler, Nick McConnell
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

#include "cave.h"
#include "combat.h"
#include "effect-handler.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-calcs.h"
#include "mon-desc.h"
#include "mon-lore.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-predicate.h"
#include "mon-spell.h"
#include "mon-summon.h"
#include "mon-util.h"
#include "obj-chest.h"
#include "obj-desc.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-slays.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-calcs.h"
#include "player-history.h"
#include "player-quest.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"
#include "songs.h"
#include "source.h"
#include "target.h"
#include "trap.h"


/**
 * Set value for a chain of effects
 */
static int set_value = 0;

int effect_calculate_value(effect_handler_context_t *context)
{
	int final = 0;

	if (set_value) {
		return set_value;
	}

	if (context->value.base != 0 ||
		(context->value.dice > 0 && context->value.sides > 0)) {
		final = context->value.base +
			damroll(context->value.dice, context->value.sides);
	}

	return final;
}

/**
 * Stat adjectives
 */
static const char *desc_stat(int stat, bool positive)
{
	struct obj_property *prop = lookup_obj_property(OBJ_PROPERTY_STAT, stat);
	if (positive) {
		return prop->adjective;
	}
	return prop->neg_adj;
}

/**
 * Attempt to close a single square of chasm.
 *
 * Marks grids to be closed with the SQUARE_TEMP flag..
 */
static bool close_chasm(struct loc grid, int power)
{
    int adj_chasms = 0;
    int y, x;
    bool effect = false;

    for (y = grid.y - 1; y <= grid.y + 1; y++) {
        for (x = grid.x - 1; x <= grid.x + 1; x++) {
			struct loc adj = loc(x, y);
            if (!loc_eq(adj, grid) && square_in_bounds(cave, adj) &&
				square_ischasm(cave, adj)) {
				adj_chasms++;
			}
		}
    }

    /* Cannot close chasms that are completely surrounded */
    if (adj_chasms < 8) {
        if (skill_check(source_player(), power, 20 + adj_chasms,
						source_none()) > 0) {
            sqinfo_on(square(cave, grid)->info, SQUARE_TEMP);
            effect = true;
        }
    }

    return effect;
}

/**
 * Close all marked chasms
 */
static void close_marked_chasms(void)
{
	struct loc grid;

	/* Search the whole map */
	for (grid.y = 0; grid.y < cave->height; grid.y++) {
		for (grid.x = 0; grid.x < cave->width; grid.x++) {
			/* Find all the marked chasms */
			if (square_ischasm(cave, grid) &&
					sqinfo_has(square(cave, grid)->info, SQUARE_TEMP)) {
				/* Unmark and add floor */
				sqinfo_off(square(cave, grid)->info, SQUARE_TEMP);
				square_set_feat(cave, grid, FEAT_FLOOR);
				square_light_spot(cave, grid);
			}
		}
	}
}

/**
 * Selects items that have at least one unknown rune.
 */
static bool item_tester_unknown(const struct object *obj)
{
    return object_is_known(obj) ? false : true;
}

/**
 * ------------------------------------------------------------------------
 * Effect handlers
 * ------------------------------------------------------------------------ */
/**
 * Feed the player, or set their satiety level.
 */
bool effect_handler_NOURISH(effect_handler_context_t *context)
{
	const char *old_grade = player_get_timed_grade(player, TMD_FOOD);
	int amount = effect_calculate_value(context);
	if (context->subtype == 0) {
		/* Increase food level by amount */
		player_inc_timed(player, TMD_FOOD, MAX(amount, 0), false,
			context->origin.what != SRC_PLAYER || !context->aware,
			false);
	} else if (context->subtype == 1) {
		/* Decrease food level by amount */
		player_dec_timed(player, TMD_FOOD, MAX(amount, 0), false,
			context->origin.what != SRC_PLAYER || !context->aware);
	} else {
		return false;
	}
	/*
	 * If the effect's other parameter is 1, only identify if the timed
	 * grade changed; if it is 2, never identify.  Otherwise, always
	 * identify.
	 */
	if (context->other == 2) {
		;
	} else if (context->other) {
		if (old_grade != player_get_timed_grade(player, TMD_FOOD)) {
			context->ident = true;
		}
	} else {
		context->ident = true;
	}
	return true;
}

/**
 * Cure a player status condition.
 */
bool effect_handler_CURE(effect_handler_context_t *context)
{
	int type = context->subtype;
	if (player->timed[type]) {
		context->ident = true;
	}
	(void) player_clear_timed(player, type, true,
		context->origin.what != SRC_PLAYER || !context->aware);
	return true;
}

/**
 * Check a player's saving throw against a timed effect from an item they ate
 * or drank; on a save, print the effect's message for it and notice it.
 * Returns true if the effect is to go ahead.
 */
static bool item_timed_check(effect_handler_context_t *context)
{
	if (player_inc_check(player, context->subtype, false)) return true;
	if (timed_effects[context->subtype].on_item_save) {
		msg("%s", timed_effects[context->subtype].on_item_save);
	}
	context->ident = true;
	return false;
}

/**
 * Set a (positive or negative) player status condition.
 */
bool effect_handler_TIMED_SET(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);
	const char *old_grade = player_get_timed_grade(player, context->subtype);

	/* If other is set, the player gets a saving throw */
	if (context->other && !item_timed_check(context)) return true;
	(void) player_set_timed(player, context->subtype, MAX(amount, 0), true,
		context->origin.what != SRC_PLAYER || !context->aware);
	if (old_grade != player_get_timed_grade(player, context->subtype)) {
		context->ident = true;
	}
	return true;
}

/**
 * Extend a (positive or negative) player status condition.
 */
bool effect_handler_TIMED_INC(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);
	const char *old_grade = player_get_timed_grade(player, context->subtype);

	/* If other is set, the effect does nothing to an affected player */
	if ((context->other == 1) && player->timed[context->subtype]) {
		return true;
	}
	if (context->origin.what == SRC_PLAYER) {
		/* Items: a save is noticed, and so is a change of grade */
		if (!item_timed_check(context)) return true;
		player_inc_timed(player, context->subtype, MAX(amount, 0), true,
			!context->aware, false);
		if (old_grade != player_get_timed_grade(player,
				context->subtype)) {
			context->ident = true;
		}
	} else if (context->origin.what == SRC_TRAP &&
			context->origin.which.trap->kind->msg_resist) {
		/* Traps may say when they are resisted */
		if (player_inc_check_nocaster(player, context->subtype)) {
			player_inc_timed(player, context->subtype, MAX(amount, 0),
				true, true, false);
		} else {
			msg("%s", context->origin.which.trap->kind->msg_resist);
		}
		context->ident = true;
	} else if (context->origin.what == SRC_TRAP) {
		/* Traps save against no caster */
		player_inc_timed_nocaster(player, context->subtype,
			MAX(amount, 0), true, true);
		context->ident = true;
	} else {
		player_inc_timed(player, context->subtype, MAX(amount, 0), true,
			true, true);
		context->ident = true;
	}
	return true;
}

/**
 * Check if we can impose a player status condition.
 * This effect uses context->ident to report whether or not the check is
 * successful, so should never be used for objects.
 */
bool effect_handler_TIMED_INC_CHECK(effect_handler_context_t *context)
{
	context->ident = (context->origin.what == SRC_TRAP) ?
		player_inc_check_nocaster(player, context->subtype) :
		player_inc_check(player, context->subtype, false);
	return true;
}

/**
 * Extend a (positive or negative) player status condition unresistably.
 */
bool effect_handler_TIMED_INC_NO_RES(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);
	player_inc_timed(player, context->subtype, MAX(amount, 0), true,
		context->origin.what != SRC_PLAYER || !context->aware, false);
	context->ident = true;
	return true;
}

/**
 * Special timed effect for herbs of terror.
 */
bool effect_handler_TERROR(effect_handler_context_t *context)
{
	bool afraid = player_inc_check(player, TMD_AFRAID, false);
	if (afraid) {
		int fear_amount, haste_amount;
		fear_amount = damroll(context->value.dice, context->value.sides);
		haste_amount = damroll(context->value.dice / 2, context->value.sides);
		context->ident = !player->timed[TMD_AFRAID] || !player->timed[TMD_FAST];
		player_inc_timed(player, TMD_AFRAID, MAX(fear_amount, 0), true,
			context->origin.what != SRC_PLAYER || !context->aware,
			false);
		player_inc_timed(player, TMD_FAST, MAX(haste_amount, 0), true,
			context->origin.what != SRC_PLAYER || !context->aware,
			false);
	} else {
		msg("You feel nervous for a moment.");
		context->ident = true;
	}
	return true;
}

/**
 * Create a glyph.
 */
bool effect_handler_GLYPH(effect_handler_context_t *context)
{
	/* Always notice */
	context->ident = true;

	/* See if the effect works: plain floor with nothing on it */
	if (!square_isfloor(cave, player->grid) ||
			square_object(cave, player->grid) ||
			square_trap(cave, player->grid)) {
		msg("but you cannot draw a glyph without a clean expanse of floor.");
		return false;
	}

	/* Create a glyph */
	msg("You trace out a glyph of warding upon the floor.");
	square_add_glyph(cave, player->grid, context->subtype);

	return true;
}

/**
 * Restore a stat; the stat index is context->subtype
 */
bool effect_handler_RESTORE_STAT(effect_handler_context_t *context)
{
	int stat = context->subtype;
	int gain = effect_calculate_value(context);

	/* Check bounds */
	if (stat < 0 || stat >= STAT_MAX) return false;

	/* Attempt to increase */
	if (player_stat_res(player, stat, gain)) {
		/* Message */
		msg("You feel less %s.", desc_stat(stat, false));

		/* ID */
		context->ident = true;
	}

	return true;
}

/**
 * Restore a drained stat by context->radius points if it is drained by at
 * least that many, otherwise boost it temporarily for the effect's value
 * in turns.  The stat index is context->subtype.
 */
bool effect_handler_RESTORE_STAT_OR_BOOST(effect_handler_context_t *context)
{
	int stat = context->subtype;
	int points = context->radius;

	if (stat < 0 || stat >= STAT_MAX) return false;

	if (player->stat_drain[stat] <= -points) {
		if (player_stat_res(player, stat, points)) {
			msg("You feel less %s.", desc_stat(stat, false));
			context->ident = true;
		}
	} else {
		int amount = effect_calculate_value(context);
		int idx = TMD_STR + stat;

		if (!player->timed[idx]) context->ident = true;
		player_inc_timed(player, idx, MAX(amount, 0), true,
			!context->aware, false);
	}
	return true;
}

/**
 * Damage the player with poison: the damage, reduced by resistance and a
 * protection roll, is added to their poisoning
 */
bool effect_handler_POISON_DAMAGE(effect_handler_context_t *context)
{
	int dam = damroll(context->value.dice, context->value.sides);
	int prt = protection_roll(player, PROJ_POIS, false, RANDOMISE);
	int res = player->state.el_info[ELEM_POIS].res_level;
	int net = (res > 0) ? dam / res : dam * (-res);

	net = (net > prt) ? net - prt : 0;
	event_signal_combat_attack(EVENT_COMBAT_ATTACK, source_player(),
		source_player(), true, -1, -1, -1, -1, false);
	event_signal_combat_damage(EVENT_COMBAT_DAMAGE, context->value.dice,
		context->value.sides, dam, -1, -1, prt, 100, PROJ_POIS, false);
	if (net > 0) {
		player_inc_timed(player, TMD_POISONED, net, true, !context->aware,
			false);
		ident_element(player, ELEM_POIS);
	}
	context->ident = true;
	return true;
}

/**
 * Drain a stat temporarily.  The stat index is context->subtype.
 */
bool effect_handler_DRAIN_STAT(effect_handler_context_t *context)
{
	int stat = context->subtype;
	int flag = sustain_flag(stat);
	struct monster *mon = cave_monster(cave, cave->mon_current);

	/* Bounds check */
	if (flag < 0) return false;

	/* Sustain */
	if (player_saving_throw(player, mon, player->state.flags[flag])) {
		/* Message */
		msg("You feel %s for a moment, but it passes.", desc_stat(stat, false));

		/* Notice effect */
		ident_flag(player, flag);
		context->ident = true;

		return true;
	}

	/* Reduce the stat */
	player_stat_dec(player, stat);
	msgt(MSG_DRAIN_STAT, "You feel %s.", desc_stat(stat, false));

	/* ID */
	context->ident = true;

	return true;
}

/**
 * Restore voice: fully, or by the effect's value if context->other is set
 */
bool effect_handler_RESTORE_MANA(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);

	/* Unless other is set, the voice is restored fully */
	if (!context->other) {
		amount = player->msp;
	}
	if (player->csp < player->msp) {
		player->csp += MAX(amount, 0);
		if (player->csp > player->msp) {
			player->csp = player->msp;
		}
		player->csp_frac = 0;
		msg("You feel your power renew.");
		player->upkeep->redraw |= (PR_MANA);
		context->ident = true;
	}

	return true;
}

/**
 * Uncurse all equipped objects
 */
bool effect_handler_REMOVE_CURSE(effect_handler_context_t *context)
{
	int i;
	bool removed = false;

	for (i = 0; i < player->body.count; i++) {
		struct object *obj = slot_object(player, i);

		/* Skip non-objects, non-cursed objects */
		if (!obj || !obj->kind) continue;
		if (!object_is_cursed(obj)) continue;

		/* Uncurse the object */
		uncurse_object(obj);
		removed = true;
	}

	if (removed) {
		context->ident = true;
		msg("You feel sanctified.");
	}

	return true;
}

/**
 * Map the dungeon level.
 */
bool effect_handler_MAP_AREA(effect_handler_context_t *context)
{
	int i, x, y;

	/* Scan the dungeon */
	for (y = 1; y < cave->height - 1; y++) {
		for (x = 1; x < cave->width - 1; x++) {
			struct loc grid = loc(x, y);

			/* All non-walls, and rubble, are "checked" */
			if (!square_seemslikewall(cave, grid) ||
					square_isrubble(cave, grid)) {
				if (!square_in_bounds_fully(cave, grid)) continue;

				/* Memorize normal features, but not pits or sunlight */
				if (!square_isfloor(cave, grid) &&
						!square_ispit(cave, grid) &&
						(square(cave, grid)->feat != FEAT_SUNLIGHT))
					square_mark(cave, grid);

				/* Memorize known walls */
				for (i = 0; i < 8; i++) {
					int yy = y + ddy_ddd[i];
					int xx = x + ddx_ddd[i];

					/* Memorize walls (etc) */
					if (square_seemslikewall(cave, loc(xx, yy)))
						square_mark(cave, loc(xx, yy));
				}
			}

			/* Forget unprocessed, unknown grids in the mapping area */
			if (square_isnotknown(cave, grid))
				square_unmark(cave, grid);
		}
	}

	/* Fully update the visuals */
	player->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);

	/* Redraw whole map, monster list */
	player->upkeep->redraw |= (PR_MAP | PR_MONLIST | PR_ITEMLIST);

	/* Notice */
	context->ident = true;

	return true;
}

/**
 * Detect traps in the player's line of sight.
 */
bool effect_handler_DETECT_TRAPS(effect_handler_context_t *context)
{
	struct loc grid;
	bool detect = false;

	/* Affect all viewable grids */
	for (grid.y = player->grid.y - z_info->max_sight;
		 grid.y <= player->grid.y + z_info->max_sight; grid.y++) {
		for (grid.x = player->grid.x - z_info->max_sight;
			 grid.x <= player->grid.x + z_info->max_sight; grid.x++) {
			/* Grid must be in bounds and in the player's LoS */
			if (!square_in_bounds_fully(cave, grid)) continue;
			if (!square_isseen(cave, grid)) continue;

			/* Detect traps */
			if (square_isplayertrap(cave, grid)) {
				/* Reveal trap */
				if (square_reveal_trap(cave, grid, false)) {
					detect = true;
				}
			}
		}
	}

	/* Describe */
	if (detect) {
		msg("You sense the presence of traps!");
		context->ident = true;
	}

	return true;
}

/**
 * Detect doors in the player's line of sight.
 */
bool effect_handler_DETECT_DOORS(effect_handler_context_t *context)
{
	struct loc grid;
	bool doors = false;

	/* Affect all viewable grids */
	for (grid.y = player->grid.y - z_info->max_sight;
		 grid.y <= player->grid.y + z_info->max_sight; grid.y++) {
		for (grid.x = player->grid.x - z_info->max_sight;
			 grid.x <= player->grid.x + z_info->max_sight; grid.x++) {
			/* Grid must be in bounds and in the player's LoS */
			if (!square_in_bounds_fully(cave, grid)) continue;
			if (!square_isseen(cave, grid)) continue;

			/* Detect secret doors */
			if (square_issecretdoor(cave, grid)) {
				/* Put an actual door */
				place_closed_door(cave, grid);

				/* Memorize */
				square_mark(cave, grid);
				square_light_spot(cave, grid);

				/* Obvious */
				doors = true;
			}
		}
	}

	if (doors)
		context->ident = true;

	return true;
}

/**
 * Detect monsters which satisfy the given predicate around the player.
 */
static bool detect_monsters(monster_predicate pred)
{
	int i;
	bool monsters = false;

	/* Scan monsters */
	for (i = 1; i < cave_monster_max(cave); i++) {
		struct monster *mon = cave_monster(cave, i);

		/* Skip dead monsters */
		if (!mon->race) continue;

		/* Detect all appropriate, obvious monsters */
		if (!pred || pred(mon)) {
			/* Detect the monster */
			mflag_on(mon->mflag, MFLAG_MARK);
			mflag_on(mon->mflag, MFLAG_SHOW);

			/* Update monster recall window */
			if (player->upkeep->monster_race == mon->race)
				/* Redraw stuff */
				player->upkeep->redraw |= (PR_MONSTER);

			/* Update the monster */
			update_mon(mon, cave, false);

			/* Detect */
			monsters = true;
		}
	}

	return monsters;
}

/**
 * Detect objects on the level.
 */
bool effect_handler_DETECT_OBJECTS(effect_handler_context_t *context)
{
	int x, y;
	bool objects = false;
	struct object_kind *treasures = lookup_kind(TV_STAFF,
		lookup_sval(TV_STAFF, "Treasures"));

	/* Scan the area for objects */
	for (y = 1; y <= cave->height - 1; y++) {
		for (x = 1; x <= cave->width - 1; x++) {
			struct loc grid = loc(x, y);
			struct object *obj;

			/* Mark every object but Staffs of Treasures as seen */
			for (obj = square_object(cave, grid); obj; obj = obj->next) {
				if (obj->kind == treasures) continue;
				obj->marked = true;
				objects = true;
			}
		}
	}

	if (objects) {
		msg("You sense the presence of objects!");
		context->ident = true;
	}

	/* Redraw whole map, monster list */
	player->upkeep->redraw |= PR_ITEMLIST;

	return true;
}

/**
 * Detect monsters on the level.
 */
bool effect_handler_DETECT_MONSTERS(effect_handler_context_t *context)
{
	bool monsters = detect_monsters(NULL);

	if (monsters) {
		msg("You sense the presence of your enemies!");
		context->ident = true;
	}
	return true;
}

/**
 * Reveal an invisible monster.
 */
bool effect_handler_REVEAL_MONSTER(effect_handler_context_t *context)
{
	assert(context->origin.what == SRC_MONSTER);

	struct monster *mon = cave_monster(cave, context->origin.which.monster);
	char m_name[80];
	struct monster_lore *lore = get_lore(mon->race);

	/* Reject if no effect */
	if (monster_is_visible(mon) || !rf_has(mon->race->flags, RF_INVISIBLE)) {
		return false;
	}

	/* Mark as visible */
	mflag_on(mon->mflag, MFLAG_VISIBLE);

	/* Re-draw the spot*/
	square_light_spot(cave, mon->grid);

	/* Get the monster name */
	monster_desc(m_name, sizeof(m_name), mon, MDESC_CAPITAL);

	/* Monster forgets player history (?) */
	msg("%s appears for an instant!", m_name);

	/* Update the lore*/
	rf_on(lore->flags, RF_INVISIBLE);

	context->ident = true;

	return true;
}


/**
 * Close chasms in the player's line of sight.
 */
bool effect_handler_CLOSE_CHASMS(effect_handler_context_t *context)
{
	struct loc grid;
	bool closed = false;
	int power = effect_calculate_value(context);

	/* Affect all viewable grids */
	for (grid.y = player->grid.y - z_info->max_sight;
		 grid.y <= player->grid.y + z_info->max_sight; grid.y++) {
		for (grid.x = player->grid.x - z_info->max_sight;
			 grid.x <= player->grid.x + z_info->max_sight; grid.x++) {
			/* Grid must be in bounds and in the player's LoS */
			if (!square_in_bounds_fully(cave, grid)) continue;
			if (!square_isview(cave, grid)) continue;

			/* Attempt to mark chasms for closing */
			if (square_ischasm(cave, grid)) {
				closed |= close_chasm(grid, power);
			}
		}
	}

	if (closed) {
		close_marked_chasms();
		context->ident = true;
	}

	return true;
}

/**
 * Identify an unknown item.
 */
bool effect_handler_IDENTIFY(effect_handler_context_t *context)
{
	struct object *obj;
	const char *q, *s;
	int itemmode = (USE_EQUIP | USE_INVEN | USE_QUIVER | USE_FLOOR);
	bool used = false;
	char o_name[80];

	context->ident = true;

	/* Get an item */
	q = "Identify which item? ";
	s = "You have nothing to identify.";
	if (context->cmd) {
		if (cmd_get_item(context->cmd, "tgtitem", &obj, q, s,
				item_tester_unknown, itemmode)) {
			return used;
		}
	} else if (!get_item(&obj, q, s, 0, item_tester_unknown, itemmode))
		return used;

	/* Identify the object */
	ident(obj);

	/* Describe it */
	object_desc(o_name, sizeof(o_name), obj, ODESC_PREFIX | ODESC_FULL,
		player);
	if (object_is_equipped(player->body, obj) ||
		object_is_in_quiver(player, obj)) {
		char where[80];

		my_strcpy(where, equip_describe(player,
			equipped_item_slot(player->body, obj)), sizeof(where));
		my_strcap(where);
		msg("%s: %s (%c).", where, o_name, gear_to_label(player, obj));
	} else {
		const char *label = "";
		enum squelch_result squelch = object_squelch_on_identify(obj);

		/* Squelching fails on an artifact or an inscribed item */
		if (squelch == SQUELCH_YES) {
			label = "(Squelched)";
		} else if (squelch == SQUELCH_FAILED) {
			label = "(Squelch Failed)";
		}
		if (object_is_carried(player, obj)) {
			msg("In your pack: %s (%c).  %s", o_name,
				gear_to_label(player, obj), label);
			if (squelch == SQUELCH_YES) {
				bool none_left = false;
				struct object *gone = gear_object_for_use(player, obj,
					obj->number, false, &none_left);

				object_delete(cave, &gone);
			}
		} else {
			msg("On the ground: %s.  %s", o_name, label);
			if (squelch == SQUELCH_YES) {
				square_delete_object(cave, obj->grid, obj, true, true);
			}
		}
	}

	return true;
}


/**
 * Recharge a staff from the pack or on the floor.  Number of charges
 * is context->value.base.
 */
bool effect_handler_RECHARGE(effect_handler_context_t *context)
{
	int num = context->value.base
		+ damroll(context->value.dice, context->value.sides);
	int itemmode = (USE_INVEN | USE_FLOOR);
	struct object *obj;
	bool used = false;
	const char *q, *s;

	/* Immediately obvious */
	context->ident = true;

	/* Get an item */
	q = "Recharge which staff? ";
	s = "You have nothing to recharge.";
	if (context->cmd) {
		if (cmd_get_item(context->cmd, "tgtitem", &obj, q, s,
				tval_can_have_charges, itemmode)) {
			return used;
		}
	} else if (!get_item(&obj, q, s, 0, tval_can_have_charges, itemmode)) {
		return (used);
	}

	/* Channeling halves the recharge of a Staff of Recharging */
	if ((obj->kind == lookup_kind(TV_STAFF, lookup_sval(TV_STAFF,
			"Recharging"))) && player_active_ability(player, "Channeling")) {
		num /= 2;
	}

	obj->pval += num;

	/* A staff known to be empty becomes fully known */
	if (object_flavor_is_aware(obj) && (obj->notice & OBJ_NOTICE_EMPTY)) {
		ident(obj);
	}

	/* We no longer think the item is empty */
	obj->notice &= ~(OBJ_NOTICE_EMPTY);

	/* Combine the pack (later) */
	player->upkeep->notice |= (PN_COMBINE | PN_REORDER);

	/* Redraw stuff */
	player->upkeep->redraw |= (PR_INVEN);

	/* Something was done */
	return true;
}

/**
 * Summon context->value monsters of context->subtype type.
 * If context->other is set, summon random monsters on stairs
 */
bool effect_handler_SUMMON(effect_handler_context_t *context)
{
	int summon_max = effect_calculate_value(context);
	int summon_type = context->subtype;
	bool stairs = context->other ? true : false;
	int message_type = summon_message_type(summon_type);
	int count = 0;

	sound(message_type);

	if (stairs) {
		int i;
		for (i = 0; i < summon_max; i++) {
			if (pick_and_place_monster_on_stairs(cave, player, false,
												 player->depth, false))
				context->ident = true;
		}
	} else {
		/* Summon some monsters */
		int itry = 0;
		while (count < summon_max && itry < 1000) {
			int level_boost = damroll(2, 2) - damroll(2, 2);
			count += summon_specific(player->grid, player->depth + level_boost,
									 summon_type);
			++itry;
		}

		/* Identify */
		context->ident = count ? true : false;
	}

	return true;
}

/**
 * Teleport player or target monster to a grid near the given location
 * This function is slightly obsessive about correctness.
 * This function allows teleporting into vaults (!)
 */
bool effect_handler_TELEPORT_TO(effect_handler_context_t *context)
{
	struct loc start = player->grid, aim, land;
	int dis = 0, ctr = 0, dir = DIR_TARGET;

	context->ident = true;

	/* Where are we going? */
	do {
		if (!get_aim_dir(&dir, cave->width)) return false;
	} while (dir == DIR_TARGET && !target_okay(cave->width));

	if (dir == DIR_TARGET)
		target_get(&aim);
	else
		aim = loc_offset(start, ddx[dir], ddy[dir]);


	/* Find a usable location */
	while (1) {
		/* Pick a nearby legal location */
		while (1) {
			land = rand_loc(aim, dis, dis);
			if (square_in_bounds_fully(cave, land)) break;
		}

		/* Accept "naked" floor grids */
		if (square_isempty(cave, land)) break;

		/* Occasionally advance the distance */
		if (++ctr > (4 * dis * dis + 4 * dis + 1)) {
			ctr = 0;
			dis++;
		}
	}

	/* Sound */
	sound(MSG_TELEPORT);

	/* Move player or monster */
	monster_swap(start, land);

	/* Cancel target if necessary */
	target_set_location(loc(0, 0));

	/* Lots of updates after monster_swap */
	handle_stuff(player);

	return true;
}

bool effect_handler_DARKEN_LEVEL(effect_handler_context_t *context)
{
	wiz_dark(cave, player);
	context->ident = true;
	return true;
}

/**
 * Call light around the player
 */
bool effect_handler_LIGHT_AREA(effect_handler_context_t *context)
{
	struct loc pgrid = player->grid;
	int rad = context->radius ? context->radius : 0;

	int flg = PROJECT_BOOM | PROJECT_GRID | PROJECT_KILL | PROJECT_PASS;

	/* Message */
	if (!player->timed[TMD_BLIND])
		msg("You are surrounded by a white light.");

	/* Lots of light */
	(void) project(source_player(), rad, pgrid, context->value.dice,
				   context->value.sides, -1, context->subtype, flg, 0, false,
				   NULL);

	/* Assume seen */
	context->ident = true;
	return (true);
}


/**
 * Call darkness around the player or target monster; with a radius, also
 * project the effect's subtype around the player
 */
bool effect_handler_DARKEN_AREA(effect_handler_context_t *context)
{
	bool message = player->timed[TMD_BLIND] ? false : true;

	if (message) {
		msg("Darkness surrounds you.");
	}

	if (context->radius) {
		int flg = PROJECT_BOOM | PROJECT_GRID | PROJECT_KILL;

		(void) project(source_player(), context->radius, player->grid,
			context->value.dice, context->value.sides, -1,
			context->subtype, flg, 0, false, NULL);
	}

	/* Darken the room */
	light_room(player->grid, false);

	/* Assume seen */
	context->ident = true;
	return (true);
}

/**
 * Attempt to alert all monsters and make them more aggressive.
 */
bool effect_handler_SONG_OF_CHALLENGE(effect_handler_context_t *context)
{
	int i;
	int score = song_bonus(player, player->state.skill_use[SKILL_SONG],
						   lookup_song("Challenge"));
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		int resistance;
		int result;

		/* Ignore dead monsters */
		if (!mon->race) continue;

		/* Works best against lower-will monsters */
		resistance = monster_skill(mon, SKILL_WILL);
		resistance = (resistance * resistance) / 10;

		/* Adjust difficulty by the distance to the monster */
		resistance += flow_dist(cave->player_noise, mon->grid);
		result = skill_check(source_player(), score, resistance,
							 source_monster(mon->midx));

		/* If successful, alert the monster and make it more aggressive */
		if (result > 0) {
			set_alertness(mon, mon->alertness + result);
			mon->tmp_morale = MAX(mon->tmp_morale, 30);
			calc_morale(mon);
			calc_stance(mon);
		}
	}
	return true;
}

/**
 * Whether the Song of Delvings can spread from a grid
 */
static bool known_to_delvings(struct loc grid)
{
	if (!square_in_bounds(cave, grid)) return false;
	return square_isknown(cave, grid) || square_isseen(cave, grid);
}

/**
 * Map a single grid and the walls next to it, as magic mapping does
 */
static void delvings_map_feature(struct loc grid)
{
	int i;

	if (!square_in_bounds_fully(cave, grid)) return;

	/* All non-walls are "checked", including rubble */
	if (!square_seemslikewall(cave, grid) || square_isrubble(cave, grid)) {
		int feat = square(cave, grid)->feat;

		/* Memorize closed doors, rubble, stairs, forges and chasms */
		if ((square_iscloseddoor(cave, grid) && (feat != FEAT_WARDED) &&
			 (feat != FEAT_WARDED2) && (feat != FEAT_WARDED3)) ||
			square_isrubble(cave, grid) || square_isstairs(cave, grid) ||
			square_isshaft(cave, grid) || square_isforge(cave, grid) ||
			square_ischasm(cave, grid)) {
			square_mark(cave, grid);
		}

		/* Memorize adjacent walls */
		for (i = 0; i < 8; i++) {
			struct loc adj = loc_sum(grid, ddgrid_ddd[i]);
			if (square_seemslikewall(cave, adj)) {
				square_mark(cave, adj);
			}
		}
	}
}

/**
 * Map the area around the player, spreading out from what is already known.
 */
bool effect_handler_SONG_OF_DELVINGS(effect_handler_context_t *context)
{
	int score = song_bonus(player, player->state.skill_use[SKILL_SONG],
						   lookup_song("Delvings"));
	int range = score + 10;
	int min_y = MAX(1, player->grid.y - range);
	int max_y = MIN(cave->height, player->grid.y + range + 1);
	int min_x = MAX(1, player->grid.x - range);
	int max_x = MIN(cave->width, player->grid.x + range + 1);
	int y_range = max_y - min_y;
	int x_range = max_x - min_x;
	struct loc grid;
	bool *delvings;

	if ((y_range <= 0) || (x_range <= 0)) return true;
	delvings = mem_zalloc(y_range * x_range * sizeof(bool));

	/* Mark grids next to known grids, more likely nearer the player */
	for (grid.y = min_y; grid.y < max_y; grid.y++) {
		for (grid.x = min_x; grid.x < max_x; grid.x++) {
			bool neighbour_known = false;
			int adjusted_score = score - distance(player->grid, grid);
			struct loc adj;

			for (adj.y = grid.y - 1; adj.y <= grid.y + 1; adj.y++) {
				for (adj.x = grid.x - 1; adj.x <= grid.x + 1; adj.x++) {
					int chance = damroll(1, 6);
					if (known_to_delvings(adj) && (chance < adjusted_score)) {
						neighbour_known = true;
					}
				}
			}

			if (neighbour_known) {
				int dy = grid.y - min_y;
				int dx = grid.x - min_x;
				delvings[(dy * x_range) + dx] = true;
			}
		}
	}

	/* Map the marked grids */
	for (grid.y = min_y; grid.y < max_y; grid.y++) {
		for (grid.x = min_x; grid.x < max_x; grid.x++) {
			int dy = grid.y - min_y;
			int dx = grid.x - min_x;

			if (delvings[(dy * x_range) + dx]) {
				delvings_map_feature(grid);
				if (square_issecretdoor(cave, grid) &&
					known_to_delvings(grid)) {
					place_closed_door(cave, grid);
				}
			}

			/* Stairs, forges and traps are spotted if a marked grid lies
			 * within 5 along their row or column */
			if (square_isstairs(cave, grid) || square_isshaft(cave, grid) ||
				square_isforge(cave, grid) || square_isplayertrap(cave, grid)) {
				int i, j;
				int start_y = MAX(min_y, grid.y - 5);
				int end_y = MIN(max_y, grid.y + 5);
				int start_x = MAX(min_x, grid.x - 5);
				int end_x = MIN(max_x, grid.x + 5);
				bool found = false;

				for (j = start_y; j < end_y; j++) {
					if (delvings[((j - min_y) * x_range) + dx]) found = true;
				}
				for (i = start_x; i < end_x; i++) {
					if (delvings[(dy * x_range) + (i - min_x)]) found = true;
				}
				if (found) {
					if (square_isplayertrap(cave, grid)) {
						square_reveal_trap(cave, grid, false);
						square_mark(cave, grid);
						square_light_spot(cave, grid);
					} else {
						delvings_map_feature(grid);
					}
				}
			}
		}
	}

	mem_free(delvings);

	/* Fully update the visuals */
	player->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);

	/* Redraw map */
	player->upkeep->redraw |= (PR_MAP);

	return true;
}

/**
 * Stop bleeding and heal a little.
 */
bool effect_handler_SONG_OF_STAUNCHING(effect_handler_context_t *context)
{
	int score = song_bonus(player, player->state.skill_use[SKILL_SONG],
						   lookup_song("Staunching"));
	int cycle = player->song_duration % 12;
	int song_frac = score % 12;
	int bonus_hp = 0;

	(void)player_clear_timed(player, TMD_CUT, true, true);

	if ((cycle * song_frac) % 12 < song_frac) {
		bonus_hp = 1;
	}
	bonus_hp += score / 12;

	player->chp += bonus_hp;
	if (player->chp > player->mhp) {
		player->chp = player->mhp;
	}
	player->upkeep->redraw |= (PR_HP);

	return true;
}

/**
 * Attempt to decrease morale of all intelligent monsters.
 */
bool effect_handler_SONG_OF_ELBERETH(effect_handler_context_t *context)
{
	int i;
	int score = song_bonus(player, player->state.skill_use[SKILL_SONG],
						   lookup_song("Elbereth"));
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		int resistance;
		int result;

		/* Ignore dead monsters */
		if (!mon->race) continue;

		/* Only intelligent monsters are affected */
		if (!rf_has(mon->race->flags, RF_SMART)) continue;

		/* Morgoth is not affected */
		if (rf_has(mon->race->flags, RF_QUESTOR)) continue;

		/* Resistance is monster will, modified by distance from the player */
		resistance = monster_skill(mon, SKILL_WILL);
		resistance += flow_dist(cave->player_noise, mon->grid);
		result = skill_check(source_player(), score, resistance,
							 source_monster(mon->midx));

		/* If successful, cause fear in the monster */
		if (result > 0) {
			/* Decrease temporary morale */
			mon->tmp_morale -= result * 10;
		}
	}
	return true;
}

/**
 * Attempt to decrease alertness of all monsters.
 */
bool effect_handler_SONG_OF_LORIEN(effect_handler_context_t *context)
{
	int i;
	int score = song_bonus(player, player->state.skill_use[SKILL_SONG],
						   lookup_song("Lorien"));
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		int resistance;
		int result;

		/* Ignore dead monsters */
		if (!mon->race) continue;

		/* Deal with sleep resistance */
		if (rf_has(mon->race->flags, RF_NO_SLEEP)) {
			struct monster_lore *lore = get_lore(mon->race);;
			if (monster_is_visible(mon)) {
				rf_on(lore->flags, RF_NO_SLEEP);
			}
			continue;
		}

		/* Resistance is monster will, modified by distance from the player */
		resistance = monster_skill(mon, SKILL_WILL);
		resistance += 5 + flow_dist(cave->player_noise, mon->grid);
		result = skill_check(source_player(), score, resistance,
							 source_monster(mon->midx));

		/* If successful, (partially) put the monster to sleep */
		if (result > 0) {
			set_alertness(mon, mon->alertness - result);
		}
	}
	return true;
}

/**
 * Affect a variety of terrain to help the player escape
 */
bool effect_handler_SONG_OF_FREEDOM(effect_handler_context_t *context)
{
	int base_diff = player->depth ? player->depth / 2 : 10;
	int score = song_bonus(player, player->state.skill_use[SKILL_SONG],
						   lookup_song("Freedom"));
	struct loc grid;
	bool closed_chasm = false;

    /* Scan the map */
    for (grid.y = 0; grid.y < cave->height; grid.y++) {
        for (grid.x = 0; grid.x < cave->width; grid.x++) {
			struct object *obj;
			if (!square_in_bounds_fully(cave, grid)) continue;
			obj = square_object(cave, grid);
			if (obj && tval_is_chest(obj) && (obj->pval > 0)) {
				/* Chest */
				int diff = base_diff + 5 + flow_dist(cave->player_noise, grid);
				if (skill_check(source_player(), score, diff, source_none())
					> 0) {
                        /* Disarm or Unlock */
                        obj->pval = (0 - obj->pval);

                        /* Identify */
                        object_know(obj);
				}
			} else if (square_ischasm(cave, grid)) {
				/* Chasm */
				int power = score - flow_dist(cave->player_noise, grid) - 5;
                closed_chasm |= close_chasm(grid, power);
			} else if (square_issecrettrap(cave, grid)) {
				/* Invisible trap */
				int diff = base_diff + 5 + flow_dist(cave->player_noise, grid);
				if (skill_check(source_player(), score, diff, source_none())
					> 0) {
					square_destroy_trap(cave, grid);
				}
			} else if (square_isvisibletrap(cave, grid)) {
				/* Visible trap */
				int diff = base_diff + 5 + flow_dist(cave->player_noise, grid);
				if (skill_check(source_player(), score, diff, source_none())
					> 0) {
					square_destroy_trap(cave, grid);
					square_light_spot(cave, grid);
				}
			} else if (square_issecretdoor(cave, grid)) {
				/* Secret door */
				int diff = base_diff + flow_dist(cave->player_noise, grid);
				if (skill_check(source_player(), score, diff, source_none())
					> 0) {
					place_closed_door(cave, grid);
					if (square_isseen(cave, grid)) {
						msg("You have found a secret door.");
						disturb(player, false);
					}
				}
			} else if (square_isjammeddoor(cave, grid)) {
				/* Stuck door */
				int diff = base_diff + flow_dist(cave->player_noise, grid);
				int result = skill_check(source_player(), score, diff,
										 source_none());
				if (result > 0) {
					int jam = square_door_jam_power(cave, grid) - result;
					square_set_door_jam(cave, grid, MAX(jam, 0));
				}
			} else if (square_islockeddoor(cave, grid)) {
				/* Locked door */
				int diff = base_diff + flow_dist(cave->player_noise, grid);
				int result = skill_check(source_player(), score, diff,
										 source_none());
				if (result > 0) {
					int lock = square_door_lock_power(cave, grid) - result;
					square_set_door_lock(cave, grid, MAX(lock, 0));
				}
			} else if (square_isrubble(cave, grid)) {
				/* Rubble */
                int d, noise_dist = 100;
				int diff, result;

                /* Check adjacent squares for valid noise distances, since
				 * rubble is impervious to sound */
                for (d = 0; d < 8; d++) {
                    int dir = cycle[d];
					int noise_dist_new = flow_dist(cave->player_noise,
												   loc_sum(grid, ddgrid[dir]));
					noise_dist = MIN(noise_dist, noise_dist_new);
                }
                noise_dist++;

                diff = base_diff + 5 + noise_dist;
                result = skill_check(source_player(), score, diff,
									 source_none());
                if (result > 0) {
					square_set_feat(cave, grid, FEAT_FLOOR);
                    player->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);
				}
			}
		}
	}

    /* Then, if any chasms were marked to be closed, do the closing */
    if (closed_chasm) {
		close_marked_chasms();
   }

	return true;
}


/**
 * Whether b lies between a and c, in either order
 */
static bool binding_ordered(int a, int b, int c)
{
	return ((a <= b) && (b <= c)) || ((c <= b) && (b <= a));
}

/**
 * Magically close and lock a door for the Song of Binding
 */
static void binding_lock_door(struct loc grid, int power)
{
	int feat = square(cave, grid)->feat;
	int lock_level, old_level;

	/* Ignore warded doors */
	if ((feat == FEAT_WARDED) || (feat == FEAT_WARDED2) ||
		(feat == FEAT_WARDED3)) {
		return;
	}

	/* Broken doors are harder to lock */
	if (square_isbrokendoor(cave, grid)) power -= 10;

	/* Check power, and require a grid without monsters or the player */
	if (power <= 0) return;
	if (square(cave, grid)->mon) return;

	/* Close the door */
	if (square_isopendoor(cave, grid) || square_isbrokendoor(cave, grid)) {
		square_close_door(cave, grid);
		if (square_isseen(cave, grid)) {
			msg("The door slams shut.");
		} else {
			msg("You hear a door slam shut.");
		}
	}

	/* Lock the door more firmly than it was before; a jammed door counts as
	 * beyond the strongest lock */
	if (square_isjammeddoor(cave, grid)) {
		old_level = 8 + square_door_jam_power(cave, grid);
	} else {
		old_level = square_door_lock_power(cave, grid);
	}
	lock_level = MIN(old_level + power / 2, 7);
	if (lock_level != old_level) {
		square_set_door_jam(cave, grid, 0);
		square_set_door_lock(cave, grid, lock_level);
		msg("You hear a 'click'.");
	}

	/* Update the flow code and visuals */
	player->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);
}

/**
 * Affect a variety of terrain to hinder the player's escape
 */
bool effect_handler_SONG_OF_BINDING(effect_handler_context_t *context)
{
	struct monster *mon = cave_monster(cave, context->origin.which.monster);
	int song_skill = monster_sing(mon, lookup_song("Binding"), true);
	struct loc grid;
	int dist, result, resistance;

	/* Use the monster noise flow to represent the song levels at each square */
	cave->monster_noise.centre = mon->grid;
    update_flow(cave, &cave->monster_noise, NULL);

    /* Scan the map, closing doors */
    for (grid.y = 0; grid.y < cave->height; grid.y++) {
        for (grid.x = 0; grid.x < cave->width; grid.x++) {
            if (!square_in_bounds_fully(cave, grid)) continue;

            /* If there is no player/monster in the square, and it's an open,
			 * broken or known closed door, and the door isn't between the
			 * monster and the player */
            if (!square(cave, grid)->mon &&
				(square_isopendoor(cave, grid) ||
				 square_isbrokendoor(cave, grid) ||
				 (square_iscloseddoor(cave, grid) &&
				  !square_issecretdoor(cave, grid))) &&
				!(binding_ordered(mon->grid.y, grid.y, player->grid.y) &&
				  binding_ordered(mon->grid.x, grid.x, player->grid.x))) {
				dist = 15 + flow_dist(cave->monster_noise, grid);
				result = skill_check(source_monster(mon->midx), song_skill,
									 dist, source_none());
				binding_lock_door(grid, result);
			}
		}
    }

	/* The player's Song of Silence hinders the song */
	song_skill -= monster_song_silence_penalty(player);

    /* Determine the player's resistance */
	dist = flow_dist(cave->monster_noise, player->grid);
    resistance = player->state.skill_use[SKILL_WILL] +
		(player->state.flags[OF_FREE_ACT] * 10) + dist;

	/* Perform the skill check */
    result = skill_check(source_monster(mon->midx), song_skill, resistance,
						 source_player());

    /* If the check succeeds, the player is slowed for at least 2 rounds.
	 * Note that only the first of these affects you as you aren't slow on the
	 * round it wears off */
    if (result > 0) {
		int slow = MAX(player->timed[TMD_SLOW], 2);
        player_set_timed(player, TMD_SLOW, slow, true, true);
    }

	return true;
}


/**
 * Increase the singing monster's alertness
 */
bool effect_handler_SONG_OF_PIERCING(effect_handler_context_t *context)
{
	struct monster *mon = cave_monster(cave, context->origin.which.monster);
	int song_skill = monster_sing(mon, lookup_song("Piercing"), false);
	int dist = flow_dist(cave->player_noise, mon->grid);
	int result, resistance;

	/* The player's Song of Silence hinders the song */
	song_skill -= monster_song_silence_penalty(player);

    /* Determine the player's resistance */
    resistance = player->state.skill_use[SKILL_WILL] + 5 + dist;

	/* Perform the skill check */
    result = skill_check(source_monster(mon->midx), song_skill, resistance,
						 source_player());

    /* If the check succeeds, Morgoth knows the player's location */
    if (result > 0) {
        msg("You feel your mind laid bare before Morgoth's will.");
        set_alertness(mon, MIN(result, ALERTNESS_VERY_ALERT));
    } else if (result > -5) {
        msg("You feel the force of Morgoth's will searching for the intruder.");
    }

	return true;
}

/**
 * Increase the singing monster's alertness
 */
bool effect_handler_SONG_OF_OATHS(effect_handler_context_t *context)
{
	struct monster *mon = cave_monster(cave, context->origin.which.monster);
	int song_skill = monster_sing(mon, lookup_song("Oaths"), true);
	int result, resistance = 15;

	/* Use the monster noise flow to represent the song levels at each square */
	cave->monster_noise.centre = mon->grid;
    update_flow(cave, &cave->monster_noise, NULL);

	/* The player's Song of Silence hinders the song */
	song_skill -= monster_song_silence_penalty(player);

	/* Perform the skill check */
    result = skill_check(source_monster(mon->midx), song_skill, resistance,
						 source_player());

    /* If the check was successful, summon an oathwraith to a nearby square */
    if (result > 0) {
        /* The greatest distance away the wraith can be summoned --
		 * smaller is typically better */
        int range = MAX(15 - result, 3);
		struct loc grid;

		/* Try ten random grids for an oathwraith within 'range' */
		int attempts = 10;
		while (attempts--) {
			struct monster *new;
			struct monster_group_info info = { 0, 0 };
			grid = loc(randint0(cave->width), randint0(cave->height));
			if (!square_in_bounds(cave, grid)) continue;

			/* Check the square is empty and close enough */
			if (!square_ispassable(cave, grid) || square_ischasm(cave, grid) ||
				square(cave, grid)->mon) {
				continue;
			}
			if (flow_dist(cave->monster_noise, grid) > range) continue;

			/* Place it */
			place_new_monster_one(cave, grid, lookup_monster("Oathwraith"),
								  true, false, info, ORIGIN_DROP_SUMMON);
			new = square_monster(cave, grid);
			if (!new) break;

			/* Message if visible */
			if (monster_is_visible(new)) {
				msg("An Oathwraith appears.");
			}

			/* Mark the wraith as having been summoned */
			mflag_on(new->mflag, MFLAG_SUMMONED);

			/* Let it know where the player is */
			set_alertness(new, ALERTNESS_QUITE_ALERT);

			break;
		}
	}

	return true;
}

/**
 * Make nearby monsters aggressive.
 */
bool effect_handler_AGGRAVATE(effect_handler_context_t *context)
{
	int i;
	for (i = 1; i < cave_monster_max(cave); i++) {
		/* Check the i'th monster */
		struct monster *mon = cave_monster(cave, i);
		struct monster_race *race = mon ? mon->race : NULL;

		if (!race) continue;
		
		if ((mon->alertness >= ALERTNESS_ALERT) &&
			(flow_dist(cave->player_noise, mon->grid) <= 10)) {
			mflag_on(mon->mflag, MFLAG_AGGRESSIVE);

            /* Notice if the monster is visible */
            if (monster_is_visible(mon)) context->ident = true;
            
			if (rf_has(race->flags, RF_SMART) &&
			    (rf_has(race->flags, RF_FRIENDS) ||
				 rf_has(race->flags, RF_FRIEND) ||
				 rf_has(race->flags, RF_UNIQUE_FRIEND) ||
				 rf_has(race->flags, RF_ESCORT) ||
				 rf_has(race->flags, RF_ESCORTS) ||
				 rsf_has(race->spell_flags, RSF_SHRIEK))) {
				tell_allies(mon, MFLAG_AGGRESSIVE);

                /* Notice if you hear them shout */
                context->ident = true;
			}
		}
	}
	return true;
}

/**
 * Make noise that monsters may hear and react to.
 */
bool effect_handler_NOISE(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);
	bool player_centred = context->subtype ? true : false;
	if (context->origin.what == SRC_MONSTER) {
		struct monster *mon = cave_monster(cave, context->origin.which.monster);
		cave->monster_noise.centre = mon->grid;
		update_flow(cave, &cave->monster_noise, NULL);

		/* Radius is used for monster making its own noise */
		if (context->radius) mon->noise += context->radius;
	}
	monsters_hear(player_centred, false, amount);
	return true;
}

/**
 * Create traps.
 */
bool effect_handler_CREATE_TRAPS(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);
	while (amount-- > 0) {
		struct loc grid;
		cave_find(cave, &grid, square_isunseen);
		square_add_trap(cave, grid);
	}
	return true;
}


/**
 * Add one self knowledge line: a description, then an optional note in
 * parentheses coloured by whether it is good or bad
 */
static void sk_line(textblock *tb, const char *desc, const char *note,
		bool good)
{
	textblock_append(tb, "%s", desc);
	if (note && note[0]) {
		textblock_append(tb, "  ");
		textblock_append_c(tb, good ? COLOUR_GREEN : COLOUR_L_RED, "%s",
			note);
	}
	textblock_append(tb, "\n");
}

/**
 * Self knowledge lines for one weapon or bow's own properties; prefix is
 * "Your weapon", "Your off-hand weapon" or "Your bow".  Returns whether
 * any line was given.
 */
static bool sk_weapon_lines(textblock *tb, const struct object *obj,
		const char *prefix, bool bow)
{
	static const struct {
		const char *code;
		const char *what;
	} brand_lines[] = {
		{ "ELEC_1", "shocks your foes" },
		{ "FIRE_1", "burns your foes" },
		{ "COLD_1", "freezes your foes" },
		{ "POIS_1", "poisons your foes" },
	}, slay_lines[] = {
		{ "ORC_1", "is especially deadly against orcs" },
		{ "TROLL_1", "is especially deadly against trolls" },
		{ "WOLF_1", "is especially deadly against wolves" },
		{ "SPIDER_1", "is especially deadly against spiders" },
		{ "RAUKO_1", "is especially deadly against raukar" },
		{ "DRAGON_1", "is especially deadly against dragons" },
		{ "UNDEAD_1", "is especially effective against the undead" },
		{ "MAN_1", "is especially effective against men" },
		{ "ELF_1", "is especially effective against elves" },
	};
	char buf[120];
	bool any = false;
	size_t i;

	if (!bow) {
		if (of_has(obj->flags, OF_SHARPNESS)) {
			strnfmt(buf, sizeof(buf), "%s cuts easily through armour",
				prefix);
			sk_line(tb, buf, "(ignore 50% of protection)", true);
			any = true;
		}
		if (of_has(obj->flags, OF_SHARPNESS2)) {
			strnfmt(buf, sizeof(buf),
				"%s cuts exceptionally easily through armour", prefix);
			sk_line(tb, buf, "(ignore 100% of protection)", true);
			any = true;
		}
		if (of_has(obj->flags, OF_VAMPIRIC)) {
			strnfmt(buf, sizeof(buf), "%s drains life from your enemies",
				prefix);
			sk_line(tb, buf, "(+7 health per kill)", true);
			any = true;
		}
		if (of_has(obj->flags, OF_ACCURATE)) {
			strnfmt(buf, sizeof(buf), "%s is unusually well balanced",
				prefix);
			sk_line(tb, buf, "(reroll missed attacks)", true);
			any = true;
		}
		if (of_has(obj->flags, OF_CUMBERSOME)) {
			strnfmt(buf, sizeof(buf), "%s is cumbersome", prefix);
			sk_line(tb, buf, "(no critical hits)", false);
			any = true;
		}
	}
	for (i = 0; i < N_ELEMENTS(brand_lines); i++) {
		int idx = lookup_brand(brand_lines[i].code);

		if (idx < 0 || !obj->brands || !obj->brands[idx]) continue;
		strnfmt(buf, sizeof(buf), "%s %s", prefix, brand_lines[i].what);
		sk_line(tb, buf, "(+1 damage die)", true);
		any = true;
	}
	for (i = 0; i < N_ELEMENTS(slay_lines); i++) {
		int idx = lookup_slay(slay_lines[i].code);

		if (idx < 0 || !obj->slays || !obj->slays[idx]) continue;
		strnfmt(buf, sizeof(buf), "%s %s", prefix, slay_lines[i].what);
		sk_line(tb, buf, "(+1 damage die)", true);
		any = true;
	}
	if (bow) {
		if (of_has(obj->flags, OF_ACCURATE)) {
			sk_line(tb, "Your bow fires with unerring precision",
				"(reroll missed attacks)", true);
			any = true;
		}
		if (of_has(obj->flags, OF_CUMBERSOME)) {
			sk_line(tb, "Your bow is cumbersome to use",
				"(no critical hits)", false);
			any = true;
		}
	}
	return any;
}

/**
 * The first equipment slot of a given type, or -1
 */
static int sk_slot(const struct player *p, int type)
{
	int i;

	for (i = 0; i < p->body.count; i++) {
		if (slot_type_is(p, i, type)) return i;
	}
	return -1;
}

/**
 * Describe the player's attributes for self knowledge, and note in identify
 * (indexed by equipment slot) the equipment the description reveals.
 */
void self_knowledge_text(struct player *p, textblock *tb, bool *identify)
{
	const struct player_state *st = &p->state;
	bitflag f[OF_SIZE];
	char buf[120], note[80];
	int i, level, skill;
	int light = 0, mel = 0, arc = 0, stl = 0, medic = 0;
	int weapon_slot = sk_slot(p, EQUIP_WEAPON);
	int bow_slot = sk_slot(p, EQUIP_BOW);
	int arm_slot = sk_slot(p, EQUIP_SHIELD);
	int feet_slot = sk_slot(p, EQUIP_BOOTS);
	struct object *obj;
	static const char *stat_names[] = {
		"strength", "dexterity", "constitution", "grace"
	};
	static const char *stat_notes[] = {
		"Strength", "Dexterity", "Constitution", "Grace"
	};
	static const int sustains[] = {
		OF_SUST_STR, OF_SUST_DEX, OF_SUST_CON, OF_SUST_GRA
	};
	static const struct {
		int elem;
		const char *name;
	} resists[] = {
		{ ELEM_COLD, "cold" }, { ELEM_FIRE, "fire" }, { ELEM_POIS, "poison" }
	};
	static const struct {
		int flag;
		const char *name;
	} prots[] = {
		{ OF_PROT_FEAR, "fear" }, { OF_PROT_BLIND, "blindness" },
		{ OF_PROT_CONF, "confusion" }, { OF_PROT_STUN, "stunning" },
		{ OF_PROT_HALLU, "hallucination" }
	};
	static const struct {
		int skill;
		const char *name, *note;
	} skill_lines[] = {
		{ SKILL_PERCEPTION, "perception", "Perception" },
		{ SKILL_WILL, "will", "Will" },
		{ SKILL_SMITHING, "smithing", "Smithing" },
		{ SKILL_SONG, "singing", "Song" }
	};

	/* Get item flags and totals from equipment */
	of_wipe(f);
	for (i = 0; i < p->body.count; i++) {
		obj = slot_object(p, i);
		if (!obj) continue;
		of_union(f, obj->flags);
		if (of_has(obj->flags, OF_LIGHT)) light++;
		if (of_has(obj->flags, OF_DARKNESS)) light--;
		mel += obj->modifiers[STAT_MAX + SKILL_MELEE];
		arc += obj->modifiers[STAT_MAX + SKILL_ARCHERY];
		stl += obj->modifiers[STAT_MAX + SKILL_STEALTH];
		if (of_has(obj->flags, OF_MEDIC)) medic++;
	}

	if (of_has(f, OF_TRAITOR))
		sk_line(tb, "You feel doom hastening toward you",
			"(you will be betrayed)", false);
	if (of_has(f, OF_CHEAT_DEATH))
		sk_line(tb, "You are protected from serious harm",
			"(you will survive a killing blow)", true);
	if (of_has(f, OF_AVOID_TRAPS))
		sk_line(tb, "Your feet do not trigger traps",
			"(does not protect from webs, roosts and pits)", true);
	if (medic > 0) {
		strnfmt(note, sizeof(note), "(%d%%)", 33 * medic);
		sk_line(tb, "You gain extra health from healing items", note, true);
	}
	if (of_has(f, OF_STAND_FAST))
		sk_line(tb, "You stand fast against your foes",
			"(you cannot be moved by enemy abilities)", true);

	if (st->speed < 2) {
		strnfmt(note, sizeof(note), "(speed %d)", st->speed);
		sk_line(tb, "You are moving slowly", note, false);
	}
	if (st->speed > 2) {
		strnfmt(note, sizeof(note), "(speed %d)", st->speed);
		sk_line(tb, "You are moving quickly", note, true);
	}
	if (p->stealth_mode)
		sk_line(tb, "You are moving carefully", "(+5 Stealth)", true);

	if (st->flags[OF_HUNGER] < 0) {
		strnfmt(buf, sizeof(buf), "You grow hungry %sslowly",
			(st->flags[OF_HUNGER] < -1) ? "very " : "");
		strnfmt(note, sizeof(note), "(1/%d the normal rate)",
			int_exp(3, -st->flags[OF_HUNGER]));
		sk_line(tb, buf, note, true);
	}
	if (st->flags[OF_HUNGER] > 0) {
		strnfmt(buf, sizeof(buf), "You burn with a%s unnatural hunger",
			(st->flags[OF_HUNGER] > 1) ? " most" : "n");
		strnfmt(note, sizeof(note), "(%d times the normal rate)",
			int_exp(3, st->flags[OF_HUNGER]));
		sk_line(tb, buf, note, false);
	}

	if (p->timed[TMD_BLIND]) sk_line(tb, "You cannot see", NULL, false);
	if (p->timed[TMD_IMAGE]) sk_line(tb, "You are hallucinating", NULL, false);
	if (p->timed[TMD_CONFUSED]) sk_line(tb, "You are confused", NULL, false);
	if (p->timed[TMD_AFRAID]) sk_line(tb, "You are terrified", NULL, false);
	if (p->timed[TMD_CUT]) sk_line(tb, "You are bleeding", NULL, false);
	if (p->timed[TMD_POISONED]) sk_line(tb, "You are poisoned", NULL, false);
	if (p->timed[TMD_STUN]) {
		/* The stun penalty is -4 from 50 on, -2 below (player-calcs.c) */
		bool heavy = (p->timed[TMD_STUN] >= 50);

		strnfmt(buf, sizeof(buf), "You are %sstunned",
			heavy ? "heavily " : "");
		strnfmt(note, sizeof(note), "(-%d to all skills)", heavy ? 4 : 2);
		sk_line(tb, buf, note, false);
	}

	if (p->timed[TMD_RAGE]) sk_line(tb, "You are in a dark rage", NULL, false);
	if (p->timed[TMD_STR])
		sk_line(tb, "You feel stronger", "(+3 Strength)", true);
	if (p->timed[TMD_DEX])
		sk_line(tb, "You feel more agile", "(+3 Dexterity)", true);
	if (p->timed[TMD_CON])
		sk_line(tb, "You feel more resilient", "(+3 Constitution)", true);
	if (p->timed[TMD_GRA])
		sk_line(tb, "You feel more attuned to the world", "(+3 Grace)",
			true);
	if (p->timed[TMD_PER])
		sk_line(tb, "Your perceptions are heightened", "(+10 Perception)",
			true);

	if (st->flags[OF_COWARDICE] > 0) {
		strnfmt(note, sizeof(note), "(when hit for %d+ damage)",
			10 / st->flags[OF_COWARDICE]);
		sk_line(tb, "You occasionally become terrified in combat", note,
			false);
	}
	if (st->flags[OF_HAUNTED] > 0) {
		strnfmt(buf, sizeof(buf), "You are %shaunted by wraiths",
			(st->flags[OF_DANGER] > 1) ? "intensely " : "");
		strnfmt(note, sizeof(note), "(%d%% chance each turn)",
			st->flags[OF_HAUNTED]);
		sk_line(tb, buf, note, false);
	}
	if (st->flags[OF_DANGER]) {
		strnfmt(buf, sizeof(buf), "You encounter %smore dangerous creatures",
			(st->flags[OF_DANGER] > 1) ? "much " : "");
		strnfmt(note, sizeof(note), "(+%d ft)", st->flags[OF_DANGER] * 50);
		sk_line(tb, buf, note, false);
	}
	if (st->flags[OF_AGGRAVATE]) {
		strnfmt(buf, sizeof(buf), "You %senrage nearby creatures",
			(st->flags[OF_AGGRAVATE] > 1) ? "greatly " : "");
		strnfmt(note, sizeof(note), "(+%d to their perception)",
			st->flags[OF_AGGRAVATE] * 10);
		sk_line(tb, buf, note, false);
	}

	if (st->flags[OF_REGEN]) {
		strnfmt(buf, sizeof(buf), "You regenerate %squickly",
			(st->flags[OF_REGEN] > 1) ? "very " : "");
		strnfmt(note, sizeof(note), "(%d times the normal rate)",
			st->flags[OF_REGEN] + 1);
		sk_line(tb, buf, note, true);
	}

	level = st->flags[OF_SEE_INVIS] * 10
		+ (player_active_ability(p, "Keen Senses") ? 5 : 0);
	if (level > 0) {
		strnfmt(buf, sizeof(buf),
			"You are %sadept at locating invisible creatures",
			(level > 10) ? "very " : "");
		strnfmt(note, sizeof(note), "(+%d to skill check)", level);
		sk_line(tb, buf, note, true);
	}

	if (st->flags[OF_FREE_ACT]) {
		strnfmt(buf, sizeof(buf), "Your movement is %srarely hindered",
			(st->flags[OF_FREE_ACT] > 1) ? "very " : "");
		strnfmt(note, sizeof(note), "(+%d to skill check)",
			st->flags[OF_FREE_ACT] * 10);
		sk_line(tb, buf, note, true);
	}

	for (i = 0; i < (int) N_ELEMENTS(resists); i++) {
		level = st->el_info[resists[i].elem].res_level;
		if (level < -1) {
			strnfmt(buf, sizeof(buf), "You are %svulnerable to %s",
				(level < -2) ? "highly " : "", resists[i].name);
			strnfmt(note, sizeof(note), "(damage x %d)", -level);
			sk_line(tb, buf, note, false);
		}
		if (level > 1) {
			strnfmt(buf, sizeof(buf), "You are %sresistant to %s",
				(level > 2) ? "highly " : "", resists[i].name);
			strnfmt(note, sizeof(note), "(damage / %d)", level);
			sk_line(tb, buf, note, true);
		}
	}

	if (st->flags[OF_PROT_BLEED] > 0)
		sk_line(tb, "You are resistant to bleeding",
			"(damage reduced to 1)", true);

	for (i = 0; i < (int) N_ELEMENTS(prots); i++) {
		int n = st->flags[prots[i].flag];

		if (n <= 0) continue;
		strnfmt(buf, sizeof(buf), "You are %sresistant to %s",
			(n > 1) ? "highly " : "", prots[i].name);
		strnfmt(note, sizeof(note), "(+%d to skill check)", n * 10);
		sk_line(tb, buf, note, true);
	}

	for (i = 0; i < STAT_MAX; i++) {
		int n = st->flags[sustains[i]];

		if (n <= 0) continue;
		strnfmt(buf, sizeof(buf), "You are %sresistant to %s draining",
			(n > 1) ? "highly " : "", stat_names[i]);
		strnfmt(note, sizeof(note), "(+%d to skill check)", n * 10);
		sk_line(tb, buf, note, true);
	}

	for (i = 0; i < STAT_MAX; i++) {
		if (!st->stat_equip_mod[i]) continue;
		strnfmt(buf, sizeof(buf), "Your %s is affected by your equipment",
			stat_names[i]);
		strnfmt(note, sizeof(note), "(%+d %s)", st->stat_equip_mod[i],
			stat_notes[i]);
		sk_line(tb, buf, note, st->stat_equip_mod[i] > 0);
	}

	if (mel) {
		strnfmt(note, sizeof(note), "(%+d Melee)", mel);
		sk_line(tb, "Your melee is affected by your equipment", note,
			mel > 0);
	}
	if (arc) {
		strnfmt(note, sizeof(note), "(%+d Archery)", arc);
		sk_line(tb, "Your archery is affected by your equipment", note,
			arc > 0);
	}
	if (stl) {
		strnfmt(note, sizeof(note), "(%+d Stealth)", stl);
		sk_line(tb, "Your stealth is affected by your equipment", note,
			stl > 0);
	}
	for (i = 0; i < (int) N_ELEMENTS(skill_lines); i++) {
		int n = st->skill_equip_mod[skill_lines[i].skill];

		if (!n) continue;
		strnfmt(buf, sizeof(buf), "Your %s is affected by your equipment",
			skill_lines[i].name);
		strnfmt(note, sizeof(note), "(%+d %s)", n, skill_lines[i].note);
		sk_line(tb, buf, note, n > 0);
	}

	if (st->to_mds) {
		strnfmt(note, sizeof(note), "(%+d side%s)", st->to_mds,
			(ABS(st->to_mds) > 1) ? "s" : "");
		sk_line(tb, "Your combat damage sides are specially affected by "
			"your equipment", note, st->to_mds > 0);
	}

	if (p->thrall_quest == THRALL_QUEST_REWARD_MAP) {
		sk_line(tb, "You remember being told of some passages nearby", NULL,
			true);
	}

	if (light > 0) {
		strnfmt(note, sizeof(note), "(%+d radius)", light);
		sk_line(tb, "Your equipment glows with an inner light", note, true);
	}
	if (light < 0) {
		strnfmt(note, sizeof(note), "(%+d radius)", light);
		sk_line(tb, "Your equipment radiates an unnatural darkness", note,
			false);
	}

	if (of_has(f, OF_RADIANCE)) {
		obj = (bow_slot >= 0) ? slot_object(p, bow_slot) : NULL;
		if (obj && of_has(obj->flags, OF_RADIANCE)) {
			identify[bow_slot] = true;
			sk_line(tb, "Your bow fires shining arrows", NULL, true);
		}
		obj = (feet_slot >= 0) ? slot_object(p, feet_slot) : NULL;
		if (obj && of_has(obj->flags, OF_RADIANCE)) {
			identify[feet_slot] = true;
			sk_line(tb, "Your footsteps illuminate the dungeon", NULL, true);
		}
	}

	/* The wielded weapon, the off-hand weapon (if any), and the bow */
	obj = (weapon_slot >= 0) ? slot_object(p, weapon_slot) : NULL;
	if (obj && sk_weapon_lines(tb, obj, "Your weapon", false)) {
		identify[weapon_slot] = true;
	}
	obj = (arm_slot >= 0) ? slot_object(p, arm_slot) : NULL;
	if (obj && (st->mds2 > 0) &&
			sk_weapon_lines(tb, obj, "Your off-hand weapon", false)) {
		identify[arm_slot] = true;
	}
	obj = (bow_slot >= 0) ? slot_object(p, bow_slot) : NULL;
	if (obj && sk_weapon_lines(tb, obj, "Your bow", true)) {
		identify[bow_slot] = true;
	}

	/* Abilities granted by equipment */
	for (skill = 0; skill < SKILL_MAX; skill++) {
		struct ability *a;

		for (a = abilities; a; a = a->next) {
			if (a->skill != skill) continue;
			if (!locate_ability(p->item_abilities, a)) continue;
			if (locate_ability(p->abilities, a)) continue;
			strnfmt(buf, sizeof(buf),
				"Your equipment grants you the ability: %s", a->name);
			sk_line(tb, buf, NULL, true);
		}
	}
}

/**
 * Show the player's attributes, then identify the equipment they reveal
 */
bool effect_handler_SELF_KNOWLEDGE(effect_handler_context_t *context)
{
	textblock *tb = textblock_new();
	bool *identify = mem_zalloc(player->body.count * sizeof(bool));
	int i;

	self_knowledge_text(player, tb, identify);
	view_textblock(tb, "Your Attributes:");
	textblock_free(tb);

	/* Identify the items that are now obvious, in slot order */
	for (i = 0; i < player->body.count; i++) {
		struct object *obj = slot_object(player, i);

		if (identify[i] && obj) ident_object_realize(player, obj);
	}
	mem_free(identify);

	context->ident = true;
	return true;
}

/**
 * Blow back or stagger the monsters within three grids in the aimed
 * direction and the directions either side of it; power is context's value
 */
bool effect_handler_FORCE_BLAST(effect_handler_context_t *context)
{
	int will = effect_calculate_value(context);
	int dir = context->dir;
	int i, j, k;

	/* Aiming at a target pushes in the rough direction of the target */
	if (dir == DIR_TARGET) {
		struct loc target;

		target_get(&target);
		dir = rough_direction(player->grid, target);
	}
	if ((dir < 1) || (dir > 9) || (dir == DIR_TARGET)) return true;

	for (i = -1; i < 2; ++i) {
		int push_dir = cycle[chome[dir] + i];

		for (j = 3; j > 0; --j) {
			struct loc grid = loc(player->grid.x + j * ddx[push_dir],
				player->grid.y + j * ddy[push_dir]);
			struct monster *mon;
			char m_name[80];

			if (!square_in_bounds(cave, grid)) continue;
			mon = square_monster(cave, grid);
			if (!mon) continue;

			monster_desc(m_name, sizeof(m_name), mon, MDESC_CAPITAL);

			/* Skill check of Will + 10 vs Con * 2 */
			if (skill_check(source_player(), will + 10,
					monster_stat(mon, STAT_CON) * 2,
					source_monster(mon->midx)) > 0) {
				bool pushed = false;
				/* Needed only if it falls: its record is wiped then */
				bool seen = monster_is_visible(mon);

				for (k = 3; k > j && mon->race; --k) {
					if (knock_back(player->grid, mon->grid)) {
						pushed = true;
					}
				}

				/* Nothing more happens to one which fell into a chasm */
				if (!mon->race) {
					if (seen) context->ident = true;
					continue;
				}

				/* Survivors are judged where the pushes left them */
				if (monster_is_visible(mon)) {
					if (pushed) {
						msg("%s is blown backwards by the force.", m_name);
					} else {
						msg("%s is staggered by the force.", m_name);
					}
					context->ident = true;
				}
				mon->energy = 0;
				if (pushed) {
					if (will / j > 0) mon_add_stun(mon, will / j);
				} else {
					if ((will * 2) / j > 0) {
						mon_add_stun(mon, (will * 2) / j);
					}
				}
				make_alert(mon, 0);
			} else if (monster_is_visible(mon)) {
				msg("%s holds firm against the force of the blast.",
					m_name);
				context->ident = true;
			}

			if (rf_has(mon->race->flags, RF_QUESTOR)) {
				drop_iron_crown(mon, "Your blast unseats the crown from his head and it falls to the floor.");
			}
		}
	}
	return true;
}

/**
 * Stun the player with a monster's screech, unless he saves or is already
 * knocked out.
 */
bool effect_handler_MIND_REEL(effect_handler_context_t *context)
{
	int amount = effect_calculate_value(context);

	if (!player_inc_check(player, TMD_STUN, false)) return true;
	if (player->timed[TMD_STUN] >= 100) return true;
	msg("Your mind reels.");
	player_inc_timed(player, TMD_STUN, MAX(amount, 0), true, true, false);
	context->ident = true;
	return true;
}

/**
 * A monster's rallying cry raises the morale of every other orc, man and
 * rauko on the level, more for those nearby.
 */
bool effect_handler_RALLY(effect_handler_context_t *context)
{
	struct monster *caster;
	int spower, i;

	if (context->origin.what != SRC_MONSTER) return true;
	caster = cave_monster(cave, context->origin.which.monster);
	spower = MAX(1, caster->race->spell_power);

	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		int d;

		if (!mon->race || (mon == caster)) continue;
		if (!rf_has(mon->race->flags, RF_ORC) &&
				!rf_has(mon->race->flags, RF_MAN) &&
				!rf_has(mon->race->flags, RF_RAUKO)) {
			continue;
		}
		d = distance(caster->grid, mon->grid);
		mon->tmp_morale += (spower * 10 / (d + 4)) * 10;
	}
	context->ident = true;
	return true;
}

/**
 * A monster whispers of darkness, draining the fuel of the player's light.
 */
bool effect_handler_DIM(effect_handler_context_t *context)
{
	struct object *light = equipped_item_by_slot_name(player, "light");

	if (context->origin.what == SRC_MONSTER) {
		struct monster *mon = cave_monster(cave,
			context->origin.which.monster);
		char m_name[80];

		monster_desc(m_name, sizeof(m_name), mon, MDESC_CAPITAL);
		switch (randint1(4)) {
			case 1:
				msg("%s whispers of the cold beneath the earth.",
					m_name);
				break;
			case 2:
				msg("%s whispers of dusk turning into night.", m_name);
				break;
			case 3:
				msg("%s whispers of flames burning low in a gathering darkness.",
					m_name);
				break;
			default:
				msg("%s whispers of an ancient gloom.", m_name);
		}
	}

	if (light && tval_is_light(light) && (light->timeout > 0)) {
		if ((light->sval == lookup_sval(TV_LIGHT, "Wooden Torch")) ||
				(light->sval == lookup_sval(TV_LIGHT, "Mallorn Torch"))) {
			msg("Your torch sputters.");
		} else if (light->sval == lookup_sval(TV_LIGHT, "Brass Lantern")) {
			msg("Your lantern sputters.");
		}
		event_signal(EVENT_MESSAGE_FLUSH);

		light->timeout -= damroll(20, 20);
		if (light->timeout < 1) light->timeout = 1;
		player->upkeep->redraw |= (PR_EQUIP);
	}
	context->ident = true;
	return true;
}

/**
 * An egg on a monster's back hatches into a spider hatchling beside it, and
 * the monster gets to act again sooner.
 */
bool effect_handler_HATCH_SPIDER(effect_handler_context_t *context)
{
	struct monster *mon;

	if (context->origin.what != SRC_MONSTER) return true;
	mon = cave_monster(cave, context->origin.which.monster);
	if (!mon) return true;

	(void) reproduce_monster(mon, lookup_monster("Spider hatchling"));
	mon->energy += 50;
	context->ident = true;
	return true;
}
