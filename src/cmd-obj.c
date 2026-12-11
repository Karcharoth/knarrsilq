/**
 * \file cmd-obj.c
 * \brief Handle objects in various ways
 *
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 * Copyright (c) 2007-9 Andi Sidwell, Chris Carr, Ed Graham, Erik Osheim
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
#include "cmd-core.h"
#include "cmds.h"
#include "combat.h"
#include "effects.h"
#include "game-input.h"
#include "init.h"
#include "obj-desc.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-info.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-calcs.h"
#include "player-quest.h"
#include "player-timed.h"
#include "player-util.h"
#include "songs.h"
#include "target.h"
#include "trap.h"

/**
 * ------------------------------------------------------------------------
 * Utility bits and bobs
 * ------------------------------------------------------------------------
 */
/**
 * Check to see if the player can use a staff.
 */
static int check_devices(struct object *obj)
{
	/* Notice empty staffs */
	if (!obj_has_charges(obj)) {
		event_signal(EVENT_INPUT_FLUSH);
		msg("The staff has no charges left.");
		obj->notice |= (OBJ_NOTICE_EMPTY);
		return false;
	}

	return true;
}

/**
 * ------------------------------------------------------------------------
 * Inscriptions
 * ------------------------------------------------------------------------
 */

/**
 * Name two objects of a kind, as in "Potions of Healing"
 */
static void kind_plural_name(char *buf, size_t max, struct object_kind *kind)
{
	struct object body = OBJECT_NULL;

	object_prep(&body, kind, 0, MINIMISE);
	body.number = 2;
	object_desc(buf, max, &body, ODESC_BASE, player);
	object_wipe(&body);
}

/**
 * Remove an object's inscription, offering to remove its kind's
 * autoinscription too
 */
static void uninscribe(struct object *obj)
{
	obj->note = 0;

	if (!kf_has(obj->kind->kind_flags, KF_INSTA_ART) &&
			get_autoinscription(obj->kind, obj->kind->aware)) {
		char name[80], prompt[160];

		kind_plural_name(name, sizeof(name), obj->kind);
		strnfmt(prompt, sizeof(prompt),
			"Remove automatic inscription for %s? ", name);
		if (get_check(prompt))
			obliterate_autoinscription(player, obj->kind, obj->kind->aware);
	}

	msg("Inscription removed.");

	player->upkeep->notice |= (PN_COMBINE | PN_IGNORE);
	player->upkeep->redraw |= (PR_INVEN | PR_EQUIP);
}

/**
 * Remove inscription
 */
void do_cmd_uninscribe(struct command *cmd)
{
	struct object *obj;

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Uninscribe which item?",
			/* Error  */ "You have nothing you can uninscribe.",
			/* Filter */ obj_has_inscrip,
			/* Choice */ USE_EQUIP | USE_INVEN | USE_QUIVER | USE_FLOOR) != CMD_OK)
		return;

	uninscribe(obj);
}

/**
 * Add inscription
 */
void do_cmd_inscribe(struct command *cmd)
{
	struct object *obj;
	const char *str;

	char prompt[1024];
	char o_name[80];

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Inscribe which item?",
			/* Error  */ "You have nothing to inscribe.",
			/* Filter */ NULL,
			/* Choice */ USE_EQUIP | USE_INVEN | USE_QUIVER | USE_FLOOR | IS_HARMLESS) != CMD_OK)
		return;

	/* Form prompt */
	object_desc(o_name, sizeof(o_name), obj, ODESC_PREFIX | ODESC_FULL,
		player);
	strnfmt(prompt, sizeof prompt, "Inscribing %s.", o_name);

	if (cmd_get_string(cmd, "inscription", &str,
			quark_str(obj->note) /* Default */,
			prompt, "Inscription: ") != CMD_OK)
		return;

	/* An empty inscription uninscribes */
	if (!str[0]) {
		uninscribe(obj);
		return;
	}

	obj->note = quark_add(str);

	/* Offer to inscribe every object of the kind */
	if (!kf_has(obj->kind->kind_flags, KF_INSTA_ART)) {
		char name[80];

		kind_plural_name(name, sizeof(name), obj->kind);
		strnfmt(prompt, sizeof(prompt),
			"Automatically inscribe all %s with '%s'? ", name, str);
		if (get_check(prompt)) {
			add_autoinscription(obj->kind->kidx, str, obj->kind->aware);
			autoinscribe_pack(player);
			autoinscribe_dungeon(player);
		}
	}

	player->upkeep->notice |= (PN_COMBINE | PN_IGNORE);
	player->upkeep->redraw |= (PR_INVEN | PR_EQUIP);
}


