/**
 * \file player-attack.c
 * \brief Attacks (both throwing and melee) by the player
 *
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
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
#include "cmds.h"
#include "effects.h"
#include "game-event.h"
#include "game-input.h"
#include "generate.h"
#include "init.h"
#include "mon-attack.h"
#include "mon-calcs.h"
#include "mon-desc.h"
#include "mon-lore.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-msg.h"
#include "mon-predicate.h"
#include "mon-timed.h"
#include "mon-util.h"
#include "monster.h"
#include "obj-desc.h"
#include "obj-gear.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-slays.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-calcs.h"
#include "player-history.h"
#include "player-quest.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"
#include "songs.h"
#include "target.h"

/**
 * ------------------------------------------------------------------------
 * Ability-based attack functions
 * ------------------------------------------------------------------------ */
/**
 * Determines whether an attack is one of the player's own attacks, rather
 * than one made in the opponents' turns
 */
static bool is_normal_attack(int attack_type)
{
	return (attack_type == ATT_MAIN) || (attack_type == ATT_FLANKING) ||
		(attack_type == ATT_CONTROLLED_RETREAT) ||
		(attack_type == ATT_IMPALE);
}

/**
 * Would attacking this monster break a sworn, unbroken Oath of Mercy?
 */
bool player_merciless_attack(const struct player *p,
							 const struct monster *mon)
{
	return player_oath_kept(p, OATH_MERCY) &&
		(rf_has(mon->race->flags, RF_MAN) ||
		 rf_has(mon->race->flags, RF_ELF));
}

/**
 * Check whether the player wants to break an Oath of Mercy to attack this
 * monster; returns true if the attack should be abandoned
 */
bool player_abort_for_mercy(const struct player *p,
							const struct monster *mon)
{
	/* Unseen enemies are okay to kill */
	if (!monster_is_visible(mon)) return false;

	if (player_merciless_attack(p, mon) &&
		!get_check("Are you sure you wish to break your oath? ")) {
		return true;
	}

	return false;
}

/**
 * Damaging a visible Man or Elf breaks the Oath of Mercy, and rules it out
 * if it has not been sworn
 */
void player_break_mercy_oath(struct player *p, const struct monster *mon,
							 int damage)
{
	/* Unseen enemies are okay to kill */
	if (!monster_is_visible(mon)) return;

	if ((damage > 0) && (rf_has(mon->race->flags, RF_MAN) ||
						 rf_has(mon->race->flags, RF_ELF))) {
		if (player_merciless_attack(p, mon)) {
			msg("You break your oath of mercy.");
			history_add(p, "Broke your oath", HIST_GENERIC);
		}
		player_set_oath_broken(p, OATH_MERCY);
	}
}

/**
 *  Determines whether an attack is a charge attack
 */
static bool valid_charge(struct player *p, struct loc grid, int attack_type)
{
	int d, i;
	
	int delta_y = grid.y - p->grid.y;
	int delta_x = grid.x - p->grid.x;
	
	/* Only an adjacent target (not the further monster of an impale) can
	 * be charged */
	if (player_active_ability(p, "Charge") && (p->state.speed > 1) &&
	    is_normal_attack(attack_type) && (ABS(delta_y) <= 1) &&
		(ABS(delta_x) <= 1)) {
		/* Try all three directions */
		for (i = -1; i <= 1; i++) {
			d = cycle[chome[dir_from_delta(delta_y, delta_x)] + i];
						
			if (p->previous_action[1] == d) {
				return true;
			}		
		}
	}
	
	return false;
}

/**
 * Frightens every monster in line of sight and fire with a projection of
 * fear at the player's Will, without describing the effect on each one;
 * returns true if the player noticed any of it.
 */
static bool formidable_daunt(struct player *p)
{
	int i;
	int flg = PROJECT_JUMP | PROJECT_KILL | PROJECT_HIDE | PROJECT_SILENT;
	bool obvious = false;

	for (i = 1; i < cave_monster_max(cave); i++) {
		struct monster *mon = cave_monster(cave, i);

		/* Skip dead monsters */
		if (!mon->race) continue;

		/* Require line of fire and line of sight */
		if (!square_isfire(cave, mon->grid)) continue;
		if (!los(cave, p->grid, mon->grid)) continue;

		/* Jump directly to the monster */
		if (project(source_player(), 0, mon->grid, 0, 0,
					p->state.skill_use[SKILL_WILL], PROJ_FEAR, flg, 0, 0,
					NULL)) {
			obvious = true;
		}
	}

	return obvious;
}

/**
 * Attacks a new monster with 'follow through' if applicable
 */
static void possible_follow_through(struct player *p, struct loc grid,
									int attack_type)
{
	int d, i;
	struct loc new_grid;
	int delta_y = grid.y - p->grid.y;
	int delta_x = grid.x - p->grid.x;

	/* Kills of the further monster of an impale are two squares away */
	delta_y = MAX(-1, MIN(delta_y, 1));
	delta_x = MAX(-1, MIN(delta_x, 1));
	
	if (player_active_ability(p, "Follow-Through") && !p->timed[TMD_CONFUSED] &&
		(is_normal_attack(attack_type) ||
		 (attack_type == ATT_FOLLOW_THROUGH) ||
		 (attack_type == ATT_WHIRLWIND))) {
        /* Look through adjacent squares in an anticlockwise direction */
        for (i = 1; i < 8; i++) {
			struct monster *mon;
            d = cycle[chome[dir_from_delta(delta_y, delta_x)] + i];
            new_grid = loc_sum(p->grid, ddgrid[d]);
			mon = square_monster(cave, new_grid);
            
            if (mon && monster_is_visible(mon) &&
				(!OPT(p, forgo_attacking_unwary) ||
				 (mon->alertness >= ALERTNESS_ALERT))) {
                    msg("You continue your attack!");
                    py_attack_real(p, new_grid, ATT_FOLLOW_THROUGH);
                    return;
			}
		}
	}
}


/**
 * Cruel blow ability
 */
static void cruel_blow(int crit_bonus_dice, struct monster *mon,
		const char *mon_name)
{
	char m_name[80];

	if (player_active_ability(player, "Cruel Blow")) {
		/* Must be a damaging critical hit */
		if (crit_bonus_dice <= 0) return;

		/* Monster must not resist */
		if (rf_has(mon->race->flags, RF_RES_CRIT)) return;

		/* The name the monster had when the attack began */
		my_strcpy(m_name, mon_name, sizeof(m_name));
		my_strcap(m_name);
		if (skill_check(source_player(), 30 - (60 / (crit_bonus_dice + 2)),
						monster_skill(mon, SKILL_WILL),
						source_monster(mon->midx)) > 0) {
			msg("%s reels in pain!", m_name);

			/* Confuse the monster (if possible), adding to any existing
			 * confusion; the +1 is needed as a turn of this wears off
			 * immediately */
			if (!rf_has(mon->race->flags, RF_NO_CONF)) {
				mon->m_timed[MON_TMD_CONF] += crit_bonus_dice + 1;
				if (player->upkeep->health_who == mon)
					player->upkeep->redraw |= (PR_HEALTH);
				player->upkeep->redraw |= (PR_MONLIST);
			}

			/* Cause a temporary morale penalty */
			scare_onlooking_friends(mon, -20);
		}
	}
}

/**
 * ------------------------------------------------------------------------
 * Attack calculations
 * ------------------------------------------------------------------------ */
/**
 * Determines the protection percentage
 */
int prt_after_sharpness(struct player *p, const struct object *obj, int *flag)
{
	int protection = 100;

	if (!obj) return protection;

	/* Sharpness */
	if (of_has(obj->flags, OF_SHARPNESS)) {
		*flag = OF_SHARPNESS;
		protection = 50;
	}

	/* Sharpness 2 */
	if (of_has(obj->flags, OF_SHARPNESS2)) {
		*flag = OF_SHARPNESS2;
		protection = 0;
	}

	return MAX(protection, 0);
}

void attack_punctuation(char *punctuation, size_t len, int net_dam,
						int crit_bonus_dice)
{
	if (net_dam == 0) {
		my_strcpy(punctuation, "...", len);
	} else if (crit_bonus_dice <= 0) {
		my_strcpy(punctuation, ".", len);
	} else {
		size_t i;
		for (i = 0; (i < (size_t) crit_bonus_dice) && (i < 20) &&
				 (i < len - 1); i++) {
			punctuation[i] = '!';
		}
		punctuation[i] = '\0';
	}
}
/**
 * ------------------------------------------------------------------------
 * Melee attack
 * ------------------------------------------------------------------------ */
/**
 * A whirlwind attack is possible
 */
static bool whirlwind_possible(struct player *p)
{
	if (p->timed[TMD_RAGE]) return true;
	
	if (!player_active_ability(p, "Whirlwind Attack")) {
		return false;
	}

	return true;
}

/**
 * An impale is possible: the player has the ability and wields a polearm or
 * a two-handed sword
 */
static bool can_impale(struct player *p)
{
	struct object *obj = equipped_item_by_slot_name(p, "weapon");

	if (!player_active_ability(p, "Impale") || !obj) return false;
	if (of_has(obj->kind->flags, OF_POLEARM)) return true;
	return tval_is_sword(obj) && of_has(obj->kind->flags, OF_TWO_HANDED);
}

/**
 * A whirlwind attack
 */
