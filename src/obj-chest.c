/**
 * \file obj-chest.c
 * \brief Encapsulation of chest-related functions
 *
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 * Copyright (c) 2012 Peter Denison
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
#include "combat.h"
#include "effects.h"
#include "game-input.h"
#include "init.h"
#include "mon-lore.h"
#include "obj-chest.h"
#include "obj-gear.h"
#include "obj-ignore.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-calcs.h"
#include "player-quest.h"
#include "player-timed.h"
#include "player-util.h"

/**
 * Chest traps are specified in the file chest_trap.txt.
 *
 * Chests are described by their pval as follows:
 * - pval of 0 is an empty chest
 * - pval of 1 is a locked chest with no traps
 * - pval > 1  is a trapped chest, with the pval serving as in index into
 *             the chest_trap_list[] array to determine which traps occur
 * - pval < 1  is a disarmed/unlocked chest; the disarming process is simply
 *             to negate the pval
 *
 * The chest pval also determines the difficulty of disarming the chest.
 * Currently the maximum difficulty is 60 (32 + 16 + 8 + 4); if more traps are
 * added to chest_trap.txt, the disarming calculation will need adjusting.
 */

struct chest_trap *chest_traps;

/**
 * Each chest has a certain set of traps, determined by pval
 * Each chest has a "pval" from 1 to the chest level (max 25)
 * If the "pval" is negative then the trap has been disarmed
 * The "pval" of a chest determines the quality of its treasure
 * Note that disarming a trap on a chest also removes the lock.
 */
const uint8_t chest_trap_list[] =
{
	0,					/* 0 == empty */
	(CHEST_GAS_CONF),
	(CHEST_GAS_CONF),
	(CHEST_GAS_STUN),
	0,
	(CHEST_GAS_STUN),
	(CHEST_GAS_POISON),
	(CHEST_GAS_POISON),
	0,
	(CHEST_NEEDLE_ENTRANCE),
	(CHEST_NEEDLE_ENTRANCE),
	(CHEST_NEEDLE_HALLU),
	0,
	(CHEST_NEEDLE_HALLU),
	(CHEST_NEEDLE_LOSE_STR),
	(CHEST_NEEDLE_LOSE_STR),
	0,
	(CHEST_GAS_CONF | CHEST_NEEDLE_HALLU),
	(CHEST_GAS_CONF | CHEST_NEEDLE_HALLU),
	(CHEST_GAS_STUN | CHEST_NEEDLE_LOSE_STR),
	0,
	(CHEST_GAS_STUN | CHEST_NEEDLE_LOSE_STR),
	(CHEST_GAS_POISON | CHEST_NEEDLE_ENTRANCE),
	(CHEST_GAS_POISON | CHEST_NEEDLE_ENTRANCE),
	0,
	(CHEST_GAS_POISON | CHEST_NEEDLE_ENTRANCE),			/* 25 == best */
};

/**
 * ------------------------------------------------------------------------
 * Parsing functions for chest_trap.txt and chest.txt
 * ------------------------------------------------------------------------ */
static enum parser_error parse_chest_trap_name(struct parser *p)
{
    const char *name = parser_getstr(p, "name");
    struct chest_trap *h = parser_priv(p);
    struct chest_trap *t = mem_zalloc(sizeof *t);

	/* Order the traps correctly and set the flag */
	if (h) {
		h->next = t;
		t->flag = h->flag ? h->flag * 2 : 1;
	} else {
		chest_traps = t;
	}
    t->name = string_make(name);
    parser_setpriv(p, t);
    return PARSE_ERROR_NONE;
}

static enum parser_error parse_chest_trap_effect(struct parser *p) {
    struct chest_trap *t = parser_priv(p);
	struct effect *effect;
	struct effect *new_effect = mem_zalloc(sizeof(*new_effect));

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;

	/* Go to the next vacant effect and set it to the new one  */
	if (t->effect) {
		effect = t->effect;
		while (effect->next)
			effect = effect->next;
		effect->next = new_effect;
	} else
		t->effect = new_effect;