/**
 * Autoinscribe all appropriate objects
 */
void do_cmd_autoinscribe(struct command *cmd)
{
	autoinscribe_dungeon(player);
	autoinscribe_pack(player);

	player->upkeep->redraw |= (PR_INVEN | PR_EQUIP);
}


/**
 * ------------------------------------------------------------------------
 * Taking off/putting on
 * ------------------------------------------------------------------------
 */

/**
 * Take off an item
 */
void do_cmd_takeoff(struct command *cmd)
{
	struct object *obj;
	struct object *weapon;
	bool from_arm;

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Take off or unwield which item?",
			/* Error  */ "You have nothing to take off or unwield.",
			/* Filter */ obj_can_takeoff,
			/* Choice */ USE_EQUIP) != CMD_OK)
		return;

	/* Cannot take off stickied items without special measures. */
	if (handle_stickied_removal(player, obj)) {
		return;
	}

	from_arm = (equipped_item_by_slot_name(player, "arm") == obj);
	inven_takeoff(obj);

	/* A hand-and-a-half weapon is wielded more effectively now */
	weapon = equipped_item_by_slot_name(player, "weapon");
	if (from_arm && weapon &&
			of_has(weapon->kind->flags, OF_HAND_AND_A_HALF)) {
		char o_name[80];

		object_desc(o_name, sizeof(o_name), weapon, ODESC_BASE, player);
		msg("You can now wield your %s more effectively.", o_name);
	}

	combine_pack(player);
	pack_overflow(obj);
	player->upkeep->energy_use = z_info->move_energy;

	/* Store the action type */
	player->previous_action[0] = ACTION_MISC;
}


/**
 * Wield or wear an item
 */
