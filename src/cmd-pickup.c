/**
 * \file cmd-pickup.c
 * \brief Pickup code
 *
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke,
 * Copyright (c) 2007 Leon Marrick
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
#include "cave.h"
#include "cmds.h"
#include "game-event.h"
#include "game-input.h"
#include "generate.h"
#include "init.h"
#include "mon-lore.h"
#include "mon-timed.h"
#include "mon-util.h"
#include "obj-desc.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-attack.h"
#include "player-calcs.h"
#include "player-history.h"
#include "player-quest.h"
#include "player-util.h"
#include "trap.h"

/**
 * Find the specified object in the inventory (not equipment)
 */
static const struct object *find_stack_object_in_inventory(const struct object *obj, const struct object *start)
{
	const struct object *gear_obj;
	for (gear_obj = (start) ? start : player->gear; gear_obj; gear_obj = gear_obj->next) {
		if (!object_is_equipped(player->body, gear_obj) &&
				object_similar(gear_obj, obj, OSTACK_PACK)) {
			/* We found the object */
			return gear_obj;
		}
	}

	return NULL;
}


/**
 * Determine if an object can be picked up automatically.
 *
 * It must fit, but its weight does not matter.  Aware kinds set to "never
 * pickup" are left; aware kinds set to "always pickup", and objects thrown or
 * fired by the player, are taken.  Inscriptions play no part.  The player's
 * pickup options are consulted only if `options` is true.
 */
static bool auto_pickup_okay(const struct object *obj, bool options)
{
	if (!inven_pickup_okay(player, obj)) return false;

	/* Notes are never picked up automatically */
	if (tval_is_note(obj)) return false;

	if (object_flavor_is_aware(obj)) {
		if (obj->kind->pickup == KIND_PICKUP_NEVER) return false;
		if (obj->kind->pickup == KIND_PICKUP_ALWAYS) return true;
	}
	if (obj->notice & OBJ_NOTICE_PICKUP) return true;
	if (!options) return false;
	if (OPT(player, pickup_always)) return true;
	return OPT(player, pickup_inven) &&
		find_stack_object_in_inventory(obj, NULL);
}

/**
 * Pick up the whole of an object from the player's grid
 */
static void player_pickup_whole(struct player *p, struct object *obj)
{
	/* Set ignore status */
	p->upkeep->notice |= PN_IGNORE;

	square_excise_object(cave, p->grid, obj);
	delist_object(cave, obj);
	inven_pickup(p, obj);

	/* Break the truce if creatures see */
	break_truce(p, false);
}


/**
 * Move an object from a floor pile to the player's gear, checking first
 * whether partial pickup is needed
 */
static void player_pickup_aux(struct player *p, struct object *obj, bool domsg)
{
	int max = inven_carry_num(p, obj);

	/* Confirm at least some of the object can be picked up */
	if (max == 0)
		quit_fmt("Failed pickup of %s", obj->kind->name);

	/* Set ignore status */
	p->upkeep->notice |= PN_IGNORE;

	/* Carry the object, prompting for number if necessary */
	if (max == obj->number) {
		square_excise_object(cave, p->grid, obj);
		delist_object(cave, obj);
		inven_carry(p, obj, true, domsg);
	} else {
		int num;
		bool dummy;
		struct object *picked_up;

		num = get_quantity(NULL, max);
		if (!num) return;
		picked_up = floor_object_for_use(p, obj, num, false, &dummy);
		inven_carry(p, picked_up, true, domsg);
	}

	/* Break the truce if creatures see */
	break_truce(p, false);

	/* Store the action type */
	p->previous_action[0] = ACTION_MISC;

	/* Take a turn */
	p->upkeep->energy_use = z_info->move_energy;
}