	/* Fill in the detail */
	return grab_effect_data(p, new_effect);
}

static enum parser_error parse_chest_trap_dice(struct parser *p) {
	struct chest_trap *t = parser_priv(p);
	dice_t *dice = NULL;
	struct effect *effect = t->effect;
	const char *string = NULL;

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;

	/* If there is no effect, assume that this is human and not parser error. */
	if (effect == NULL)
		return PARSE_ERROR_NONE;

	while (effect->next) effect = effect->next;

	dice = dice_new();

	if (dice == NULL)
		return PARSE_ERROR_INVALID_DICE;

	string = parser_getstr(p, "dice");

	if (dice_parse_string(dice, string)) {
		effect->dice = dice;
	}
	else {
		dice_free(dice);
		return PARSE_ERROR_INVALID_DICE;
	}

	return PARSE_ERROR_NONE;
}

static enum parser_error parse_chest_trap_msg(struct parser *p) {
    struct chest_trap *t = parser_priv(p);

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;
    t->msg = string_append(t->msg, parser_getstr(p, "text"));
    return PARSE_ERROR_NONE;
}

static enum parser_error parse_chest_trap_msg_save(struct parser *p) {
    struct chest_trap *t = parser_priv(p);

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;
    t->msg_save = string_append(t->msg_save, parser_getstr(p, "text"));
    return PARSE_ERROR_NONE;
}

static enum parser_error parse_chest_trap_msg_bad(struct parser *p) {
    struct chest_trap *t = parser_priv(p);

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;
    t->msg_bad = string_append(t->msg_bad, parser_getstr(p, "text"));
    return PARSE_ERROR_NONE;
}

static enum parser_error parse_chest_trap_msg_resist(struct parser *p) {
    struct chest_trap *t = parser_priv(p);

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;
    t->msg_resist = string_append(t->msg_resist, parser_getstr(p, "text"));
    return PARSE_ERROR_NONE;
}

static enum parser_error parse_chest_trap_msg_death(struct parser *p) {
    struct chest_trap *t = parser_priv(p);

	if (!t)
		return PARSE_ERROR_MISSING_RECORD_HEADER;
    t->msg_death = string_append(t->msg_death, parser_getstr(p, "text"));
    return PARSE_ERROR_NONE;
}

struct parser *init_parse_chest_trap(void) {
    struct parser *p = parser_new();
    parser_setpriv(p, NULL);
    parser_reg(p, "name str name", parse_chest_trap_name);
	parser_reg(p, "effect sym eff ?sym type ?int radius ?int other", parse_chest_trap_effect);
	parser_reg(p, "dice str dice", parse_chest_trap_dice);
	parser_reg(p, "msg str text", parse_chest_trap_msg);
	parser_reg(p, "msg-save str text", parse_chest_trap_msg_save);
	parser_reg(p, "msg-bad str text", parse_chest_trap_msg_bad);
	parser_reg(p, "msg-resist str text", parse_chest_trap_msg_resist);
	parser_reg(p, "msg-death str text", parse_chest_trap_msg_death);
    return p;
}

static errr run_parse_chest_trap(struct parser *p) {
    return parse_file_quit_not_found(p, "chest_trap");
}

static errr finish_parse_chest_trap(struct parser *p) {
	parser_destroy(p);
	return 0;
}

static void cleanup_chest_trap(void)
{
	struct chest_trap *trap = chest_traps;
	while (trap) {
		struct chest_trap *old = trap;
		string_free(trap->name);
		string_free(trap->msg);
		string_free(trap->msg_save);
		string_free(trap->msg_bad);
		string_free(trap->msg_resist);
		string_free(trap->msg_death);
		free_effect(trap->effect);
		trap = trap->next;
		mem_free(old);
	}
}