void do_cmd_wield(struct command *cmd)
{
	struct object *equip_obj;
	struct object *weapon = equipped_item_by_slot_name(player, "weapon");
	int shield_slot = slot_by_name(player, "arm");
	char o_name[80];

	unsigned n;

	int slot;
	struct object *obj;
	struct ability *ability;
	bool two_weapon = false;
	bool combine = false;
	bool from_floor;

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Wear or wield which item?",
			/* Error  */ "You have nothing to wear or wield.",
			/* Filter */ obj_can_wear,
			/* Choice */ USE_INVEN | USE_FLOOR | USE_QUIVER) != CMD_OK)
		return;
	from_floor = !object_is_carried(player, obj);

	/* Check whether it would be too heavy */
	if (!object_is_carried(player, obj) &&
		(player->upkeep->total_weight + obj->weight >
		 weight_limit(player->state)* 3 / 2)) {
		/* Describe it */
		object_desc(o_name, sizeof(o_name), obj,
			ODESC_PREFIX | ODESC_FULL, player);

		if (obj->kind) msg("You cannot lift %s.", o_name);

		/* Abort */
		return;
	}

	/*
	 * Get the slot the object wants to go in, and the item currently
	 * there.  Treat arrows specially to ease merging with what is in
	 * the quiver.
	 */
	if (tval_is_ammo(obj)) {
		int quiver1_slot = slot_by_name(player, "first quiver");
		struct object *quiver1_obj =
			equipped_item_by_slot_name(player, "first quiver");
		int quiver2_slot = slot_by_name(player, "second quiver");
		struct object *quiver2_obj =
			equipped_item_by_slot_name(player, "second quiver");

		if (quiver1_obj
				&& object_similar(quiver1_obj, obj, OSTACK_PACK)
				&& quiver1_obj->number
				< quiver1_obj->kind->base->max_stack) {
			slot = quiver1_slot;
			equip_obj = quiver1_obj;
			combine = true;
		} else if (quiver2_obj
				&& object_similar(quiver2_obj, obj, OSTACK_PACK)
				&& quiver2_obj->number
				< quiver2_obj->kind->base->max_stack) {
			slot = quiver2_slot;
			equip_obj = quiver2_obj;
			combine = true;
		} else if (quiver1_obj && quiver2_obj) {
			/* Ask for arrow set to replace */
			if (cmd_get_item(cmd, "replace", &equip_obj,
					/* Prompt */ "Replace which set of arrows? ",
					/* Error  */ "Error in do_cmd_wield(), please report.",
					/* Filter */ tval_is_ammo,
					/* Choice */ USE_EQUIP) != CMD_OK) {
				return;
			}
			slot = equipped_item_slot(player->body, equip_obj);
		} else {
			slot = (quiver1_obj) ? quiver2_slot : quiver1_slot;
			equip_obj = NULL;
			assert(!slot_object(player, slot));
		}
	} else {
		slot = wield_slot(obj);
		equip_obj = slot_object(player, slot);
	}

	/* Usually if the slot is taken we'll just replace the item in the slot,
	 * but for rings we need to ask the user which slot they actually
	 * want to replace */
	if (equip_obj && tval_is_ring(obj)) {
		if (cmd_get_item(cmd, "replace", &equip_obj,
						 /* Prompt */ "Replace which ring? ",
						 /* Error  */ "Error in do_cmd_wield(), please report.",
						 /* Filter */ tval_is_ring,
						 /* Choice */ USE_EQUIP) != CMD_OK)
			return;

		/* Change slot if necessary */
		slot = equipped_item_slot(player->body, equip_obj);
	}

	/* Ask about two weapon fighting if necessary */
	for (ability = obj->abilities; ability; ability = ability->next) {
		if (streq(ability->name, "Two Weapon Fighting") &&
			object_is_known(obj)) {
			two_weapon = true;
		}
	}
	if ((player_active_ability(player, "Two Weapon Fighting") || two_weapon) && 
	    tval_is_melee_weapon(obj)) {
		if (!of_has(obj->flags, OF_TWO_HANDED) &&
			!of_has(obj->flags, OF_HAND_AND_A_HALF)) {
			if (get_check("Do you wish to wield it in your off-hand? ")) {
				slot = shield_slot;
				equip_obj = slot_object(player, slot);
			}
		}
	}

	/* Prevent wielding into a cursed slot */
	if (equip_obj && object_is_cursed(equip_obj)) {
		object_desc(o_name, sizeof(o_name), equip_obj, ODESC_BASE,
			player);
		msg("You cannot bear to give up the %s you are %s.", o_name,
			equip_describe(player, slot));
		return;
	}

	/* Deal with wielding of two-handed weapons when already using a shield */
	if (of_has(obj->flags, OF_TWO_HANDED) && slot_object(player, shield_slot)) {
		bool shield = tval_is_shield(slot_object(player, shield_slot));
		const char *thing = shield ? "shield" : "off-hand weapon";
		if (object_is_cursed(slot_object(player, shield_slot))) {
			msg("You would need to remove your %s, but cannot bear to part with it.", thing);

			/* Cancel the command */
			return;
		}

		/* Warn about dropping item in left hand */
		if (!object_is_carried(player, obj) && pack_is_full()) {
			/* Flush input */
			event_signal(EVENT_INPUT_FLUSH);

			if (shield) {
				if (!get_check("This would require removing (and dropping) your shield. Proceed? ")) {
					/* Cancel the command */
					return;
				}
			} else {
				msg("This would require removing (and dropping) your %s.", thing);
				if (!get_check("Proceed? ")) {
					/* Cancel the command */
					return;
				}
			}
		}
	}

	/* Deal with wielding of shield or second weapon when already wielding
	 * a two handed weapon */
	if ((slot == shield_slot) && weapon
			&& of_has(weapon->flags, OF_TWO_HANDED)) {
		if (object_is_cursed(weapon)) {
			msg("You would need to put down your weapon, but cannot bear to part with it.");

			/* Cancel the command */
			return;
		}

		/* Warn about dropping item in left hand */
		if (!object_is_carried(player, obj) && pack_is_full()) {
			/* Flush input */
			event_signal(EVENT_INPUT_FLUSH);

			msg("This would require removing (and dropping) your weapon.");
			if (!get_check("Proceed? ")) {
				/* Cancel the command */
				return;
			}
		}
	}

	/* If the slot is open, wield and be done */
	if (!equip_obj) {
		inven_wield(obj, slot);
		if (from_floor) break_truce(player, false);
		return;
	}

	/* "!t" checks for taking off */
	n = check_for_inscrip(equip_obj, "!t");
	while (n--) {
		/* Prompt */
		object_desc(o_name, sizeof(o_name), equip_obj,
			ODESC_PREFIX | ODESC_FULL, player);
		
		/* Forget it */
		if (!get_check(format("Really take off %s? ", o_name))) return;
	}

	/* Replacing an equipped cursed item requires special measures. */
	if (handle_stickied_removal(player, equip_obj)) {
		return;
	}

	if (combine) {
		/*
		 * At most, only want as many as can be merged into the wielded
		 * stack.
		 */
		int quantity = MIN(obj->number, equip_obj->kind->base->max_stack
			- equip_obj->number);
		struct object *wielded;
		bool dummy = false;

		/*
		 * By the tests that set combine earlier, should have at least
		 * one to merge.
		 */
		assert(quantity);
		if (object_is_carried(player, obj)) {
			wielded = gear_object_for_use(player, obj, quantity,
				false, &dummy);
			object_absorb(equip_obj, wielded);
		} else {
			/*
			 * Limit the quantity by the player's weight limit.
			 * By the prior check on the weight limit, the quantity
			 * will be at least one.
			 */
			quantity = MIN(quantity, inven_carry_num(player, obj));
			assert(quantity);

			wielded = floor_object_for_use(player, obj, quantity,
				false, &dummy);
			inven_carry(player, wielded, true, false);
		}

		/* Take a turn */
		player->upkeep->energy_use = z_info->move_energy;

		/* Store the action type */
		player->previous_action[0] = ACTION_MISC;

		/* Describe the result */
		msg("You combine them with some that are already in your quiver.");
		object_desc(o_name, sizeof(o_name), equip_obj,
			ODESC_PREFIX | ODESC_FULL, player);
		msgt(MSG_WIELD, "In your quiver you have %s (%c).", o_name,
			gear_to_label(player, equip_obj));
		player->upkeep->update |= (PU_BONUS | PU_INVEN);
		player->upkeep->redraw |= (PR_INVEN | PR_EQUIP);
	} else {
		inven_takeoff(equip_obj);
		/*
		 * Need to handle possible pack overflow if wielding from the
		 * floor.  Do not want to call combine_pack() if wielding from
		 * the pack because that could leave obj dangling if it combined
		 * with the taken off item.
		 */
		if (!object_is_carried(player, obj)) {
			combine_pack(player);
			pack_overflow(equip_obj);
		}
		inven_wield(obj, slot);
	}

	/* Wielding from the floor breaks the truce */
	if (from_floor) break_truce(player, false);
}