static void whirlwind(struct player *p, struct loc grid)
{
	int i, dir, dir0;
	bool clockwise = one_in_(2);

	/* Message only for rage (too annoying otherwise) */
	if (p->timed[TMD_RAGE]) {
		msg("You strike out at everything around you!");
	}
	
	dir = dir_from_delta(grid.y - p->grid.y, grid.x - p->grid.x);

	/* Extract cycle index */
	dir0 = chome[dir];

	/* Attack the adjacent squares in sequence */
	for (i = 0; i < 8; i++) {
		struct loc adj_grid;
		struct monster *mon;
		if (clockwise) {
			dir = cycle[dir0 + i];
		} else {
			dir = cycle[dir0 - i];
		}

		adj_grid = loc_sum(p->grid, ddgrid[dir]);
		mon = square_monster(cave, adj_grid);

		if (mon) {
			if (p->timed[TMD_RAGE]) {
				py_attack_real(p, adj_grid, ATT_RAGE);
			} else if ((i == 0) || !OPT(p, forgo_attacking_unwary) ||
					   (mon->alertness >= ALERTNESS_ALERT)) {
				py_attack_real(p, adj_grid, ATT_WHIRLWIND);
			}
		}
	}
}

/**
 * Lights a human thrall will accept: any light except a fuelled one that
 * has run out
 */
static bool thrall_quest_light(const struct object *obj)
{
	if (!tval_is_light(obj)) return false;
	if ((obj->timeout < 1) && (of_has(obj->flags, OF_BURNS_OUT) ||
							   of_has(obj->flags, OF_TAKES_FUEL))) {
		return false;
	}
	return true;
}

/**
 * Food an elven thrall will accept: food, but not herbs
 */
static bool thrall_quest_food(const struct object *obj)
{
	return tval_is_food(obj);
}

/**
 * Give the player a single herb of the named kind
 */
static void thrall_quest_herb(struct player *p, const struct monster *mon,
							  const char *name)
{
	struct object_kind *kind = lookup_kind(TV_HERB, lookup_sval(TV_HERB,
																name));
	struct object *herb;

	if (!kind) return;
	herb = object_new();
	object_prep(herb, kind, 0, MINIMISE);
	herb->number = 1;
	herb->origin = ORIGIN_DROP;
	herb->origin_depth = p->depth;
	herb->origin_race = mon->race;
	inven_carry(p, herb, true, true);
}

/**
 * Reward the player for helping a thrall; it costs two turns, the one now
 * and the next one.
 */
static void thrall_quest_reward(struct player *p, const struct monster *mon,
								const char *m_name, bool elf)
{
	p->upkeep->energy_use = z_info->move_energy;
	p->upkeep->skip_next_turn = true;

	/* An elf heals a badly hurt player */
	if (elf && (p->chp < p->mhp / 2)) {
		int points = (p->mhp * 50) / 100;

		msg("%s murmurs the song of staunching.", m_name);
		(void) player_clear_timed(p, TMD_CUT, true, true);
		if (points > 0) {
			p->chp += points;
			if (p->chp >= p->mhp) {
				p->chp = p->mhp;
				p->chp_frac = 0;
			}
			p->upkeep->redraw |= (PR_HP);
			if (points < 5)
				msg("You feel a little better.");
			else if (points < 10)
				msg("You feel better.");
			else if (points < 25)
				msg("You feel much better.");
			else
				msg("You feel very good.");
		}
		p->thrall_quest = THRALL_QUEST_COMPLETE;
		return;
	}

	switch (randint1(3)) {
		case 1: {
			msg("%s gives you a ragged herb.", m_name);
			thrall_quest_herb(p, mon, "Rage");
			p->thrall_quest = THRALL_QUEST_COMPLETE;
			break;
		}
		case 2: {
			msg("%s gives you a ragged herb.", m_name);
			thrall_quest_herb(p, mon, "Terror");
			p->thrall_quest = THRALL_QUEST_COMPLETE;
			break;
		}
		default: {
			msg("%s tells you about some passages a little way off.",
				m_name);
			p->thrall_quest = THRALL_QUEST_REWARD_MAP;
		}
	}
}

/**
 * An alert thrall asks the player for help; returns whether the player
 * gave something (and so was rewarded).
 */
static bool thrall_quest(struct player *p, const struct monster *mon)
{
	bool elf = (mon->race == lookup_monster("Alert elven thrall"));
	char m_name[80];
	struct object *obj;
	bool none_left = false;

	monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT | MDESC_CAPITAL);

	if (p->thrall_quest > THRALL_QUEST_GIVER_PRESENT) {
		msg("%s thanks you again.", m_name);
		return false;
	}

	monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT);
	msg("Looking up at you, %s begs you for %s.", m_name,
		elf ? "something to eat" : "something to lighten the darkness");

	if (!get_item(&obj, "Give thrall which item? ",
				  elf ? "You have no food." : "You have no spare light.",
				  CMD_NULL, elf ? thrall_quest_food : thrall_quest_light,
				  USE_INVEN)) {
		return false;
	}

	/* Hand it over */
	obj = gear_object_for_use(p, obj, 1, true, &none_left);
	object_delete(cave, &obj);

	monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT | MDESC_CAPITAL);
	msg("%s %s and thanks you.", m_name,
		elf ? "begins eating it" : "hides it among their rags");

	thrall_quest_reward(p, mon, m_name, elf);
	return true;
}

/**
 * Attack the monster at the given location with a single blow.
 */