struct file_parser chest_trap_parser = {
    "chest_trap",
    init_parse_chest_trap,
    run_parse_chest_trap,
    finish_parse_chest_trap,
    cleanup_chest_trap
};

/**
 * ------------------------------------------------------------------------
 * Chest trap information
 * ------------------------------------------------------------------------ */
/**
 * The name of a chest trap
 */
const char *chest_trap_name(const struct object *obj)
{
	int16_t trap_value = obj->pval;

	/* Non-zero value means there either were or are still traps */
	if (trap_value < 0) {
		return chest_trap_list[-trap_value] ? "disarmed" : "unlocked";
	} else if (trap_value > 0) {
		struct chest_trap *trap = chest_traps, *found = NULL;
		uint8_t flags = chest_trap_list[trap_value];
		while (trap) {
			if (trap->flag && (flags & trap->flag)) {
				if (found) {
					return "Multiple Traps";
				}
				found = trap;
			}
			trap = trap->next;
		}
		if (found) {
			return found->name;
		}

		/* No traps: the "locked" record */
		return chest_traps->name;
	}

	return "empty";
}

/**
 * Determine if a chest is trapped
 */
bool is_trapped_chest(const struct object *obj)
{
	if (!tval_is_chest(obj))
		return false;

	/* Disarmed or opened chests are not trapped */
	if (obj->pval <= 0)
		return false;

	/* Some chests simply don't have traps */
	return chest_trap_list[obj->pval] != 0;
}


/**
 * Determine if a chest is locked or trapped
 */
bool is_locked_chest(const struct object *obj)
{
	if (!tval_is_chest(obj))
		return false;

	/* Disarmed or opened chests are not locked */
	return (obj->pval > 0);
}

/**
 * ------------------------------------------------------------------------
 * Chest trap actions
 * ------------------------------------------------------------------------ */
/**
 * Unlock a chest
 */
void unlock_chest(struct object *obj)
{
	obj->pval = (0 - obj->pval);
}

/**
 * Determine if a grid contains a chest matching the query type, and
 * return a pointer to the first such chest
 */
struct object *chest_check(const struct player *p, struct loc grid,
		enum chest_query check_type)
{
	struct object *obj;

	/* Scan all objects in the grid */
	for (obj = square_object(cave, grid); obj; obj = obj->next) {
		/* Ignore if requested */
		if (ignore_item_ok(p, obj)) continue;

		/* Check for chests */
		switch (check_type) {
		case CHEST_ANY:
			if (tval_is_chest(obj))
				return obj;
			break;
		case CHEST_OPENABLE:
			if (tval_is_chest(obj) && (obj->pval != 0))
				return obj;
			break;
		case CHEST_TRAPPED:
			if (is_trapped_chest(obj) && object_is_known(obj))
				return obj;
			break;
		}
	}

	/* No chest */
	return NULL;
}


/**
 * Return the number of grids holding a chests around (or under) the character.
 * If requested, count only trapped chests.
 */
int count_chests(struct loc *grid, enum chest_query check_type)
{
	int d, count;

	/* Count how many matches */
	count = 0;

	/* Check around (and under) the character */
	for (d = 0; d < 9; d++) {
		/* Extract adjacent (legal) location */
		struct loc grid1 = loc_sum(player->grid, ddgrid_ddd[d]);

		/* No (visible) chest is there */
		if (!chest_check(player, grid1, check_type)) continue;

		/* Count it */
		++count;

		/* Remember the location of the last chest found */
		*grid = grid1;
	}

	/* All done */
	return count;
}


/**
 * Choose the theme for a chest
 */
static struct drop *choose_chest_contents(void)
{
	struct drop *theme;
	int pick, count = 0;

	/* Count the possible themes */
	for (theme = drops; theme; theme = theme->next) {
		if (theme->chest) count++;
	}

	/* Pick one at random, find it */
	pick = randint0(count);
	for (theme = drops; theme; theme = theme->next) {
		if (theme->chest) count--;
		if (count == pick) break;
	}
	assert(theme);
	return theme;
}