/**
 * Pick up objects and treasure on the floor.  -LM-
 *
 * Scan the list of objects in that floor grid. Pick up gold automatically.
 * Pick up objects automatically until backpack space is full if
 * auto-pickup option is on, otherwise, store objects on
 * floor in an array, and tally both how many there are and can be picked up.
 *
 * If not picking up anything, indicate objects on the floor.  Do the same
 * thing if we don't have room for anything.
 *
 * Pick up multiple objects using Tim Baker's menu system.   Recursively
 * call this function (forcing menus for any number of objects) until
 * objects are gone, backpack is full, or player is satisfied.
 *
 * We keep track of number of objects picked up to calculate time spent.
 * This tally is incremented even for automatic pickup, so we are careful
 * (in "dungeon.c" and elsewhere) to handle pickup as either a separate
 * automated move or a no-cost part of the stay still or 'g'et command.
 *
 * Note the lack of chance for the character to be disturbed by unmarked
 * objects.  They are truly "unknown".
 *
 * \param p is the player picking up the item.
 * \param obj is the object to pick up.
 * \param menu is whether to present a menu to the player.
 */
void player_pickup_item(struct player *p, struct object *obj, bool menu)
{
	struct object *current = NULL;

	int floor_max = z_info->floor_size + 1;
	struct object **floor_list = mem_zalloc(floor_max * sizeof(*floor_list));
	int floor_num = 0;

	int i;
	int can_pickup = 0;
	bool call_function_again = false;

	bool domsg = true;

	/* Always know what's on the floor */
	square_know_pile(cave, p->grid);

	/* Delete ignored objects (which are never artifacts) */
	current = square_object(cave, p->grid);
	while (current) {
		struct object *next = current->next;

		if (ignore_item_ok(p, current)) {
			if (current == obj) obj = NULL;
			square_delete_object(cave, p->grid, current, true, true);
		}
		current = next;
	}

	/* Nothing else to pick up -- return */
	if (!square_object(cave, p->grid)) {
		mem_free(floor_list);
		return;
	}

	/* We're given an object - pick it up */
	if (obj) {
		mem_free(floor_list);
		if (inven_carry_num(p, obj) > 0) {
			player_pickup_aux(p, obj, domsg);
		}
		return;
	}

	/* Tally objects that can be at least partially picked up.*/
	floor_num = scan_floor(floor_list, floor_max, p, OFLOOR_VISIBLE, NULL);
	for (i = 0; i < floor_num; i++)
	    if (inven_carry_num(p, floor_list[i]) > 0)
			can_pickup++;

	if (!can_pickup) {
	    event_signal(EVENT_SEEFLOOR);
		mem_free(floor_list);
	    return;
	}

	/* Use a menu interface for multiple objects, or pickup single objects */
	if (!menu && !current) {
		if (floor_num > 1)
			menu = true;
		else
			current = floor_list[0];
	}

	/* Display a list if requested. */
	if (menu && !current) {
		const char *q, *s;
		struct object *obj_local = NULL;

		/* Get an object or exit. */
		q = "Get which item?";
		s = "You see nothing there.";
		if (!get_item(&obj_local, q, s, CMD_PICKUP, inven_carry_okay, USE_FLOOR)) {
			mem_free(floor_list);
			return;
		}

		current = obj_local;
		call_function_again = true;

		/* With a list, we do not need explicit pickup messages */
		domsg = true;
	}

	/* Pick up object, if legal */
	if (current) {
		/* Pick up the object */
		player_pickup_aux(p, current, domsg);
	}

	/*
	 * If requested, call this function recursively.  Count objects picked
	 * up.  Force the display of a menu in all cases.
	 */
	if (call_function_again)
		player_pickup_item(p, NULL, true);

	mem_free(floor_list);
}

/**
 * Pick up every object on the player's grid that can be carried, in one
 * turn; taking nothing takes no time.
 *
 * An object is too heavy if one of it would take the player over one and a
 * half times the weight limit; otherwise the whole stack is taken, and any
 * of it that does not fit overflows the pack.
 */