void py_attack_real(struct player *p, struct loc grid, int attack_type)
{
	/* Information about the target of the attack */
	struct monster *mon = square_monster(cave, grid);
	struct monster_race *race = mon ? mon->race : NULL;
	char m_name[80];
	char name[80];

	/* The weapon used */
	struct object *obj = equipped_item_by_slot_name(p, "weapon");

	/* Information about the attack */
	int blows = 1;
	int num = 0;
	int attack_mod = 0, total_attack_mod = 0, total_evasion_mod = 0;
	int hit_result = 0;
	int dam = 0, prt = 0;
	int net_dam = 0;
	int prt_percent = 100;
	int stealth_bonus = 0;
	int mdd, mds;
    bool monster_riposte = false;
    bool abort_attack = false;
	bool charge = false;
	bool rapid_attack = false;
	bool smite = false;

	char verb[20];
	char punct[21];
	int weight;
	const struct artifact *crown = lookup_artifact_name("of Morgoth");

	/* Default to punching */
	my_strcpy(verb, "punch", sizeof(verb));

	/* Disturb the player */
	disturb(p, false);

	/* Extract monster name (or "it") */
	monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT);

	/* Auto-Recall, track and target if possible and visible */
	if (monster_is_visible(mon)) {
		monster_race_track(p->upkeep, mon->race);
		health_track(p->upkeep, mon);
		target_set_monster(mon);
	}

	/* Handle player fear (only for invisible monsters) */
	if (p->timed[TMD_AFRAID]) {
		msgt(MSG_AFRAID, "You are too afraid to attack %s!", m_name);
		abort_attack = true;
	}

	/* Refuse to attack peaceful monsters */
	if (rf_has(race->flags, RF_PEACEFUL)) {
		if (attack_type == ATT_MAIN) {
			if ((race == lookup_monster("Alert human thrall")) ||
				(race == lookup_monster("Alert elven thrall"))) {
				/* A reward has already spent the turn */
				if (!thrall_quest(p, mon) && !p->attacked) {
					p->previous_action[0] = ACTION_NOTHING;
					p->upkeep->energy_use = 0;
				}
				return;
			}
			msg("You stop before you bump into %s.", m_name);
		}
		abort_attack = true;
	}

    /* Inscribing an object with "!a" produces prompts to confirm that you wish
	 * to attack with it, once for each "!a"; idea from MarvinPA */
    if (obj && obj->note && !p->truce && monster_is_visible(mon)) {
		const char *s = strchr(quark_str(obj->note), '!');

		while (s) {
			if ((s[1] == 'a') &&
				!get_check("Are you sure you wish to attack? ")) {
				abort_attack = true;
			}
			s = strchr(s + 1, '!');
		}
    }

 	/* Warning about breaking the truce */
	if (p->truce && !get_check("Are you sure you wish to attack? ")) {
        abort_attack = true;
	}

    /* Warn about fighting with fists */
    if (!obj &&	!get_check("Are you sure you wish to attack with no weapon? ")){
        abort_attack = true;
    }

    /* Warn about fighting with shovel */
	if (obj) { 
		object_short_name(name, sizeof(name), obj->kind->name);
		if (tval_is_digger(obj) && streq(name, "Shovel") &&
			!get_check("Are you sure you wish to attack with your shovel? ")) {
			abort_attack = true;
		}
    }

	/* Don't make the player deal with Oath warnings on free attacks */
	if (!is_normal_attack(attack_type) &&
		player_merciless_attack(p, mon)) {
		abort_attack = true;
	} else if (player_abort_for_mercy(p, mon)) {
		abort_attack = true;
	}

    /* Cancel the attack if needed */
    if (abort_attack) {
        if (!p->attacked) {
            /* Reset the action type */
            p->previous_action[0] = ACTION_NOTHING;

            /* Don't take a turn */
            p->upkeep->energy_use = 0;
        }

        /* Done */
        return;
    }

	if (obj) {
		/* Handle normal weapon */
		weight = obj->weight;
		my_strcpy(verb, "hit", sizeof(verb));
	} else {
		/* Fighting with fists is equivalent to a 4 lb weapon for the purpose
		 * of criticals */
		weight = 40;
	}

	mdd = p->state.mdd;
	mds = p->state.mds;

	/* Determine the base for the attack_mod */
	attack_mod = p->state.skill_use[SKILL_MELEE];
		
	/* Monsters might notice */
	p->attacked = true;
		
	/* Determine the number of attacks */
	if (player_active_ability(p, "Rapid Attack")) {
		blows++;
		rapid_attack = true;
	}
	if ((p->state.mds2 > 0) && (attack_type != ATT_IMPALE)) {
		blows++;
	}

	/* Attack types that take place in the opponents' turns only allow a
	 * single attack */
	if (!is_normal_attack(attack_type) && (attack_type != ATT_WHIRLWIND)) {
		blows = 1;
		
		/* Undo strength adjustment to the attack (if any) */
		mds = total_mds(p, &p->state, obj, 0);
		
		/* Undo the dexterity adjustment to the attack (if any) */
		if (rapid_attack) { 
			rapid_attack = false;
			attack_mod += 3;
		}
	}

	/* Attack once for each legal blow */
	while (num++ < blows) {
		bool do_knock_back = false;
		bool knocked = false;
		bool off_hand_blow = false;

		/* A smite does maximum damage with the first blow of a two-handed
		 * weapon, but costs the next turn */
		smite = two_handed_melee(p) && player_active_ability(p, "Smite") &&
			(num == 1) &&
			((attack_type == ATT_MAIN) || (attack_type == ATT_FLANKING) ||
			 (attack_type == ATT_IMPALE) ||
			 (attack_type == ATT_FOLLOW_THROUGH) ||
			 (attack_type == ATT_WHIRLWIND));
		if (smite) p->upkeep->skip_next_turn = true;

		/* If the previous blow was a charge, undo the charge effects for
		 * later blows */
		if (charge) {
			charge = false;
			attack_mod -= 3;
			mds = p->state.mds;
		}

		/* Adjust for off-hand weapon if it is being used */
		if ((num == blows) && (num != 1) && (p->state.mds2 > 0) &&
			(attack_type != ATT_IMPALE)) {
			off_hand_blow = true;
			rapid_attack = false;
			
			attack_mod += p->state.offhand_mel_mod;
			mdd = p->state.mdd2;
			mds = p->state.mds2;
			obj = equipped_item_by_slot_name(p, "arm");
			weight = obj->weight;
		}

		/* +3 Str/Dex on first blow when charging */
		if ((num == 1) && valid_charge(p, grid, attack_type)) {
			int str_adjustment = 3;
			
			if (rapid_attack) str_adjustment -= 3;
			
			charge = true;
			attack_mod += 3;

			/* Undo strength adjustment to the attack (if any) */
			mds = total_mds(p, &p->state, obj, str_adjustment);
		}

		/* Reward melee attacks on sleeping monsters by characters with the
		 * asssassination ability (only when a main, flanking, or controlled
		 * retreat attack, and not charging) */
		if (is_normal_attack(attack_type) && !charge) {
			stealth_bonus = stealth_melee_bonus(mon);
		}

		/* Determine the player's attack score after all modifiers */
		total_attack_mod = total_player_attack(p, mon,
											   attack_mod + stealth_bonus);

		/* Determine the monster's evasion score after all modifiers */
		total_evasion_mod = total_monster_evasion(p, mon, false);

		/* Test for hit */
		hit_result = hit_roll(total_attack_mod, total_evasion_mod,
							  source_player(), source_monster(mon->midx), true);

		/* Accurate weapons get a second chance to hit */
		if ((hit_result <= 0) && obj && of_has(obj->flags, OF_ACCURATE)) {
			hit_result = hit_roll(total_attack_mod, total_evasion_mod,
				source_player(), source_monster(mon->midx), true);
			if (hit_result > 0) {
				char dodger[80];

				monster_desc(dodger, sizeof(dodger), mon, MDESC_CAPITAL);
				msg("%s tries and fails to dodge your blow.", dodger);
			}
		}

		/* If the attack connects... */
		if (hit_result > 0) {
			int crit_bonus_dice = 0, slay_bonus_dice = 0, total_dice = 0;
			int effective_strength = p->state.stat_use[STAT_STR];
			bool fatal_blow = false;
			bool living = monster_is_living(mon);
			int slay = 0, brand = 0, flag = 0;

			/* Mark the monster as attacked */
			mflag_on(mon->mflag, MFLAG_HIT_BY_MELEE);

			/* Mark the monster as charged */
			if (charge) mflag_on(mon->mflag, MFLAG_CHARGED);

			/* Calculate the damage */
			crit_bonus_dice = crit_bonus(p, hit_result, weight, race,
										 SKILL_MELEE, false, NULL);
			slay_bonus_dice = slay_bonus(p, obj, mon, &slay, &brand);

			/* Cumbersome weapons get no critical hits */
			if (obj && of_has(obj->flags, OF_CUMBERSOME)) {
				crit_bonus_dice = 0;
			}
			total_dice = mdd + slay_bonus_dice + crit_bonus_dice;

			dam = damroll(total_dice, mds);
			if (smite) dam = total_dice * mds;
			prt = damroll(race->pd, race->ps);

			prt_percent = prt_after_sharpness(p, obj, &flag);
			prt = (prt * prt_percent) / 100;

			/* No negative damage */
			net_dam = MAX(dam - prt, 0);

			player_break_mercy_oath(p, mon, net_dam);

			/* Determine the punctuation for the attack ("...", ".", "!" etc) */
			attack_punctuation(punct, sizeof(punct), net_dam, crit_bonus_dice);

			/* Special message for visible unalert creatures */
			if (stealth_bonus) {
				msgt(MSG_HIT, "You stealthily attack %s%s", m_name,
					 punct);
			} else if (charge) {
					msgt(MSG_HIT, "You charge %s%s", m_name, punct);
			} else if (smite) {
				msgt(MSG_HIT, "You smite %s%s", m_name, punct);
			} else if (attack_type == ATT_IMPALE) {
				msgt(MSG_HIT, "You impale %s%s", m_name, punct);
			} else {
				msgt(MSG_HIT, "You hit %s%s", m_name, punct);
			}

			/* Determine the player's score for knocking an opponent backwards
			 * if they have the ability */
            /* First calculate their strength including modifiers for this
			 * attack */
            effective_strength = p->state.stat_use[STAT_STR];
			if (charge) effective_strength += 3;
			if (rapid_attack) effective_strength -= 3;
			if (off_hand_blow) effective_strength -= 3;

            /* Cap the value by the weapon weight */
			if (effective_strength > weight / 10) {
				effective_strength = weight / 10;
			} else if ((effective_strength < 0) &&
					   (-effective_strength > weight / 10)) {
				effective_strength = -(weight / 10);
            }

            /* Give an extra +2 bonus for using a weapon two-handed */
            if (two_handed_melee(p)) {
				effective_strength += 2;
			}

			/* Check whether the effect triggers */
			if (player_active_ability(p, "Knock Back") &&
				(attack_type != ATT_OPPORTUNIST) &&
				!rf_has(race->flags, RF_NEVER_MOVE) &&
				!rf_has(race->flags, RF_HIDDEN_MOVE) &&
			    (skill_check(source_player(), effective_strength * 2,
							 monster_stat(mon, STAT_CON) * 2,
							 source_monster(mon->midx)) > 0)) {
				do_knock_back = true;
			}

			/* The Song of Slaying kills weakened monsters on a critical hit */
			if (player_is_singing(p, lookup_song("Slaying")) &&
				(crit_bonus_dice > 0)) {
				int kill_threshold = song_bonus(p,
					p->state.skill_use[SKILL_SONG], lookup_song("Slaying"));
				if (mon->hp <= kill_threshold) {
					msg("Your song soars as %s falls before you.", m_name);

					/* Sort out combat rolls window */
					total_dice = 0;
					mds = 0;
					dam = mon->hp;
					prt = 0;
					prt_percent = 0;

					/* Kill it, without a death message */
					monster_death(mon, p, true, "", false);
					fatal_blow = true;
				}
			}

			/* Damage, check for death, unless already killed */
			if (!fatal_blow) {
				fatal_blow = mon_take_hit(mon, p, net_dam, NULL);
				p->vengeance = 0;
			}
			p->upkeep->update |= (PU_BONUS);

			event_signal_combat_damage(EVENT_COMBAT_DAMAGE, total_dice, mds,
									   dam, race->pd, race->ps, prt,
									   prt_percent, PROJ_HURT, true);

			/* Display depending on whether knock back triggered */
			if (do_knock_back) {
				event_signal_hit(EVENT_HIT, net_dam, PROJ_SOUND, fatal_blow,
								 grid);
			} else {
				event_signal_hit(EVENT_HIT, net_dam, PROJ_HURT, fatal_blow,
								 grid);
			}

			/* If a slay, brand or flag was noticed, then identify the weapon */
			if (slay || brand || flag) {
				ident_weapon_by_use(obj, m_name, flag, brand, slay, p);
			}

			/* Deal with killing blows */
			if (fatal_blow) {
				/* Heal with a vampiric weapon */
				if (obj && of_has(obj->flags, OF_VAMPIRIC) && living) {
					if (p->chp < p->mhp) {
						effect_simple(EF_HEAL_HP, source_player(), "m7", 0, 0,
									  0, NULL);
						ident_weapon_by_use(obj, m_name, OF_VAMPIRIC, 0, 0, p);
					}
				}

				/* Deal with 'follow_through' ability */
				possible_follow_through(p, grid, attack_type);

				/* Formidable characters daunt the onlookers */
				if (player_active_ability(p, "Formidable")
					&& formidable_daunt(p)) {
					msg("Your foes are daunted!");
				}
				
				/* Stop attacking */
				break;
			} else {
				/* deal with knock back ability if it triggered */
				if (do_knock_back) {
                    knocked = knock_back(p->grid, grid);

					/* It may have fallen into a chasm, and be gone */
					if (!mon->race) break;
 				}

				/* Morgoth drops his iron crown if he is hit for 10 or more
				 * net damage twice */
				if (rf_has(mon->race->flags, RF_QUESTOR) &&
					!is_artifact_created(crown)) {
					if (net_dam >= 10) {
						if (p->morgoth_hits == 0) {
							msg("The force of your blow knocks the Iron Crown off balance.");
							p->morgoth_hits++;
						} else if (p->morgoth_hits == 1) {
							drop_iron_crown(mon, "You knock his crown from off his brow, and it falls to the ground nearby.");
							p->morgoth_hits++;
						}
					}
				}

				if (net_dam) {
					cruel_blow(crit_bonus_dice, mon, m_name);
				}
			}
		} else {
			/* Player misses */
			msgt(MSG_MISS, "You miss %s.", m_name);

			/* Occasional warning about fighting from within a pit */
			if (square_ispit(cave, p->grid) && one_in_(3)) {
				msg("(It is very hard to dodge or attack from within a pit.)");
			}

			/* Occasional warning about fighting from within a web */
			if (square_iswebbed(cave, p->grid) && one_in_(3)) {
				msg("(It is very hard to dodge or attack from within a web.)");
			}

			/*
			 * Allow for ripostes - treats attack as a weapon
			 * weighing 2 pounds per damage die
			 */
			if (rf_has(race->flags, RF_RIPOSTE) &&
					!monster_riposte &&
					!mon->m_timed[MON_TMD_CONF] &&
					(mon->stance != STANCE_FLEEING) &&
					!mon->skip_this_turn &&
					!mon->skip_next_turn &&
					(hit_result <= -10 - (2 * race->blow[0].dice.dice))) {
				char r_name[80];

				/* Remember that the monster can do this */
				if (monster_is_visible(mon)) {
					struct monster_lore *lore =
						get_lore(mon->race);

					rf_on(lore->flags, RF_RIPOSTE);
				}
				monster_desc(r_name, sizeof(r_name), mon,
							 MDESC_CAPITAL);
				msg("%s ripostes!", r_name);
				make_attack_normal(mon, p);
				monster_riposte = true;

				/* The player's own riposte may have removed it */
				if (!mon->race) break;
			}
		}

		/* Alert the monster, even if no damage was done or the player missed */
		make_alert(mon, 0);

		/* Stop attacking if you displace the creature */
		if (knocked) break;
	}

	/* Break the truce if creatures see */
	break_truce(p, false);
}