/**
 * Allocate objects upon opening a chest
 *
 * Disperse treasures from the given chest, centered at (x,y).
 *
 * Small chests get 2-3 objects, large chests get 4.
 *
 * Judgment of size and construction of chests is currently made from the name.
 */
static void chest_death(struct loc grid, struct object *chest)
{
	int number = 1, level;
	struct drop *theme;
	bool generated_an_item = false;

	/* Zero pval means empty chest */
	if (!chest->pval)
		return;

	/* Determine how much to drop (see above) */
	if (strstr(chest->kind->name, "Small")) {
		number = rand_range(2, 3);
	} else if (strstr(chest->kind->name, "Large")) {
		number = 4;
	} else if (strstr(chest->kind->name, "present")) {
		number = 1;
	}

	/* Drop some objects (non-chests) */
	level = ABS(chest->pval);
	/* Sil-Q's present has no theme (xtra1 is never set for it, birth.c) */
	theme = strstr(chest->kind->name, "present") ? NULL : choose_chest_contents();
	set_local_loot_generation(true);
	while (number > 0) {
		int quality = randint1(level);
		struct object *treasure = NULL;
		bool good = false, great = false;
		int tries = 0;

		/* Determine quality */
		if (strstr(chest->kind->name, "steel")) {
			quality += 5;
		} else if (strstr(chest->kind->name, "jewelled")) {
			quality += 10;
		} else if (strstr(chest->kind->name, "present")) {
			quality += 20;
		}

		/* Decide if object is good, great or both */
		if (quality > 10) {
			if (quality <= 15) {
				good = true;
			} else if (quality <= 20) {
				great = true;
			} else {
				good = true;
				great = true;
			}
		}

		/* Make the object, giving up after 100 tries; chests can't hold chests */
		while (!treasure && (tries++ < 100)) {
			treasure = make_object(cave, level, good, great, theme);
			if (treasure && tval_is_chest(treasure)) {
				object_delete(cave, &treasure);
			}
		}
		number--;
		if (!treasure)
			continue;

		treasure->origin = ORIGIN_CHEST;
		treasure->origin_depth = chest->origin_depth;
		drop_near(cave, &treasure, 0, grid, true, false);
		generated_an_item = true;
	}
	set_local_loot_generation(false);

	/* Chest is now empty, and known */
	chest->pval = 0;
	object_know(chest);
	if (!generated_an_item) {
		msg("The chest is empty.");
	}
}


/**
 * Chests have traps too.
 */
static void chest_trap(struct object *obj)
{
	/* Needles go off before gases */
	static const uint8_t trap_order[] = {
		CHEST_NEEDLE_HALLU, CHEST_NEEDLE_ENTRANCE, CHEST_NEEDLE_LOSE_STR,
		CHEST_GAS_CONF, CHEST_GAS_STUN, CHEST_GAS_POISON
	};
	uint8_t flags; 
	struct chest_trap *trap;
	bool ident = false;
	size_t i;

	/* Ignore disarmed chests */
	if (obj->pval <= 0) return;

	/* Get the flags */
	assert(obj->pval < (int) N_ELEMENTS(chest_trap_list));
	flags = chest_trap_list[obj->pval];

	/* Apply trap effects */
	for (i = 0; i < N_ELEMENTS(trap_order); i++) {
		for (trap = chest_traps; trap; trap = trap->next) {
			if (trap->flag == trap_order[i]) break;
		}
		if (trap && (flags & trap->flag)) {
			bool save = false;
			if (trap->msg_save) {
				int difficulty = player->state.stat_use[STAT_DEX] * 2;
				if (skill_check(source_none(), 2, difficulty, source_player())
					<= 0) {
					save = true;
				}
			}
			if (save) {
				msg(trap->msg_save);
			} else {
				if (trap->msg) {
					msg(trap->msg);
				}
				if (trap->effect) {
					struct effect *effect = trap->effect;
					bool resisted = false;

					/* A leading check decides whether the trap takes hold */
					if (effect->index == EF_TIMED_INC_CHECK) {
						resisted = !player_inc_check(player, effect->subtype,
							false);
						effect = effect->next;
					}
					if (resisted) {
						if (trap->msg_resist) {
							msg(trap->msg_resist);
						}
					} else {
						if (trap->msg_bad) {
							msg(trap->msg_bad);
						}
						if (effect) {
							effect_do(effect, source_chest_trap(trap), obj,
								&ident, false, DIR_NONE, NULL);
						}
					}
				}
			}
			if (trap->destroy) {
				obj->pval = 0;
				break;
			}
		}
	}
}