/**
 * Drop an item
 */
void do_cmd_drop(struct command *cmd)
{
	int amt;
	struct object *obj;

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Drop which item?",
			/* Error  */ "You have nothing to drop.",
			/* Filter */ NULL,
			/* Choice */ USE_EQUIP | USE_INVEN | USE_QUIVER) != CMD_OK)
		return;

	/* Cannot remove equipped stickied items without special measures. */
	if (handle_stickied_removal(player, obj)) {
		return;
	}

	if (cmd_get_quantity(cmd, "quantity", &amt, obj->number) != CMD_OK)
		return;

	player->upkeep->dropped_kind = obj->kind;
	inven_drop(obj, amt);
	player->upkeep->energy_use = z_info->move_energy;

	/* Store the action type */
	player->previous_action[0] = ACTION_MISC;
}

/**
 * ------------------------------------------------------------------------
 * Using items the traditional way
 * ------------------------------------------------------------------------
 */

enum use {
	USE_CHARGE,
	USE_VOICE,
	USE_SINGLE
};

/**
 * Use an object the right way.
 */
static void use_aux(struct command *cmd, struct object *obj, enum use use,
					int snd, bool allow_vertical)
{
	struct effect *effect = object_effect(obj);
	bool from_floor = !object_is_carried(player, obj);
	bool can_use = true;
	bool was_aware;
	bool known_aim = false;
	bool none_left = false;
	int dir = 5;

	/* Get arguments */
	if (cmd_get_arg_item(cmd, "item", &obj) != CMD_OK) assert(0);

	was_aware = object_flavor_is_aware(obj);

	/* Determine whether we know an item needs to be be aimed */
	if (tval_is_horn(obj) || was_aware) {
		known_aim = true;
	}

	/* A staff known to be empty is refused without taking a turn */
	if ((use == USE_CHARGE) && (obj->notice & OBJ_NOTICE_EMPTY)) {
		msg("The staff has no charges left.");
		return;
	}

	/* A horn needs breath before it is aimed */
	if ((use == USE_VOICE) && (player->csp <
			(player_active_ability(player, "Channeling") ? 10 : 20))) {
		event_signal(EVENT_INPUT_FLUSH);
		msg("You are out of breath.");
		return;
	}

	if (obj_needs_aim(obj)) {
		/* Unknown things with no obvious aim get a random direction */
		if (!known_aim) {
			dir = ddd[randint0(8)];
		} else if (cmd_get_target(cmd, "target", &dir, 0, allow_vertical)
				   != CMD_OK) {
			return;
		}

		/* Confusion wrecks aim */
		player_confuse_aim(player, &dir);
	}

	/* Track the object used */
	track_object(player->upkeep, obj);

	/* Verify effect */
	assert(effect);

	/* Check voice */
	if (use == USE_VOICE) {
		int voice_cost = player_active_ability(player, "Channeling") ? 10 : 20;

		msg("You sound a loud note on the horn.");
		player->csp -= voice_cost;
		player->upkeep->redraw |= PR_MANA;
	}

	/* Check for use if necessary */
	if (use == USE_CHARGE) {
		can_use = check_devices(obj);
	}

	/* Execute the effect */
	if (can_use) {
		bool ident = false, deduct_before, used;
		struct object *work_obj;

		/* Herbs are chocolate eggs at Easter */
		if (tval_is_herb(obj) && easter_time()) {
			msg("You unwrap the foil and eat the chocolate egg.");
			msg("It is delicious!");
		}

		/* Sound and/or message */
		if (obj->kind->effect_msg) {
			msgt(snd, "%s", obj->kind->effect_msg);
		} else {
			/* Make a noise! */
			sound(snd);
		}

		/*
		 * If the object is on the floor, tentatively deduct the
		 * amount used - the effect could leave the object inaccessible
		 * making it difficult to do after a successful use.  For the
		 * same reason, get a copy of the object to use for propagating
		 * knowledge and messaging (also do so for items in the pack
		 * to keep later logic simpler).  Don't do the deduction for
		 * an object in the pack because the rearrangement of the
		 * pack, if using a stack of one single use item, can distract
		 * the player, see
		 * https://github.com/angband/angband/issues/5543 .
		 * If effects change so that the originating object can be
		 * destroyed even if in the pack, the deduction would have to
		 * be done here if the item is in the pack as well.
		 */
		if (from_floor) {
			if (use == USE_SINGLE) {
				deduct_before = true;
				work_obj = floor_object_for_use(player, obj, 1,
					false, &none_left);
			} else {
				if (use == USE_CHARGE) {
					deduct_before = true;
					/* Use a charge */
					obj->pval -= staff_charge_cost(player);
					obj->used++;
				} else {
					deduct_before = false;
				}
				work_obj = object_new();
				object_copy(work_obj, obj);
				work_obj->oidx = 0;
			}
		} else {
			deduct_before = false;
			work_obj = object_new();
			object_copy(work_obj, obj);
			work_obj->oidx = 0;
		}

		/* Do effect; use original not copy (proj. effect handling) */
		target_fix();
		used = effect_do(effect,
						 source_player(),
						 obj,
						 &ident,
						 was_aware,
						 dir,
						 cmd);
		target_release();

		/* Using a horn stops singing.  Eating or quaffing do not. */
		if (use == USE_VOICE) {
			player_change_song(player, NULL, false);
		}

		/* Using a staff or a horn breaks the truce */
		if (use != USE_SINGLE) {
			break_truce(player, false);
		}

		if (!used) {
			if (deduct_before) {
				/* Restore the tentative deduction. */
				if (use == USE_SINGLE) {
					/*
					 * Drop/stash copy to simplify
					 * subsequent logic.
					 */
					struct object *wcopy = object_new();

					object_copy(wcopy, work_obj);
					if (from_floor) {
						drop_near(cave, &wcopy, 0,
							player->grid, false,
							true);
					} else {
						inven_carry(player, wcopy,
							true, false);
					}
				} else if (use == USE_CHARGE) {
					obj->pval += staff_charge_cost(player);
					obj->used--;
				}
			}

			/*
			 * Quit if the item wasn't used and no knowledge was
			 * gained
			 */
			if ((use != USE_CHARGE) && (was_aware || !ident)) {
				object_delete(cave, &work_obj);
				/*
				 * Selection of effect's target may have
				 * triggered an update to windows while the
				 * tentative deduction was in effect; signal
				 * another update to remedy that.
				 */
				if (deduct_before) {
					assert(from_floor);
					player->upkeep->redraw |= (PR_OBJECT);
				}
				return;
			}
		}

		/* Increase knowledge */
		if (!was_aware && ident) {
			object_flavor_aware(player, work_obj);
		} else {
			object_flavor_tried(work_obj);
		}

		/*
		 * Use up or deduct charge if it wasn't done before.  For
		 * charges, also have to change work_obj since it is used
		 * for messaging.
		 */
		if (used) {
			/*
			 * Use up or deduct charge if it wasn't done before.
			 * For charges, also have to change work_obj since it
			 * is used for messaging.
			 */
			if (!deduct_before) {
				assert(!from_floor || use == USE_VOICE);
				if (use == USE_CHARGE) {
					obj->pval -= staff_charge_cost(player);
					obj->used++;
					work_obj->pval -= staff_charge_cost(player);
					work_obj->used++;
				} else if (use == USE_SINGLE) {
					struct object *used_obj =
						gear_object_for_use(player, obj,
							1, true, &none_left);

					object_delete(cave, &used_obj);
				}
			}

			/* Describe charges */
			if (use == USE_CHARGE && object_is_known(work_obj)) {
				if (from_floor) {
					floor_item_charges(work_obj);
				} else {
					inven_item_charges(work_obj);
				}
			}
		}

		/* Describe what is left of an item eaten or drunk from the floor */
		if (used && from_floor && use == USE_SINGLE &&
				!player->timed[TMD_BLIND]) {
			char o_name[80];
			int num = work_obj->number;

			work_obj->number = none_left ? 0 : obj->number;
			object_desc(o_name, sizeof(o_name), work_obj,
				ODESC_PREFIX | ODESC_FULL, player);
			work_obj->number = num;
			msg("You see %s.", o_name);
		}

		/* Offer to autoinscribe an unrecognised herb or potion */
		if (used && use == USE_SINGLE && !was_aware && !ident &&
				(tval_is_herb(work_obj) || tval_is_potion(work_obj))) {
			const char *what = tval_is_potion(work_obj) ? "potion" :
				(easter_time() ? "easter egg" : "herb");
			char prompt[80];

			strnfmt(prompt, sizeof(prompt),
				"Autoinscribe this %s type? ", what);
			if (get_check(prompt)) {
				char tmp[80] = "";
				const char *note = get_autoinscription(work_obj->kind,
					false);

				if (note) my_strcpy(tmp, note, sizeof(tmp));
				if (get_string("Autoinscription: ", tmp, sizeof(tmp))) {
					add_autoinscription(work_obj->kind->kidx,
						tmp[0] ? tmp : NULL, false);
					autoinscribe_dungeon(player);
					autoinscribe_pack(player);
				}
			}
		}

		/* Clean up created copy. */
		object_delete(cave, &work_obj);
	}

	/* Use the turn */
	player->upkeep->energy_use = z_info->move_energy;

	/* Store the action type */
	player->previous_action[0] = ACTION_MISC;
	
	/* Autoinscribe if we are guaranteed to still have any */
	if (!none_left && !from_floor)
		apply_autoinscription(player, obj);

	/* Mark as tried and redisplay */
	player->upkeep->notice |= (PN_COMBINE);
	player->upkeep->redraw |= (PR_INVEN | PR_EQUIP | PR_OBJECT);
}