/**
 * Attack the monster at the given location
 */
void py_attack(struct player *p, struct loc grid, int attack_type)
{
	/* Store the action type */
	p->previous_action[0] = ACTION_MISC;

	if (whirlwind_possible(p) && (adj_mon_count(p->grid) > 1) &&
		!p->timed[TMD_AFRAID]) {
		whirlwind(p, grid);
	} else if (can_impale(p)) {
		/* Impale the monster behind as well, if there is one */
		struct loc beyond = loc_sum(grid, loc_diff(grid, p->grid));

		if (square_monster(cave, beyond)) {
			py_attack_real(p, grid, ATT_IMPALE);
			py_attack_real(p, beyond, ATT_IMPALE);
		} else {
			py_attack_real(p, grid, attack_type);
		}
	} else {
		py_attack_real(p, grid, attack_type);
	}
}

/**
 * ------------------------------------------------------------------------
 * Ranged attacks
 * ------------------------------------------------------------------------ */
/**
 * Returns percent chance of an object breaking after throwing or shooting.
 *
 * Artifacts will never break.
 *
 * Beyond that, each item kind has a percent chance to break (0-100). When the
 * object hits its target this chance is used.
 *
 * When an object misses it also has a chance to break. This is determined by
 * squaring the normaly breakage probability. So an item that breaks 100% of
 * the time on hit will also break 100% of the time on a miss, whereas a 50%
 * hit-breakage chance gives a 25% miss-breakage chance, and a 10% hit breakage
 * chance gives a 1% miss-breakage chance.
 */
int breakage_chance(const struct object *obj, bool hit_wall) {
	int perc = obj->kind->base->break_perc;

	if (obj->artifact) return 0;
	if (tval_is_light(obj)) {
		/* Jewels don't break */
		if (of_has(obj->flags, OF_NO_FUEL)) {
			if (obj->pval == 1) {
				/* Lesser Jewel */
				perc = 0;
			} else if (obj->pval == 7) {
				/* Silmaril */
				perc = 0;
			}
		}
	}

	/* Double breakage chance if it hit a wall */
	if (hit_wall) {
		perc *= 2;
		perc = MIN(perc, 100);
	}

	/* Unless they hit a wall, items designed for throwing won't break */
	if (of_has(obj->flags, OF_THROWING)) {
		if (hit_wall) {
			perc /= 4;
		} else {
			perc = 0;
		}
	}

	return perc;
}

/**
 * Maximum shooting range with a given bow
 */
int archery_range(const struct object *bow)
{
	int range;

	range = (bow->dd * total_ads(player, &player->state, bow) * 3) / 2;
	return MIN(range, z_info->max_range);
}


/**
 * Maximum throwing range with a given object
 */
int throwing_range(const struct object *obj)
{
	/* The divisor is the weight + 2lb */
	int div = obj->weight + 20;
	int range = (weight_limit(player->state) / 5) / div;

	/* Min distance of 1 */
	if (range < 1) range = 1;

	return MIN(range, z_info->max_range);
}

/**
 * Determines if a bow shoots radiant arrows and lights the current grid if so
 */
static bool do_radiance(struct player *p, struct loc grid) {
	/* Nothing to do */
	if (square_isglow(cave, grid)) return false;

	/* Give it light */
	sqinfo_on(square(cave, grid)->info, SQUARE_GLOW);
	
	/* Remember the grid */
	sqinfo_on(square(cave, grid)->info, SQUARE_MARK);

	/* Fully update the visuals */
	p->upkeep->update |= (PU_UPDATE_VIEW | PU_MONSTERS);

	/* Update stuff */
	update_stuff(p);
	
	return true;
}

/**
 * Handle special effects of throwing certain potions
 */
static bool thrown_potion_effects(struct player *p, struct object *obj,
		bool *is_dead, struct monster *mon)
{
	struct loc grid = mon->grid;

	bool ident = false;
	bool used = true;
	bool aware = object_flavor_is_aware(obj);

	/* Hold the monster name */
	char m_name[80];
	char m_poss[80];

	/* Get the monster name*/
	monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT);

	/* Get the monster possessive ("his"/"her"/"its") */
	monster_desc(m_poss, sizeof(m_poss), mon, MDESC_PRO_VIS | MDESC_POSS);

	/* Do the effect, if any */
	if (obj->kind->thrown_effect &&
		(obj->kind->thrown_effect->index == EF_EXPLOSION)) {
		/* The player's explosion, centred on the monster */
		struct effect *effect = obj->kind->thrown_effect;
		random_value value = { 0, 0, 0, 0 };
		int flg = PROJECT_BOOM | PROJECT_GRID | PROJECT_JUMP |
			PROJECT_ITEM | PROJECT_KILL | PROJECT_PLAY;

		if (effect->dice) {
			(void) dice_roll(effect->dice, &value);
		}
		ident = project(source_player(), effect->radius, grid, value.dice,
						value.sides, value.base, effect->subtype, flg, 0,
						true, obj);
	} else if (obj->kind->thrown_effect) {
		used = effect_do(obj->kind->thrown_effect,
						 source_monster(mon->midx),
						 obj,
						 &ident,
						 aware,
						 DIR_NONE,
						 NULL);
	} else {
		used = false;
	}

	/* Monster is now dead, skip messages below*/
	if (!square_monster(cave, grid)) {
		*is_dead = true;
	}

	/* Inform them of the potion, mark it as known */
	if (ident && !aware) {
		char o_name[80];

		/* Identify it fully */
		object_flavor_aware(p, obj);
		object_know(obj);

		/* Description */
		object_desc(o_name, sizeof(o_name), obj,
			ODESC_PREFIX | ODESC_FULL | ODESC_ALTNUM | (1 << 16),
			p);

		/* The effect's monster messages come first, as in Sil-Q */
		show_monster_messages();

		/* Describe the potion */
		msg("You threw %s.", o_name);

		/* Combine / Reorder the pack (later) */
		p->upkeep->notice |= (PN_COMBINE | PN_REORDER);

		/* Window stuff */
		p->upkeep->redraw |= (PR_INVEN | PR_EQUIP);
	}

	/* Redraw if necessary*/
	if (used) p->upkeep->redraw |= (PR_HEALTH);

	/* Handle stuff */
	handle_stuff(p);

	return used;

}

/**
 * Give all adjacent, alert, non-mindless opponents (except one whose
 * coordinates are supplied) a free attack on the player.
 */
void attacks_of_opportunity(struct player *p, struct loc safe)
{
    int i;
    int start = randint0(8);
	int opportunity_attacks = 0;
	
    /* Look for adjacent monsters */
    for (i = start; i < 8 + start; i++) {
        struct loc grid = loc_sum(p->grid, ddgrid_ddd[i % 8]);
		struct monster *mon = square_monster(cave, grid);

        /* Check Bounds */
        if (!square_in_bounds(cave, grid)) continue;

        /* 'Point blank archery' avoids attacks of opportunity from the monster
		 * shot at */
        if (player_active_ability(p, "Point Blank Archery") &&
			loc_eq(safe, grid)) {
			continue;
        }

        /* If it is occupied by a monster */
        if (mon) {
            /* The monster must be alert, not confused, and not mindless */
            if ((mon->alertness >= ALERTNESS_ALERT) &&
				!mon->m_timed[MON_TMD_CONF] &&
				(mon->stance != STANCE_FLEEING) &&
				!rf_has(mon->race->flags, RF_MINDLESS) &&
				!rf_has(mon->race->flags, RF_PEACEFUL) &&
				!mon->skip_next_turn && !mon->skip_this_turn) {
				int evn = p->state.skill_use[SKILL_EVASION];

                opportunity_attacks++;

                if (opportunity_attacks == 1) {
                    msg("You provoke attacks of opportunity from adjacent enemies!");
                }

				/* Evasion is halved for the attack, even if bonuses are
				 * recalculated during it */
				p->upkeep->halve_evasion = true;
				p->state.skill_use[SKILL_EVASION] = evn / 2;
                make_attack_normal(mon, p);
				p->upkeep->halve_evasion = false;
				p->state.skill_use[SKILL_EVASION] = evn;
				p->upkeep->update |= (PU_BONUS);
            }
        }
    }

    return;
}

