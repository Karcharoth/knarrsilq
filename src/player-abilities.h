/**
 * \file player-abilities.h
 * \brief Player abilities
 *
 * Copyright (c) 1997-2020 Ben Harrison, James E. Wilson, Robert A. Koeneke,
 * Nick McConnell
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

#ifndef INCLUDED_PLAYER_ABILITIES_H
#define INCLUDED_PLAYER_ABILITIES_H

/**
 * Ability
 */
struct ability {
	struct ability *next;
	char *name;
	char *desc;
	uint8_t skill;
	uint8_t level;
	bool active;
	bool last;
	struct ability *prerequisites;
	int prereq_index[MAX_PREREQS];		/* Temporary field for parsing */
	struct poss_item *poss_items;
};

extern struct ability *abilities;

/**
 * Oaths: the oath sworn on taking the Oath ability, and the bits recording
 * which oaths have been broken (whether or not they were sworn)
 */
enum {
	OATH_NONE = 0,
	OATH_MERCY,
	OATH_SILENCE,
	OATH_IRON,
	OATH_MAX
};

#define OATH_MERCY_FLAG		0x01
#define OATH_SILENCE_FLAG	0x02
#define OATH_IRON_FLAG		0x04

extern const char *oath_name[OATH_MAX];
extern const char *bane_names[];
extern const char *oath_desc1[OATH_MAX];
extern const char *oath_desc2[OATH_MAX];
extern const char *oath_reward[OATH_MAX];

/**
 * ability_predicate is a function pointer which tests a given ability to
 * see if the predicate in question is true.
 */
typedef bool (*ability_predicate)(const struct ability *test);

struct ability *lookup_ability(int skill, const char *name);
bool applicable_ability(struct ability *ability, struct object *obj);
struct ability *locate_ability(struct ability *ability, struct ability *test);
void add_ability(struct ability **set, struct ability *add);
void activate_ability(struct ability **set, struct ability *activate);
void remove_ability(struct ability **ability, struct ability *remove);
bool player_has_ability(struct player *p, struct ability *ability);
int player_active_ability(struct player *p, const char *name);
bool player_has_prereq_abilities(struct player *p, struct ability *ability);
int player_ability_cost(struct player *p, struct ability *ability);
bool player_can_gain_ability(struct player *p, struct ability *ability);
bool player_gain_ability(struct player *p, struct ability *ability);
bool player_oath_broken(const struct player *p, int oath);
bool player_chosen_oath(const struct player *p, int oath);
bool player_oath_kept(const struct player *p, int oath);
void player_set_oath_broken(struct player *p, int oath);
void release_ability_list(struct ability *head);
struct ability *copy_ability_list(const struct ability *head);

extern struct file_parser ability_parser;

#endif /* !INCLUDED_PLAYER_ABILITIES_H */