/**
 * Attempt to open the given chest at the given location
 *
 * Assume there is no monster blocking the destination
 *
 * Returns true if repeated commands may continue
 */
bool do_cmd_open_chest(struct loc grid, struct object *obj)
{
	bool flag = true;
	bool more = false;

	/* Attempt to unlock it */
	if (obj->pval > 0) {
		/* Get the score in favour (=perception) */
		int score = player->state.skill_use[SKILL_PERCEPTION];

		/* Determine trap power based on the chest pval (power is 1--7) */
		int power = 1 + (obj->pval / 4);

		/* Base difficulty is the lock power + 5 */
		int difficulty = power + 5;

		/* Assume locked, and thus not open */
		flag = false;

		/* Penalize some conditions */
		if (player->timed[TMD_BLIND] || no_light(player) ||
			player->timed[TMD_IMAGE]) {
			difficulty += 5;
		}
		if (player->timed[TMD_CONFUSED]) {
			difficulty += 5;
		}

		/* Success -- May still have traps */
		if (skill_check(source_player(), score, difficulty, source_none()) > 0){
			msg("You have picked the lock.");
			flag = true;
		} else {
			/* We may continue repeating */
			more = true;
			event_signal(EVENT_INPUT_FLUSH);
			msgt(MSG_LOCKPICK_FAIL, "You failed to pick the lock.");
		}
	}

	/* Allowed to open */
	if (flag) {
		/* Apply chest traps, if any and player is not trapsafe */
		chest_trap(obj);

		/* Let the Chest drop items */
		chest_death(grid, obj);

		/* Squelch the chest if the option calls for it */
		if (OPT(player, squelch_opened_chests)) {
			square_delete_object(cave, grid, obj, true, true);
			msg("Chest squelched after it was opened.");
			return more;
		}
	}

	/* Redraw chest, to be on the safe side (it may have been ignored) */
	square_light_spot(cave, grid);

	/* Result */
	return (more);
}


/**
 * Attempt to disarm the chest at the given location
 * Assume there is no monster blocking the destination
 *
 * Returns true if repeated commands may continue
 */
bool do_cmd_disarm_chest(struct object *obj)
{
	int result;
	bool more = false;

	/* Get the score in favour (=perception) */
	int score = player->state.skill_use[SKILL_PERCEPTION];

	/* Determine trap power (= difficulty; power is 1--7) */
	int difficulty = 1 + (obj->pval / 4);

	/* Penalize some conditions */
	if (player->timed[TMD_BLIND] || no_light(player) ||
		player->timed[TMD_IMAGE]) {
		difficulty += 5;
	}
	if (player->timed[TMD_CONFUSED]) {
		difficulty += 5;
	}

	/* Perform the check */
	result = skill_check(source_player(), score, difficulty, source_none());

	/* Must find the trap first. */
	if (!object_is_known(obj) || ignore_item_ok(player, obj)) {
		msg("You don't see any traps.");
	} else if (!is_trapped_chest(obj)) {
		/* Already disarmed/unlocked or no traps */
		msg("The chest is not trapped.");
	} else if (result > 0) {
		/* Success */
		msgt(MSG_DISARM, "You have disarmed the chest.");
		obj->pval = (0 - obj->pval);
	} else if (result > -3) {
		/* Failure -- Keep trying */
		more = true;
		event_signal(EVENT_INPUT_FLUSH);
		msg("You failed to disarm the chest.");
	} else {
		/* Failure -- Set off the trap */
		msg("You set off a trap!");
		chest_trap(obj);
	}

	/* Result */
	return more;
}