/**
 * Identification noticed by a shot, made after the hit has been described.
 */
static struct {
	bool pending;
	bool thrown;
	char m_name[80];
	int bow_brand, bow_slay, arrow_flag, arrow_brand, arrow_slay;
} shot_ident;

/**
 * Make any identification noticed by the last shot or throw.  The rest of a
 * stack of arrows (if any) is identified along with the arrow fired.
 */
static void shot_ident_apply(struct player *p, struct object *ammo,
							 struct object *stack)
{
	struct object *bow = equipped_item_by_slot_name(p, "shooting");

	if (!shot_ident.pending) return;
	shot_ident.pending = false;
	if (shot_ident.thrown) {
		ident_weapon_by_use(ammo, shot_ident.m_name, shot_ident.arrow_flag,
			shot_ident.arrow_brand, shot_ident.arrow_slay, p);
		return;
	}
	ident_bow_arrow_by_use(bow, ammo, shot_ident.m_name, shot_ident.bow_brand,
		shot_ident.bow_slay, shot_ident.arrow_flag, shot_ident.arrow_brand,
		shot_ident.arrow_slay, p);
	if (stack && object_is_known(ammo) && !object_is_known(stack)) {
		ident(stack);
	}
}

/**
 * Helper function used with ranged_helper by do_cmd_fire.
 */
static struct attack_result make_ranged_shot(struct player *p,
											 struct object *ammo,
											 struct monster *mon,
											 bool attack_penalty,
											 bool deadly_hail)
{
	struct attack_result result = {0, 0, 0, false, false};
	struct object *bow = equipped_item_by_slot_name(p, "shooting");
	struct monster_race *race = mon->race;
	int attack_mod = p->state.skill_use[SKILL_ARCHERY] + ammo->att;
	int total_attack_mod, total_evasion_mod;
	int prt_percent;
	int slay_bonus_dice;
	int total_dd, total_ds;
	int dam, prt;
	int arrow_slay = 0, arrow_brand = 0, arrow_flag = 0;
	int bow_slay = 0, bow_brand = 0;
	char m_name[80];

	/* Determine the player's attack score after all modifiers */
	total_attack_mod = total_player_attack(p, mon, attack_mod);
	if (attack_penalty) {
		total_attack_mod = 0;
	}

	/* Rout improves the aim against fleeing monsters */
	if (player_active_ability(p, "Rout") && (mon->stance == STANCE_FLEEING)) {
		total_attack_mod += 5;
	}

	/* Determine the monster's evasion after all modifiers */
	total_evasion_mod = total_monster_evasion(p, mon, true);

	/* Did we hit it (peaceful monsters are never hit) */
	if (rf_has(race->flags, RF_PEACEFUL)) {
		result.hit = 0;
	} else {
		result.hit = hit_roll(total_attack_mod, total_evasion_mod,
							  source_player(), source_monster(mon->midx), true);
	}

	/* Accurate bows get a second chance to hit, but not peaceful monsters */
	if ((result.hit <= 0) && of_has(bow->flags, OF_ACCURATE) &&
		!rf_has(race->flags, RF_PEACEFUL)) {
		result.hit = hit_roll(total_attack_mod, total_evasion_mod,
			source_player(), source_monster(mon->midx), true);
		if (result.hit > 0) {
			msg("Your arrow flies true.");
		}
	}
	if (result.hit <= 0) {
		return result;
	}

	/* Handle sharpness (which can change 'hit' message) */
	prt_percent = prt_after_sharpness(p, ammo, &arrow_flag);
	if (percent_chance(100 - prt_percent)) {
		result.pierce = true;
	}

	/* Add 'critical hit' dice based on bow weight */
	result.crit_dice = crit_bonus(p, result.hit, bow->weight, race,
								  SKILL_ARCHERY, false, NULL);

	/* Cumbersome bows get no critical hits */
	if (of_has(bow->flags, OF_CUMBERSOME)) {
		result.crit_dice = 0;
	}

	/* Ambush adds a critical die against unwary monsters */
	if (player_active_ability(p, "Ambush") &&
		(mon->alertness < ALERTNESS_ALERT)) {
		result.crit_dice++;
	}

	/* Add slay (or brand) dice based on both arrow and bow */
	slay_bonus_dice = slay_bonus(p, ammo, mon, &arrow_slay, &arrow_brand);
	slay_bonus_dice += slay_bonus(p, bow, mon, &bow_slay, &bow_brand);

	/* Calculate the damage done */
	total_dd = bow->dd + result.crit_dice + slay_bonus_dice;

	/* Deadly Hail doubles the dice after a kill */
	if (deadly_hail) {
		total_dd *= 2;
	}

	total_ds = MAX(total_ads(p, &p->state, bow), 0);

	/* Calculate damage */
	dam = damroll(total_dd, total_ds);
	prt = damroll(race->pd, race->ps);
	prt = (prt * prt_percent) / 100;

	/* Puncture gets past armour that would stop the arrow */
	if ((prt >= dam) && player_active_ability(p, "Puncture")) {
		result.puncture = true;
		dam = 5;
		prt = 0;
	}
	result.dmg = MAX(0, dam - prt);

	/* Monster description */
	monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT);

	if (!object_is_known(ammo) || !object_is_known(bow)) {
		shot_ident.pending = true;
		shot_ident.thrown = false;
		my_strcpy(shot_ident.m_name, m_name, sizeof(shot_ident.m_name));
		shot_ident.bow_brand = bow_brand;
		shot_ident.bow_slay = bow_slay;
		shot_ident.arrow_flag = arrow_flag;
		shot_ident.arrow_brand = arrow_brand;
		shot_ident.arrow_slay = arrow_slay;
	}

	event_signal_combat_damage(EVENT_COMBAT_DAMAGE, total_dd, total_ds,
							   result.dmg, race->pd, race->ps, prt, prt_percent,
							   PROJ_HURT, false);
	return result;
}


/**
 * Helper function used with ranged_helper by do_cmd_throw.
 */
static struct attack_result make_ranged_throw(struct player *p,
											  struct object *obj,
											  struct monster *mon,
											  bool attack_penalty,
											  bool deadly_hail)
{
	struct attack_result result = {0, 0, 0, false, false};
	struct object *weapon = equipped_item_by_slot_name(p, "weapon");
	struct monster_race *race = mon->race;
	int attack_mod = p->state.skill_use[SKILL_MELEE] + obj->att;
	int total_attack_mod, total_evasion_mod;
	int prt_percent;
	int slay_bonus_dice;
	int total_dd, total_ds;
	int dam, prt;
	int slay = 0, brand = 0, flag = 0;

	/* Subtract the melee weapon's bonus (as we had already accounted for it) */
	if (weapon) {
		attack_mod -= weapon->att;
		attack_mod -= axe_bonus(p, weapon);
		attack_mod -= polearm_bonus(p, weapon);
	}

	/* Weapons that are not good for throwing are much less accurate */
	if (!of_has(obj->flags, OF_THROWING)) {
		attack_mod -= 5;
	}

	/* Give people their weapon affinity bonuses if the weapon is thrown */
	attack_mod += axe_bonus(p, obj);
	attack_mod += polearm_bonus(p, obj);

	/* Determine the player's attack score after all modifiers */
	total_attack_mod = total_player_attack(p, mon, attack_mod);
	if (attack_penalty) {
		total_attack_mod = 0;
	}

	/* Determine the monster's evasion after all modifiers */
	total_evasion_mod = total_monster_evasion(p, mon, false);

	/* Did we hit it (peaceful monsters are never hit) */
	if (rf_has(race->flags, RF_PEACEFUL)) {
		result.hit = 0;
	} else {
		result.hit = hit_roll(total_attack_mod, total_evasion_mod,
							  source_player(), source_monster(mon->midx), true);
	}
	if (result.hit <= 0) {
		return result;
	}

	/* Handle sharpness */
	prt_percent = prt_after_sharpness(p, obj, &flag);

	/* Add 'critical hit' dice based on bow weight */
	result.crit_dice = crit_bonus(p, result.hit, obj->weight, mon->race,
								  SKILL_MELEE, true, NULL);

	/* Cumbersome objects get no critical hits */
	if (of_has(obj->flags, OF_CUMBERSOME)) {
		result.crit_dice = 0;
	}

	/* Add slay (or brand) dice based on both arrow and bow */
	slay_bonus_dice = slay_bonus(p, obj, mon, &slay, &brand);

	/* Calculate the damage done */
	total_dd = obj->dd + result.crit_dice + slay_bonus_dice;
	total_ds = MAX(total_mds(p, &p->state, obj, 0), 0);

	/* Penalise items that aren't made to be thrown */
	if (!of_has(obj->flags, OF_THROWING)) total_ds /= 2;

	/* Calculate damage */
	dam = damroll(total_dd, total_ds);
	prt = damroll(race->pd, race->ps);
	prt = (prt * prt_percent) / 100;
	result.dmg = MAX(0, dam - prt);

	/* If a slay, brand or flag was noticed, then identify the weapon once
	 * the hit has been described */
	if (slay || brand || flag) {
		shot_ident.pending = true;
		shot_ident.thrown = true;
		monster_desc(shot_ident.m_name, sizeof(shot_ident.m_name), mon,
					 MDESC_DEFAULT);
		shot_ident.arrow_flag = flag;
		shot_ident.arrow_brand = brand;
		shot_ident.arrow_slay = slay;
	}

	event_signal_combat_damage(EVENT_COMBAT_DAMAGE, total_dd, total_ds,
							   result.dmg, race->pd, race->ps, prt, prt_percent,
							   PROJ_HURT, false);
	return result;
}


