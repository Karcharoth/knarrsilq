/**
 * \file player-history.c
 * \brief Character auto-history creation, management, and display
 *
 * Copyright (c) 2007 J.D. White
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
#include "game-world.h"
#include "init.h"
#include "obj-desc.h"
#include "obj-knowledge.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-util.h"
#include "player-history.h"

/**
 * Memory allocation constants.
 */
#define HISTORY_LEN_INIT		20
#define HISTORY_LEN_INCR		20

/**
 * Initialise an empty history list.
 */
static void history_init(struct player_history *h)
{
	h->next = 0;
	h->length = HISTORY_LEN_INIT;
	h->entries = mem_zalloc(h->length * sizeof(*h->entries));
}

/**
 * Increase the history array size.
 */
static void history_realloc(struct player_history *h)
{
	h->length += HISTORY_LEN_INCR;
	h->entries = mem_realloc(h->entries,
			h->length * sizeof *h->entries);
}

/**
 * Clear any existing history.
 */
void history_clear(struct player *p)
{
	struct player_history *h = &p->hist;

	if (h->entries) {
		mem_free(h->entries);
		h->entries = NULL;
	}

	h->next = 0;
	h->length = 0;
}

/**
 * Add an entry with text `text` to the history list, with type `type`
 * ("HIST_xxx" in player-history.h), and artifact number `id` (0 for
 * everything else).
 *
 * Return true on success.
 */
bool history_add_full(struct player *p,
		bitflag *type,
		int aidx,
		int dlev,
		int turnno,
		const char *text)
{
	struct player_history *h = &p->hist;

	/* Allocate or expand the history list if needed */
	if (!h->entries)
		history_init(h);
	else if (h->next == h->length)
		history_realloc(h);

	/* Add entry */
	hist_copy(h->entries[h->next].type, type);
	h->entries[h->next].dlev = dlev;
	h->entries[h->next].a_idx = aidx;
	h->entries[h->next].turn = turnno;
	my_strcpy(h->entries[h->next].event,
			text,
			sizeof(h->entries[h->next].event));

	h->next++;

	return true;
}

/**
 * Add an entry to the history ledger with specified bitflags.
 */
static bool history_add_with_flags(struct player *p,
		const char *text,
		bitflag flags[HIST_SIZE],
		const struct artifact *artifact)
{
	return history_add_full(p,
		flags,
		artifact ? artifact->aidx : 0,
		p->depth,
		p->turn,
		text);
}

/**
 * Adds an entry to the history ledger.
 */
bool history_add(struct player *p, const char *text, int type)
{
	bitflag flags[HIST_SIZE];
	hist_wipe(flags);
	hist_on(flags, type);

	return history_add_with_flags(p, text, flags, NULL);
}

/**
 * Returns true if the artifact is KNOWN in the history log.
 */
bool history_is_artifact_known(struct player *p, const struct artifact *artifact)
{
	struct player_history *h = &p->hist;

	size_t i = h->next;
	assert(artifact);

	while (i--) {
		if (hist_has(h->entries[i].type, HIST_ARTIFACT_KNOWN) &&
				h->entries[i].a_idx == artifact->aidx)
			return true;
	}

	return false;
}

/**
 * Mark artifact as known.
 */
static bool history_mark_artifact_known(struct player_history *h,
		const struct artifact *artifact)
{
	assert(artifact);

	size_t i = h->next;
	while (i--) {
		if (h->entries[i].a_idx == artifact->aidx) {
			hist_off(h->entries[i].type, HIST_ARTIFACT_UNKNOWN);
			hist_on(h->entries[i].type, HIST_ARTIFACT_KNOWN);
			return true;
		}
	}

	return false;
}

/**
 * Utility function for history_add_artifact(): get artifact name
 */
static void get_artifact_name(char *buf, size_t len, const struct artifact *artifact)
{
	struct object body = OBJECT_NULL;

	struct object *fake = &body;

	/* Make fake artifact for description purposes */
	make_fake_artifact(fake, artifact);

	ident(fake);
	object_desc(buf, len, fake, ODESC_PREFIX | ODESC_BASE | ODESC_SPOIL,
		NULL);

	object_wipe(fake);
}

/**
 * Find the artifact of a history entry from its name and the entry's text.
 * Artifact names need not be unique; when several artifacts share the name,
 * choose the one whose full description appears in the text.  Describing
 * an artifact uses the random number generator, so its state is kept.
 */
const struct artifact *history_lookup_artifact(const char *name,
		const char *text)
{
	const struct artifact *first = NULL, *found = NULL;
	bool quick = Rand_quick;
	uint32_t value = Rand_value, index = state_i, state[RAND_DEG];
	int i, count = 0;

	for (i = 0; i < z_info->a_max; i++) {
		if (a_info[i].name && streq(name, a_info[i].name)) {
			if (!first) first = &a_info[i];
			count++;
		}
	}
	if (!first) return lookup_artifact_name(name);
	if (count == 1) return first;

	memcpy(state, STATE, sizeof(state));
	for (i = 0; i < z_info->a_max && !found; i++) {
		const struct artifact *art = &a_info[i];
		char o_name[80];

		if (!art->name || !streq(name, art->name)) continue;
		get_artifact_name(o_name, sizeof(o_name), art);
		if (strstr(text, o_name)) found = art;
	}
	Rand_quick = quick;
	Rand_value = value;
	state_i = index;
	memcpy(STATE, state, sizeof(state));
	return found ? found : first;
}

/**
 * Add an artifact to the history log.
 *
 * Call this to add an artifact to the history list or make the history
 * entry visible.
 */
void history_find_artifact(struct player *p, const struct object *obj)
{
	const struct artifact *artifact = obj->artifact;

	assert(artifact != NULL);

	/* Try revealing any existing artifact, otherwise log it */
	if (!history_mark_artifact_known(&p->hist, artifact)) {
		char o_name[80];
		char text[120];

		get_artifact_name(o_name, sizeof(o_name), artifact);

		/* Note the depth the artefact was made at, if not this one */
		if (obj->origin_depth == p->depth) {
			strnfmt(text, sizeof(text), "Found %s", o_name);
		} else {
			strnfmt(text, sizeof(text), "Found %s (from %d ft)", o_name,
				obj->origin_depth * 50);
		}

		bitflag flags[HIST_SIZE];
		hist_wipe(flags);
		hist_on(flags, HIST_ARTIFACT_KNOWN);

		history_add_with_flags(p, text, flags, artifact);
	}
}

/**
 * Add the entries that head the history of a new character: the name and
 * race, and the date the character entered Angband.
 */
void history_add_birth(struct player *p)
{
	static const char *months[] = { "Jan", "Feb", "Mar", "Apr", "May",
		"Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	time_t ct = time((time_t*)0);
	struct tm *now = localtime(&ct);

	history_add(p, format("%s of the %s", p->full_name, p->race->name),
		HIST_PLAYER_BIRTH);
	history_add(p, format("Entered Angband on %d %s %d", now->tm_mday,
		months[now->tm_mon], now->tm_year + 1900), HIST_PLAYER_BIRTH);
}

/**
 * Present a copy of the history fot UI use
 */
size_t history_get_list(struct player *p, struct history_info **list)
{
	struct player_history *h = &p->hist;

	*list = h->entries;
	return h->next;
}