/**
 * ------------------------------------------------------------------------
 * Skeletons
 * ------------------------------------------------------------------------ */
/**
 * Make a poor object for a skeleton: an arrow, a used torch, a cloak, some
 * meat or a damaged item
 */
static struct object *make_poor_quality_object(void)
{
	struct object *obj = NULL;
	struct object_kind *kind = NULL;
	int roll = randint1(5);

	if (roll == 1) {
		kind = lookup_kind(TV_ARROW, lookup_sval(TV_ARROW, "Arrow"));
	} else if (roll == 2) {
		kind = lookup_kind(TV_LIGHT, lookup_sval(TV_LIGHT, "Wooden Torch"));
	} else if (roll == 3) {
		kind = lookup_kind(TV_CLOAK, lookup_sval(TV_CLOAK, "Cloak"));
	} else if (roll == 4) {
		kind = lookup_kind(TV_FOOD, lookup_sval(TV_FOOD,
			"Strip of Dried Meat"));
	}

	if (kind) {
		obj = object_new();
		object_prep(obj, kind, player->depth, RANDOMISE);
		if (roll == 2) {
			obj->timeout = rand_range(400, 800);
		}
	} else {
		obj = make_object(cave, player->depth, false, false,
			lookup_drop("damaged"));
	}

	if (obj) {
		object_know(obj);
	}
	return obj;
}

/**
 * Search a skeleton for anything useful
 */
void search_skeleton(struct object *skeleton)
{
	struct object *find = NULL;
	int roll = 0;

	/* Searched already */
	if (!skeleton->pval) return;

	/* Elves carried better things than men, and orcs only rubbish */
	if (skeleton->sval == lookup_sval(TV_USELESS, "Elf Skeleton")) {
		roll = randint1(10);
	} else if (skeleton->sval == lookup_sval(TV_USELESS, "Human Skeleton")) {
		roll = randint1(10) + 5;
	} else if (skeleton->sval == lookup_sval(TV_USELESS, "Orc Skeleton")) {
		roll = 10;
	}

	set_local_loot_generation(true);
	if ((roll >= 1) && (roll <= 4)) {
		find = object_new();
		object_prep(find, lookup_kind(TV_LIGHT,
			lookup_sval(TV_LIGHT, "Mallorn Torch")), player->depth,
			RANDOMISE);
		find->timeout = rand_range(20, 50);
	} else if (roll == 5) {
		find = make_object(cave, player->depth, false, false,
			lookup_drop("bow"));
	} else if (roll == 6) {
		find = make_object(cave, player->depth, false, false,
			lookup_drop("cloak"));
	} else if (roll == 7) {
		find = make_object(cave, player->depth, false, false,
			lookup_drop("boots"));
	} else if (roll == 8) {
		find = make_object(cave, player->depth, false, false,
			lookup_drop("weapon"));
	} else if (roll == 9) {
		find = make_object(cave, player->depth, false, false,
			lookup_drop("gloves"));
	} else {
		find = make_poor_quality_object();
	}
	set_local_loot_generation(false);

	skeleton->pval = 0;

	if (!find) {
		msg("You failed to find anything among the bones.");
		return;
	}

	msg("You find something among the bones!");
	if (tval_is_ammo(find)) {
		find->number = randint1(4) + 2;
		msg("You gather up %d arrows.", find->number);
	} else {
		find->number = 1;
	}
	find->origin = ORIGIN_SKELETON;
	find->origin_depth = convert_depth_to_origin(player->depth);

	/* Carry it; a full pack overflows as usual */
	inven_carry(player, find, true, true);

	/* Break the truce if creatures see */
	break_truce(player, false);
}