/**
 * Use a staff 
 */
void do_cmd_use_staff(struct command *cmd)
{
	struct object *obj;

	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Use which staff? ",
			"You have no staves to use.",
			tval_is_staff,
			USE_INVEN | USE_FLOOR | SHOW_FAIL) != CMD_OK) return;

	use_aux(cmd, obj, USE_CHARGE, MSG_USE_STAFF, false);
}

/**
 * Blow a horn 
 */
void do_cmd_blow_horn(struct command *cmd)
{
	struct object *obj;

	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Blow which horn? ",
			"You have no horns to blow.",
			tval_is_horn,
			USE_INVEN | USE_FLOOR | SHOW_FAIL) != CMD_OK) return;

	use_aux(cmd, obj, USE_VOICE, MSG_ZAP_ROD, obj_allows_vertical_aim(obj));
}

/**
 * Eat some food 
 */
void do_cmd_eat_food(struct command *cmd)
{
	struct object *obj;

	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Eat which food? ",
			"You have no food to eat.",
			tval_is_edible,
			USE_INVEN | USE_FLOOR) != CMD_OK) return;

	use_aux(cmd, obj, USE_SINGLE, MSG_EAT, false);
}

/**
 * Quaff a potion 
 */
void do_cmd_quaff_potion(struct command *cmd)
{
	struct object *obj;

	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Quaff which potion? ",
			"You have no potions from which to quaff.",
			tval_is_potion,
			USE_INVEN | USE_FLOOR) != CMD_OK) return;

	use_aux(cmd, obj, USE_SINGLE, MSG_QUAFF, false);
}