/**
 * Describe what is left after one object is thrown from the quiver: like
 * objects in the pack are counted, and what is left in the quiver is not
 */
static void describe_quiver_throw(struct player *p,
		const struct object *missile, char label)
{
	struct object *other, *first = NULL;
	uint16_t total = 0;
	char name[80];

	if (missile->artifact && object_is_known(missile)) {
		object_desc(name, sizeof(name), missile,
			ODESC_FULL | ODESC_SINGULAR, p);
		msg("You no longer have the %s (%c).", name, label);
		return;
	}
	for (other = p->gear; other; other = other->next) {
		if (object_slot(p->body, other) < p->body.count ||
				!object_stackable(missile, other, OSTACK_PACK))
			continue;
		if (!first || gear_to_label(p, other) < gear_to_label(p, first))
			first = other;
		total += other->number;
	}
	object_desc(name, sizeof(name), missile,
		ODESC_PREFIX | ODESC_FULL | ODESC_ALTNUM | (total << 16), p);
	if (!first) {
		msg("You have %s (%c).", name, label);
	} else if (total > first->number) {
		msg("You have %s (1st %c).", name, gear_to_label(p, first));
	} else {
		msg("You have %s (%c).", name, gear_to_label(p, first));
	}
}

/**
 * This is a helper function used by do_cmd_throw and do_cmd_fire.
 *
 * It abstracts out the projectile path, display code, identify and clean up
 * logic, while using the 'attack' parameter to do work particular to each
 * kind of attack.
 */
static void ranged_helper(struct player *p,	struct object *obj, int dir,
						  int range, int shots, bool archery, bool radiance)
{
	int i, chance;
	ranged_attack attack;
	int path_n;
	struct loc path_g[256];

	/* Start at the player */
	struct loc grid = p->grid;

	/* Predict the "target" location */
	struct loc target = loc_sum(grid, loc(99 * ddx[dir], 99 * ddy[dir]));
	struct loc first = loc(0, 0);
	struct loc path_end;

	bool none_left = false;
	bool noticed_radiance = false;
	bool targets_remaining = false;
	bool hit_body = false;
	bool deadly_hail = false;
	bool is_potion;
	bool quiver_throw = !archery && object_is_in_quiver(p, obj);
	char quiver_label = gear_to_label(p, obj);

	struct object *bow = equipped_item_by_slot_name(p, "shooting");
	struct object *missile = NULL;
	char o_name[80];
	int shot;
	const struct artifact *crown = lookup_artifact_name("of Morgoth");

	/* Check for target validity */
	if ((dir == DIR_TARGET) && target_okay(range)) {
		target_get(&target);
	} else if (dir == DIR_TARGET) {
		/* Never fall back to the player's own grid */
		msg("No Available Target.");
		return;
	}

	/* Handle player fear */
	if (p->timed[TMD_AFRAID]) {
		/* Message */
		msg("You are too afraid to aim properly!");
		
		/* Done */
		return;
	}

	/* Sound */
	sound(MSG_SHOOT);

	/* Set the attack type and other specifics */
	if (archery) {
		attack = make_ranged_shot;
	} else {
		attack = make_ranged_throw;
	}
	/*
	 * Remember if the missile is a potion (need that after the missile
	 * may have been destroyed).
	 */
	is_potion = tval_is_potion(obj);

	/* Actually "fire" the object */
	p->upkeep->energy_use = z_info->move_energy;

	/* Store the action type */
	p->previous_action[0] = archery ? ACTION_ARCHERY : ACTION_MISC;

	/* Deadly Hail's bonus (if any) is used by this shot */
	if (archery) {
		deadly_hail = player_active_ability(p, "Deadly Hail") &&
			p->killed_enemy_with_arrow;
		p->killed_enemy_with_arrow = false;
	}

	/* Describe the object as it is known before it is used */
	object_desc(o_name, sizeof(o_name), obj, ODESC_FULL | ODESC_SINGULAR, p);

	/* Calculate the path; arrows fly on past the target.  project_path()
	 * writes the path's end back, so pass a copy to keep the target */
	path_end = target;
	path_n = project_path(cave, path_g, range, grid, &path_end,
						  archery ? PROJECT_THRU : 0);

	/* A single thrown object is in hand before anything else can move it: a
	 * weapon may be what allows the off-hand one, whose return to a full pack
	 * would overflow it */
	if (!archery && (obj->number == 1)) {
		if (object_is_carried(p, obj)) {
			missile = gear_object_for_use(p, obj, 1, !quiver_throw,
				&none_left);
			if (quiver_throw) {
				describe_quiver_throw(p, missile, quiver_label);
			}
		} else {
			missile = floor_object_for_use(p, obj, 1, true, &none_left);
		}
	}

	/* Handle stuff */
	handle_stuff(p);

	/* If the bow has 'radiance', then light the starting square */
	noticed_radiance = radiance && do_radiance(p, grid);

	for (shot = 0; shot < shots; shot++) {
		bool hit_wall = false;
		bool ghost_arrow = false;
		int missed_monsters = 0;
		struct loc final_grid = (path_n > 0) ?
			path_g[path_n - 1] : p->grid;

		/* Abort any later shot(s) if there is no target on the trajectory */
		if ((shot > 0) && !targets_remaining) break;
		targets_remaining = false;

		/* Get the missile */
		if (missile) {
			/* Already in hand */
		} else if (object_is_carried(p, obj)) {
			missile = gear_object_for_use(p, obj, 1, !quiver_throw,
				&none_left);
			if (quiver_throw) {
				describe_quiver_throw(p, missile, quiver_label);
			}
		} else {
			missile = floor_object_for_use(p, obj, 1, true, &none_left);
		}

		/* Project along the path */
		for (i = 0; i < path_n; ++i) {
			struct monster *mon = NULL;
			bool see = square_isseen(cave, path_g[i]);

			/* Stop before hitting walls */
			if (!square_isprojectable(cave, path_g[i])) {
				/* If the arrow hasn't already stopped, do some things... */
				if (!ghost_arrow) {
					hit_wall = true;
					final_grid = grid;

					/* Only do visuals if the player can "see" the missile */
					if (panel_contains(grid.y, grid.x)) {
						bool sees[1] = { square_isview(cave, grid) };
						int dist[1] = { 0 };
						struct loc blast_grid[1] = { grid };
						event_signal_blast(EVENT_EXPLOSION, PROJ_ARROW, 1, dist,
										   true, sees, blast_grid, grid);
					}
				}
				break;
			}

			/* Advance */
			grid = path_g[i];

			/* Check for monster */
			mon = square_monster(cave, grid);

			/* After an arrow has stopped, keep looking along the path, but
			 * don't attempt to hit creatures, or display graphics etc */
			if (ghost_arrow) {
				if (mon && (!OPT(p, forgo_attacking_unwary) ||
							(mon->alertness >= ALERTNESS_ALERT))) {
					targets_remaining = true;
				}
				continue;
			}

			/* If the bow has 'radiance', light the square being passed over */
			if (radiance && do_radiance(p, grid)) {
				noticed_radiance = true;
			}

			/* Tell the UI to display the missile */
			event_signal_missile(EVENT_MISSILE, missile, see, grid.y, grid.x);

			/* Try the attack on the monster if any */
			if (mon) {
				bool potion_effect = false;
				bool attack_penalty = false;
				int visible = monster_is_visible(mon);
				const char *note_dies = monster_is_nonliving(mon) ? 
					" is destroyed." : " dies.";
				struct attack_result result;
				int pdam = 0;

				/* A shot about to strike a Man or Elf may break an Oath of
				 * Mercy.  A better design would ask at command time, when
				 * the line of fire contains a Man or Elf.  On refusal the
				 * turn is spent and the arrow falls unbroken here, and any
				 * later shots are not fired */
				if (archery && player_abort_for_mercy(p, mon)) {
					missile->notice |= OBJ_NOTICE_PICKUP;
					drop_near(cave, &missile, 0, grid, false, false);
					return;
				}

				/* Record the grid of the first monster in line of fire */
				if (loc_eq(first, loc(0, 0))) {
					first = grid;
				}

				/* Monsters might notice */
				p->attacked = true;

				/* Modifications for shots that go past the target or strike
				 * things before the target... */
				if ((dir == DIR_TARGET) && target_okay(range)) {
					/* If there is a specific target and this is not it, then
					 * massively penalise */
					if (!loc_eq(grid, target)) {
						attack_penalty = true;
					}
				} else if (missed_monsters > 0) {
					/* If it is just a shot in a direction and has already
					 * missed something, then massively penalise */
					attack_penalty = true;
				} else {
					/* If it is a shot in a direction and this is the first
					 * monster */
					if (monster_is_visible(mon)) {
						monster_race_track(p->upkeep, mon->race);
						health_track(p->upkeep, mon);
						target_set_monster(mon);
					}
				}

				/* Perform the attack */
				result = attack(p, missile, mon, attack_penalty, deadly_hail);
				if (result.hit > 0) {
					bool fatal_blow = false;

					/* Note the collision */
					hit_body = true;

					/* Mark the monster as attacked by the player */
					mflag_on(mon->mflag, MFLAG_HIT_BY_RANGED);

					/* Damage may break an Oath of Mercy */
					player_break_mercy_oath(p, mon, result.dmg);

					if (!visible) {
						/* Invisible monster */
						msgt(MSG_SHOOT_HIT, "The %s finds a mark.", o_name);
					} else {
						char m_name[80];
						char punct[20];

						/* Determine the punctuation for the attack
						 * ("...", ".", "!" etc) */
						attack_punctuation(punct, sizeof(punct), result.dmg,
										   result.crit_dice);

						monster_desc(m_name, sizeof(m_name), mon, MDESC_OBJE);

						if (result.pierce) {
							msgt(MSG_SHOOT_HIT, "The %s pierces %s%s", o_name,
								 m_name, punct);
						} else if (deadly_hail) {
							msgt(MSG_SHOOT_HIT, "The %s tears into %s!", o_name,
								 m_name);
						} else if (result.puncture) {
							msgt(MSG_SHOOT_HIT,
								 "The %s hits %s in a vulnerable spot%s",
								 o_name, m_name, punct);
						} else {
							msgt(MSG_SHOOT_HIT, "The %s hits %s%s", o_name,
								 m_name, punct);
						}

						/* A thrown object makes the monster it hits the
						 * target */
						if (!archery) {
							monster_race_track(p->upkeep, mon->race);
							health_track(p->upkeep, mon);
							target_set_monster(mon);
						}
					}

					/* Identify anything the shot revealed */
					if (archery) {
						shot_ident_apply(p, missile, none_left ? NULL : obj);
					}

					/* Special effects sometimes reveal the kind of potion*/
					if (is_potion) {
						/* Record monster hit points*/
						pdam = mon->hp;

						msg("The bottle breaks.");
					
						/* Returns true if damage has already been handled */
						potion_effect = thrown_potion_effects(
							p, missile, &fatal_blow, mon);

						/* Check the change in monster hp*/
						pdam -= mon->hp;

						/* Monster could have been healed*/
						if (pdam < 0) pdam = 0;
					}

					/* Identify anything the throw revealed */
					if (!archery) {
						shot_ident_apply(p, missile, NULL);
					}

					/* Hit the monster, unless there's a potion effect */
					if (!potion_effect) {
						fatal_blow = mon_take_hit(mon, p, result.dmg,
												  note_dies);

						event_signal_hit(EVENT_HIT, result.dmg, PROJ_HURT,
										 fatal_blow, grid);

						/* Remember whether the last arrow to hit killed */
						if (archery) {
							p->killed_enemy_with_arrow = fatal_blow;
						}
					}

					if (!fatal_blow) {
						/* If it is still alive, then there is at least
						 * one target left on the trajectory*/
						targets_remaining = true;

						/* Alert the monster, even if no damage was done
						 * (if damage was done, then it was alerted by
						 * mon_take_hit() ) */
						if (result.dmg == 0) {
							make_alert(mon, 0);
						}

						/* Radiant arrows may stun light-sensitive monsters */
						if (radiance &&
							rf_has(mon->race->flags, RF_HURT_LIGHT) &&
							(result.dmg > 5)) {
							int will = monster_skill(mon, SKILL_WILL);
							if ((will <= 1) || one_in_(will)) {
								if (monster_is_visible(mon) &&
									(object_is_known(bow) ||
									 noticed_radiance)) {
									char m_name[80];
									monster_desc(m_name, sizeof(m_name), mon,
												 MDESC_CAPITAL);
									msg("%s contorts as the shining arrow strikes it!", m_name);
								}
								mon_add_stun(mon, result.dmg);
							}
						}
						
						/* Morgoth drops his iron crown if he is hit for 10 or
						 * more net damage twice */
						if (rf_has(mon->race->flags, RF_QUESTOR) &&
							!is_artifact_created(crown)) {
							if (result.dmg >= 10) {
								if (p->morgoth_hits == 0) {
									msg("The force of your %s knocks the Iron Crown off balance.", archery ? "shot" : "blow");
									p->morgoth_hits++;
								} else if (player->morgoth_hits == 1) {
									drop_iron_crown(mon, "You knock his crown from off his brow, and it falls to the ground nearby.");
									p->morgoth_hits++;
								}
							}
						}

						/* Message if applicable */
						if ((!potion_effect || (pdam > 0)) && !monster_is_visible(mon)) {
							message_pain(mon, pdam ? pdam : result.dmg);
						}

						/* Deal with crippling shot ability */
						if (archery
							&& player_active_ability(p, "Crippling Shot")
							&& (result.crit_dice >= 1) && (result.dmg > 0)
							&& !rf_has(mon->race->flags, RF_RES_CRIT)) {
							int power = 30 - (60 / (result.crit_dice + 2));
							if (skill_check(source_player(), power,
											monster_skill(mon, SKILL_WILL),
											source_monster(mon->midx)) > 0) {
								char m_name[80];
								monster_desc(m_name, sizeof(m_name), mon,
											 MDESC_DEFAULT);
								msg("Your shot cripples %s!", m_name);
								
								/* Slow the monster - the +1 is needed as a
								 * turn of this wears off immediately */
								mon_inc_timed(mon, MON_TMD_SLOW,
											  result.crit_dice + 1,
											  MON_TMD_FLG_NOMESSAGE);
							}							
						}
					}
					/* Stop looking if a monster was hit but not pierced */
					if (!result.pierce) {
						/* Continue checking trajectory, but without effect */
						ghost_arrow = true;

						/* Record resting place of arrow */
						final_grid = grid;
					}
				} else {
					/* There is at least one target left on the trajectory */
					targets_remaining = true;
				}

				/* We have missed a target, but could still hit something
				 * (with a penalty) */
				missed_monsters++;
			}
		}

		if (bow && !object_is_known(bow) && noticed_radiance) {
			char o_full_name[80];
			char o_short_name[80];
			object_desc(o_short_name, sizeof(o_short_name), bow, ODESC_BASE, p);
			object_know(bow);
			object_desc(o_full_name, sizeof(o_full_name), bow,
				ODESC_PREFIX | ODESC_FULL, p);
			msg("The arrow leaves behind a trail of light!");
			msg("You recognize your %s to be %s", o_short_name, o_full_name);
		}

		/* Break the truce if creatures see */
		break_truce(p, false);

		/* Set to auto-pickup */
		missile->notice |= OBJ_NOTICE_PICKUP;

		/* Drop (or break) near that location */
		chance = breakage_chance(missile, hit_wall);
		drop_near(cave, &missile, chance, final_grid, chance != 0, false);
	}

	/* Need to print this message even if the potion missed */
	if (!hit_body && is_potion) {
		msg("The bottle breaks.");
	}

	/* Have to set this here as well, just in case... */
	p->attacked = true;

    /* Provoke attacks of opportunity */
	if (archery) {
		p->upkeep->redraw |= (PR_ARC);

		if (player_active_ability(p, "Point Blank Archery")) {
			attacks_of_opportunity(p, first);
		} else {
			attacks_of_opportunity(p, loc(0, 0));
		}
	}
}