void player_pickup_all(struct player *p)
{
	struct object *obj, *next;
	bool done_pickup = false;

	/* Nothing here */
	if (!square_object(cave, p->grid)) {
		msg("There is nothing here to get.");
		return;
	}

	/* Always know what's on the floor */
	square_know_pile(cave, p->grid);

	/* Delete ignored objects (which are never artifacts) */
	obj = square_object(cave, p->grid);
	while (obj) {
		next = obj->next;
		if (ignore_item_ok(p, obj)) {
			square_delete_object(cave, p->grid, obj, true, true);
		}
		obj = next;
	}

	/* Scan the pile */
	for (obj = square_object(cave, p->grid); obj; obj = next) {
		char o_name[80];

		next = obj->next;
		object_desc(o_name, sizeof(o_name), obj, ODESC_PREFIX | ODESC_FULL,
					p);

		disturb(p, false);

		/* Note that the pack is too full */
		if (!inven_pickup_okay(p, obj)) {
			msg("You have no room for %s.", o_name);
			continue;
		}

		/* Check whether it would be too heavy */
		if (p->upkeep->total_weight + obj->weight >
			(weight_limit(p->state) * 3) / 2) {
			msg("You cannot lift %s.", o_name);
			continue;
		}

		/* Pick up the object */
		player_pickup_whole(p, obj);
		done_pickup = true;
	}

	if (done_pickup) {
		/* Store the action type */
		p->previous_action[0] = ACTION_MISC;

		/* Take a turn */
		p->upkeep->energy_use = z_info->move_energy;
	}
}

/**
 * Pick up the top object of the player's grid if automatic pickup allows,
 * which takes no time unless fired ammunition goes back to the quiver.  The
 * player's pickup options apply only just after a step.  Something the player
 * has just dropped is not taken back because its kind is always picked up.
 *
 * Known problems with the per-kind pickup settings, left as they are:
 * - a dropped "always pickup" object is skipped by one automatic pickup
 *   only; the next command of any kind, even a key the interface handles by
 *   itself, picks it up again unless the player has stepped off the grid
 * - the skip goes by kind, not by object, so any object of the dropped kind
 *   on top of the pile is skipped too
 * - only the top object of the pile is looked at, so an "always pickup"
 *   object beneath another is not taken
 *
 * Returns true if the object was picked up.
 */
bool player_autopickup_top(struct player *p)
{
	struct object *obj = square_object(cave, p->grid);
	int action = p->previous_action[0];
	bool moved = (action >= 1) && (action <= 9) && (action != 5);

	if (!obj || ignore_item_ok(p, obj)) return false;
	if (obj->kind == p->upkeep->dropped_kind &&
		obj->kind->pickup == KIND_PICKUP_ALWAYS) return false;
	if (!auto_pickup_okay(obj, moved)) return false;

	player_pickup_whole(p, obj);
	p->upkeep->redraw |= (PR_ITEMLIST);
	return true;
}

/**
 * Pick up everything on the floor that requires no player action
 */
static bool do_autopickup(struct player *p)
{
	struct object *obj, *next;
	bool picked_up = false;

	/* Nothing to pick up -- return */
	if (!square_object(cave, p->grid))
		return false;

	/* Scan the remaining objects */
	obj = square_object(cave, p->grid);
	while (obj) {
		next = obj->next;

		/* Ignore all hidden objects and non-objects */
		if (!ignore_item_ok(p, obj)) {
			/* Disturb */
			disturb(p, false);

			/* Automatically pick up items into the backpack */
			if (auto_pickup_okay(obj, true)) {
				player_pickup_whole(p, obj);
				picked_up = true;
			}
		}
		obj = next;
	}
	return picked_up;
}

/**
 * Pick up objects at the player's request
 */
void do_cmd_pickup(struct command *cmd)
{
	struct object *obj = NULL;

	/* See if we have an item already */
	(void) cmd_get_arg_item(cmd, "item", &obj);

	/* Pick up a chosen object, or the whole pile */
	if (obj) {
		player_pickup_item(player, obj, false);
	} else {
		player_pickup_all(player);
	}

	/* Redraw the object list using the upkeep flag so that the update can be
	 * somewhat coalesced. Use event_signal(EVENT_ITEMLIST to force update. */
	player->upkeep->redraw |= (PR_ITEMLIST);
}

/**
 * Pick up or look at objects on a square when the player steps onto it
 */
void do_cmd_autopickup(struct command *cmd)
{
	/* Get the obvious things */
	if (do_autopickup(player)) {
		/* Look at or feel what's left */
		event_signal(EVENT_SEEFLOOR);
	}

	/* Redraw the object list using the upkeep flag so that the update can be
	 * somewhat coalesced. Use event_signal(EVENT_ITEMLIST to force update. */
	player->upkeep->redraw |= (PR_ITEMLIST);
}