/**
 * Use any usable item
 */
static bool refill_lamp(struct object *lamp, struct object *obj);
static bool combine_torches(struct object *torch, struct object *obj);

void do_cmd_use(struct command *cmd)
{
	struct object *obj;
	struct object *light = equipped_item_by_slot_name(player, "light");

	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Use which item? ",
			"You have no items use.",
			NULL,
			USE_EQUIP | USE_INVEN | USE_QUIVER | USE_FLOOR | SHOW_FAIL) != CMD_OK)
		return;

	if (tval_is_wearable(obj) || tval_is_ammo(obj) || tval_is_fuel(obj)) {
		/* Equipped items are taken off */
		if (object_is_equipped(player->body, obj)) {
			if (!obj_can_takeoff(obj)) {
				(void) handle_stickied_removal(player, obj);
			} else {
				do_cmd_takeoff(cmd);
			}
			return;
		}

		/* Possibly refuel the wielded light */
		if (tval_is_fuel(obj) || (light && (obj->kind == light->kind) &&
				!of_has(light->flags, OF_NO_FUEL))) {
			bool used;

			if (light && of_has(light->flags, OF_BURNS_OUT) &&
					!tval_is_fuel(obj)) {
				used = combine_torches(light, obj);
			} else if (light && of_has(light->flags, OF_TAKES_FUEL)) {
				used = refill_lamp(light, obj);
			} else {
				msg("That can only be used to refuel a wielded lantern.");
				return;
			}

			if (used) {
				/* Take a turn */
				player->upkeep->energy_use = z_info->move_energy;

				/* Store the action type */
				player->previous_action[0] = ACTION_MISC;
			}
			return;
		}

		/* The Iron Crown cannot be worn */
		if (obj->artifact == lookup_artifact_name("of Morgoth")) {
			msg("It is far too large to be worn.");
		} else {
			do_cmd_wield(cmd);
		}
	} else if (tval_is_note(obj)) {
		/* Notes have their own screen */
		return;
	} else if (tval_is_metal(obj)) {
		msg("To melt down pieces of mithril, take them to a forge and type (,).");
	} else if (tval_is_chest(obj)) {
		msg("You would need to put it down to open it.");
	} else if (tval_is_staff(obj)) {
		do_cmd_use_staff(cmd);
	} else if (tval_is_horn(obj)) {
		do_cmd_blow_horn(cmd);
	} else if (tval_is_potion(obj)) {
		do_cmd_quaff_potion(cmd);
	} else if (tval_is_edible(obj)) {
		do_cmd_eat_food(cmd);
	} else {
		msg("It has no use.");
	}
}