/**
 * Fire an object from the quiver, pack or floor at a target.
 */
void do_cmd_fire(struct command *cmd) {
	int dir, range;
	int shots = 1;

	struct object *bow = equipped_item_by_slot_name(player, "shooting");
	struct object *obj;
	bool radiance;

	/* Require a usable launcher */
	if (!bow || !player->state.ammo_tval) {
		msg("You have nothing to fire with.");
		return;
	}

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Fire which ammunition?",
			/* Error  */ "You have no suitable ammunition to fire.",
			/* Filter */ obj_can_fire,
			/* Choice */ USE_EQUIP)
		!= CMD_OK)
		return;

	/* Check the item being fired is usable by the player. */
	if (!item_is_available(obj)) {
		msg("That item is not within your reach.");
		return;
	}

	/* Check the ammo can be used with the launcher */
	if (obj->tval != player->state.ammo_tval) {
		msg("That ammo cannot be fired by your current weapon.");
		return;
	}

	/* Handle player fear */
	if (player->timed[TMD_AFRAID]) {
		msgt(MSG_AFRAID, "You are too afraid to aim properly!");
		return;
	}

	range = archery_range(bow);
	if (cmd_get_target(cmd, "target", &dir, range, false) == CMD_OK) {
		player_confuse_aim(player, &dir);
	} else {
		return;
	}

	/* Check for breaking an Oath of Mercy at the target */
	if ((dir == DIR_TARGET) && target_okay(range)) {
		struct loc target;
		struct monster *mon;

		target_get(&target);
		mon = square_monster(cave, target);
		if (mon && player_abort_for_mercy(player, mon)) {
			return;
		}
	}

	/* Determine if the bow has 'radiance' */
	radiance = of_has(bow->flags, OF_RADIANCE);

	ranged_helper(player, obj, dir, range, shots, true, radiance);
}


/**
 * Throw an object from the quiver, pack, floor, or, in limited circumstances,
 * the equipment.
 */