/**
 * ------------------------------------------------------------------------
 * Refuelling
 * ------------------------------------------------------------------------
 */

static bool refill_lamp(struct object *lamp, struct object *obj)
{
	int timeout = lamp->timeout + (obj->timeout ? obj->timeout : obj->pval);

	/* Message */
	if (timeout > z_info->fuel_lamp) {
		if (tval_is_light(obj)) {
			if (!get_check("Refueling from this lantern will waste some fuel. Proceed? ")) {
				return false;
			}
		} else if (!get_check("Refueling from this flask will waste some fuel. Proceed? ")) {
			return false;
		}
	}
	msg("You fuel your lamp.");

	/* Refuel */
	lamp->timeout = timeout;

	/* Comment */
	if (lamp->timeout >= z_info->fuel_lamp) {
		lamp->timeout = z_info->fuel_lamp;
		msg("Your lamp is full.");
	}

	/* Refilled from a lantern */
	if (of_has(obj->flags, OF_TAKES_FUEL)) {
		/* Unstack if necessary */
		if (obj->number > 1) {
			/* Obtain a local object, split */
			struct object *used = object_split(obj, 1);

			/* Remove fuel */
			used->timeout = 0;

			/* Carry or drop */
			if (object_is_carried(player, obj) && inven_carry_okay(used))
				inven_carry(player, used, true, true);
			else
				drop_near(cave, &used, 0, player->grid, false, true);
		} else {
			/* Empty a single lantern */
			obj->timeout = 0;
		}

		/* Combine the pack (later) */
		player->upkeep->notice |= (PN_COMBINE);

		/* Redraw stuff */
		player->upkeep->redraw |= (PR_INVEN);
	} else { /* Refilled from a flask */
		struct object *used;
		bool none_left = false;

		/* Decrease the item from the pack or the floor */
		if (object_is_carried(player, obj)) {
			used = gear_object_for_use(player, obj, 1, true, &none_left);
		} else {
			used = floor_object_for_use(player, obj, 1, true, &none_left);
		}
		object_delete(cave, &used);
	}

	/* Recalculate torch */
	player->upkeep->update |= (PU_TORCH);

	/* Redraw stuff */
	player->upkeep->redraw |= (PR_EQUIP);

	/* Get another chance to identify the light */
	ident_on_wield(player, lamp);
	return true;
}

static bool combine_torches(struct object *torch, struct object *obj)
{
	struct object *used;
	bool none_left = false;
	int timeout = torch->timeout + obj->timeout + 5;
	int max_fuel = obj_is_mallorn_torch(torch) ? z_info->fuel_mallorn :
		z_info->fuel_torch;

	/* Message */
	if ((timeout > max_fuel) && !get_check("Refueling from this torch will waste some fuel. Proceed? ")) {
		return false;
	}

	/* Refuel */
	torch->timeout = timeout;

	/* Message */
	msg("You combine the torches.");

	/* Comment */
	if (torch->timeout >= max_fuel) {
		torch->timeout = max_fuel;
		msg("Your torch is fully fueled.");
	} else {
		msg("Your torch glows more brightly.");
	}

	/* Decrease the item from the pack or the floor */
	if (object_is_carried(player, obj)) {
		used = gear_object_for_use(player, obj, 1, true, &none_left);
	} else {
		used = floor_object_for_use(player, obj, 1, true, &none_left);
	}
	object_delete(cave, &used);

	/* Combine the pack (later) */
	player->upkeep->notice |= (PN_COMBINE);

	/* Recalculate torch */
	player->upkeep->update |= (PU_TORCH);

	/* Redraw stuff */
	player->upkeep->redraw |= (PR_EQUIP | PR_INVEN);

	/* Get another chance to identify the light */
	ident_on_wield(player, torch);
	return true;
}


void do_cmd_refuel(struct command *cmd)
{
	struct object *light = equipped_item_by_slot_name(player, "light");
	struct object *obj;

	/* Check what we're wielding. */
	if (!light || !tval_is_light(light)) {
		msg("You are not wielding a light.");
		return;
	} else if (of_has(light->flags, OF_NO_FUEL)) {
		msg("Your light cannot be refueled.");
		return;
	}

	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Refuel with which fuel source? ",
			"You have nothing you can refuel with.",
			obj_can_refuel,
			USE_INVEN | USE_FLOOR | USE_QUIVER) != CMD_OK) return;

	if (of_has(light->flags, OF_TAKES_FUEL)) {
		if (!refill_lamp(light, obj)) return;
	} else if (of_has(light->flags, OF_BURNS_OUT)) {
		if (!combine_torches(light, obj)) return;
	} else {
		return;
	}

	/* Take a turn */
	player->upkeep->energy_use = z_info->move_energy;

	/* Store the action type */
	player->previous_action[0] = ACTION_MISC;
}

/*
 * Destroy an item
 */
void do_cmd_destroy(struct command *cmd)
{
	int amt;
	struct object *obj;
	struct object *weapon = equipped_item_by_slot_name(player, "weapon");

	/* Special case for prising Silmarils from the Iron Crown of Morgoth */
	obj = square_object(cave, player->grid);
	if (obj && (obj->artifact == lookup_artifact_name("of Morgoth")) &&
		obj->pval) {
		/* No weapon */
		if (!weapon) {
			msg("To prise a Silmaril from the crown, you would need to wield a weapon.");
		} else {
			/* Wielding a weapon */
			if (get_check("Will you try to prise a Silmaril from the Iron Crown? ")) {
				prise_silmaril(player);

				/* Take a turn */
				player->upkeep->energy_use = z_info->move_energy;

				/* Store the action type */
				player->previous_action[0] = ACTION_MISC;

				return;
			}
		}
	}


	/* Get an item */
	if (cmd_get_item(cmd, "item", &obj,
			"Destroy which item? ",
			"You have nothing to destroy.",
			NULL,
			USE_INVEN | USE_FLOOR) != CMD_OK) return;

	/* Special case for Iron Crown of Morgoth, if it has Silmarils left */
	if ((obj->artifact == lookup_artifact_name("of Morgoth")) && obj->pval) {
		if (object_is_carried(player, obj)) {
			msg("You would have to put it down first.");
		} else {
			/* No weapon */
			if (!weapon) {
				msg("To prise a Silmaril from the crown, you would need to wield a weapon.");
			} else {
				msg("You decide to try to prise out a Silmaril after all.");
				prise_silmaril(player);

				/* Take a turn */
				player->upkeep->energy_use = z_info->move_energy;

				/* Store the action type */
				player->previous_action[0] = ACTION_MISC;
			}
		}
		return;
	}

	if (cmd_get_quantity(cmd, "quantity", &amt, obj->number) != CMD_OK)
		return;

	if (object_is_carried(player, obj)) {
		if (!inven_destroy(obj, amt)) return;
	} else {
		if (!floor_destroy(obj, amt)) return;
	}

	/* Take a turn */
	player->upkeep->energy_use = z_info->move_energy;

	/* Store the action type */
	player->previous_action[0] = ACTION_MISC;
}