void do_cmd_throw(struct command *cmd) {
	int dir;
	int shots = 1;
	int range;
	int automatic = 0;
	struct object *obj;

	/*
	 * Get arguments.  Never default to showing the equipment as the first
	 * list (since throwing the equipped weapon leaves that slot empty will
	 * have to choose another source anyways).
	 */
	if (player->upkeep->command_wrk == USE_EQUIP)
		player->upkeep->command_wrk = USE_INVEN;
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Throw which item?",
			/* Error  */ "You have nothing to throw.",
			/* Filter */ obj_can_throw,
			/* Choice */ USE_EQUIP | USE_QUIVER | USE_INVEN | USE_FLOOR | SHOW_THROWING)
		!= CMD_OK)
		return;

	/* A cursed item can only be thrown if the curse is broken */
	if (handle_stickied_removal(player, obj)) {
		return;
	}

	range = throwing_range(obj);

	/* An automatic throw is not told of confusion */
	(void) cmd_get_arg_choice(cmd, "automatic", &automatic);

	if (cmd_get_target(cmd, "target", &dir, range, false) == CMD_OK) {
		if (automatic) {
			if (player->timed[TMD_CONFUSED]) {
				dir = ddd[randint0(8)];
			}
		} else {
			player_confuse_aim(player, &dir);
		}
		if (player->timed[TMD_AFRAID]) {
			msgt(MSG_AFRAID, "You are too afraid to aim properly!");
			return;
		}
	} else {
		return;
	}

	/* Refuse to throw at a peaceful target */
	if ((dir == DIR_TARGET) && target_okay(range)) {
		struct loc target;
		struct monster *mon;

		target_get(&target);
		mon = square_monster(cave, target);
		if (mon && rf_has(mon->race->flags, RF_PEACEFUL)) {
			char m_name[80];

			monster_desc(m_name, sizeof(m_name), mon, MDESC_DEFAULT);
			msg("You stop before you hit %s.", m_name);
			return;
		}

		/* Check for breaking an Oath of Mercy */
		if (mon && player_abort_for_mercy(player, mon)) {
			return;
		}
	}

	/* Take off equipment first.  From a quiver only the one thrown item
	 * comes off; it is split from the stack in flight, since an arrow
	 * put in the pack would rejoin the quiver at once */
	if (object_is_in_quiver(player, obj)) {
		char o_name[80];

		object_desc(o_name, sizeof(o_name), obj,
			ODESC_PREFIX | ODESC_FULL | ODESC_ALTNUM | (1 << 16), player);
		msgt(MSG_WIELD, "You have removed from your quiver %s (%c).",
			o_name, gear_to_label(player, obj));
	} else if (object_is_equipped(player->body, obj)) {
		obj = inven_takeoff(obj);
	}

	ranged_helper(player, obj, dir, range, shots, false, false);
}

/**
 * Front-end command which fires from the first quiver.
 */
void do_cmd_fire_quiver1(void) {
	struct object *bow = equipped_item_by_slot_name(player, "shooting");
	struct object *ammo = equipped_item_by_slot_name(player, "first quiver");

	/* Require a usable launcher */
	if (!bow || !player->state.ammo_tval) {
		msg("You have nothing to fire with.");
		return;
	}

	/* Require usable ammo */
	if (!ammo) {
		msg("You have no arrows in your 1st quiver.");
		return;
	}
	if (ammo->tval != player->state.ammo_tval) {
		msg("The ammunition in the first quiver is not compatible with your launcher.");
		return;
	}

	/* Fire! */
	cmdq_push(CMD_FIRE);
	cmd_set_arg_item(cmdq_peek(), "item", ammo);
}

/**
 * Front-end command which fires from the second quiver.
 */
void do_cmd_fire_quiver2(void) {
	struct object *bow = equipped_item_by_slot_name(player, "shooting");
	struct object *ammo = equipped_item_by_slot_name(player, "second quiver");

	/* Require a usable launcher */
	if (!bow || !player->state.ammo_tval) {
		msg("You have nothing to fire with.");
		return;
	}

	/* Require usable ammo */
	if (!ammo) {
		msg("You have no arrows in your 2nd quiver.");
		return;
	}
	if (ammo->tval != player->state.ammo_tval) {
		msg("The ammunition in the second quiver is not compatible with your launcher.");
		return;
	}

	/* Fire! */
	cmdq_push(CMD_FIRE);
	cmd_set_arg_item(cmdq_peek(), "item", ammo);
}

/**
 * Front-end command which fires at the nearest target with default ammo.
 */
void do_cmd_fire_at_nearest(void) {
	int dir = DIR_TARGET;
	struct object *ammo = NULL;
	struct object *bow = equipped_item_by_slot_name(player, "shooting");
	struct object *ammo1 = equipped_item_by_slot_name(player, "first quiver");
	struct object *ammo2 = equipped_item_by_slot_name(player, "second quiver");

	/* Require a usable launcher */
	if (!bow || !player->state.ammo_tval) {
		msg("You have nothing to fire with.");
		return;
	}

	/* Find first eligible ammo in the quiver */
	if (ammo1) {
		ammo = ammo1;
	} else if (ammo2) {
		ammo = ammo2;
	}

	/* Require usable ammo */
	if (!ammo) {
		msg("You have no ammunition in the quiver to fire.");
		return;
	}

	/* Require foe */
	if (!target_set_closest((TARGET_KILL | TARGET_QUIET), NULL,
			archery_range(bow))) return;

	/* Fire! */
	cmdq_push(CMD_FIRE);
	cmd_set_arg_item(cmdq_peek(), "item", ammo);
	cmd_set_arg_target(cmdq_peek(), "target", dir);
}

/**
 * Front-end command for "automatic" throwing
 *
 * Throws the first item in the inventory that is designed for throwing at the
 * current target, if set and in range, or the nearest monster that is in
 * range.
 */
void do_cmd_automatic_throw(void) {
	struct object *thrown;
	int nthrow = scan_items(&thrown, 1, player, USE_INVEN, obj_is_throwing);
	int range;

	if (nthrow <= 0) {
		msg("You don't have anything designed for throwing in your inventory.");
		return;
	}

	range = throwing_range(thrown);
	assert(range > 0);
	if (!target_okay(range)) {
		/*
		 * Get the nearest monster in range.  Could use
		 * target_set_closest(), but that would have the drawback of
		 * clearing the current target if there is nothing in range.
		 */
		struct point_set *targets = target_get_monsters(
			TARGET_KILL | TARGET_QUIET, NULL, false);
		struct monster *target = NULL;
		int target_range = range + 1;
		int ntgt = point_set_size(targets), i = 0;

		while (1) {
			if (i >= ntgt) {
				point_set_dispose(targets);
				if (!target) {
					msg("No clear target for automatic throwing.");
					return;
				}
				target_set_monster(target);
				health_track(player->upkeep, target);
				break;
			}
			if (!target && (distance(player->grid, targets->pts[i])
					< target_range)) {
				target = square_monster(cave, targets->pts[i]);
				assert(target);
			}
			++i;
		}
	}

	/* Throw! */
	cmdq_push(CMD_THROW);
	cmd_set_arg_item(cmdq_peek(), "item", thrown);
	cmd_set_arg_target(cmdq_peek(), "target", DIR_TARGET);
	cmd_set_arg_choice(cmdq_peek(), "automatic", 1);
}

/**
 * Arrows that Fletchery can improve: ordinary, with no positive accuracy.
 */
static bool obj_can_fletch(const struct object *obj)
{
	return (obj->tval == TV_ARROW) && !obj->artifact && !obj->ego &&
		(obj->att <= 0);
}

/**
 * Improve the arrows fletched so far, ending the work; `turns_left` is the
 * number of arrows not yet done.
 */
void finish_fletching(struct player *p, int turns_left)
{
	struct object *obj = p->upkeep->fletch_obj;
	int count;

	p->upkeep->fletching = 0;
	p->upkeep->fletch_obj = NULL;
	p->upkeep->redraw |= (PR_STATE);
	if (!obj || !object_is_carried(p, obj)) return;

	count = obj->number - turns_left;
	if (count > 0) {
		if (count == 1) {
			msg("You improve 1 arrow.");
		} else {
			msg("You improve %d arrows.", count);
		}

		/* Sil-Q always moves the improved arrows to the pack, even a
		 * whole stack from the quiver (cmd2.c:1925-1935) */
		{
			bool dummy;
			struct object *improved = gear_object_for_use(p, obj, count,
														  false, &dummy);
			improved->att = 3;
			inven_carry(p, improved, true, false);
			pack_overflow(improved);
		}
	} else {
		msg("You did not manage to improve any arrows.");
	}

	p->upkeep->notice |= (PN_COMBINE | PN_REORDER);
	p->upkeep->update |= (PU_BONUS | PU_INVEN);
	p->upkeep->redraw |= (PR_INVEN | PR_EQUIP);
}

/**
 * Improve a stack of arrows with Fletchery, one arrow a turn.
 */
void do_cmd_fletchery(struct command *cmd)
{
	struct object *obj;

	/* Continue the work */
	if (player->upkeep->fletching) {
		if (player->upkeep->fletching == 1) {
			msg("You complete your work.");
			finish_fletching(player, 0);
		} else {
			player->upkeep->fletching--;
		}

		/* Take a turn */
		player->upkeep->energy_use = z_info->move_energy;
		player->previous_action[0] = ACTION_MISC;
		player->upkeep->redraw |= (PR_STATE);
		return;
	}

	if (!player_active_ability(player, "Fletchery")) {
		msg("You need the ability 'fletchery' to use this command.");
		return;
	}

	/* Get arguments */
	if (cmd_get_item(cmd, "item", &obj,
			/* Prompt */ "Improve which arrows?",
			/* Error  */ "You need ordinary arrows to do that.",
			/* Filter */ obj_can_fletch,
			/* Choice */ USE_INVEN | USE_EQUIP)
		!= CMD_OK)
		return;

	/* Take a turn */
	player->upkeep->energy_use = z_info->move_energy;
	player->previous_action[0] = ACTION_MISC;

	msg("You begin straightening and adjusting the feathering of the arrows.");

	/* One more turn for each arrow */
	player->upkeep->fletch_obj = obj;
	player->upkeep->fletching = obj->number;
	cmd_set_repeat(obj->number);
	player->upkeep->redraw |= (PR_STATE);
}
