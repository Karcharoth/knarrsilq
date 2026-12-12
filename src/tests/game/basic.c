/* game/basic.c */

#include "unit-test.h"
#include "unit-test-data.h"
#include "test-utils.h"

#include <stdio.h>
#include "cave.h"
#include "cmd-core.h"
#include "game-event.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "obj-gear.h"
#include "obj-init.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-smith.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "savefile.h"
#include "player.h"
#include "player-birth.h"
#include "player-timed.h"
#include "z-util.h"

static void event_message(game_event_type type, game_event_data *data, void *user) {
	printf("Message: %s\n", data->message.msg);
}

static void println(const char *str) {
	printf("%s\n", str);
}

static int choose_direction(struct chunk *c, struct player *p) {
	int dir = 0;

	while (1) {
		struct loc grid;

		if (dir >= 9) {
			return -1;
		}
		grid.x = p->grid.x + ddx_ddd[dir];
		grid.y = p->grid.y + ddy_ddd[dir];
		if (square_isempty(c, grid)) {
			return ddd[dir];
		}
		++dir;
	}
}

static int reverse_direction(int dir) {
	int rdir[10] = { 5, 9, 8, 7, 6, 5, 4, 3, 2, 1 };

	return (dir >= 0 && dir <= 9) ? rdir[dir] : -1;
}

static void reset_before_load(void) {
	play_again = true;
	wipe_mon_list(cave, player);
	cleanup_angband();
	init_angband();
	play_again = false;
}

int setup_tests(void **state) {
	/* Register a basic error handler */
	plog_aux = println;

	/* Register some display functions */
	event_add_handler(EVENT_MESSAGE, event_message, NULL);
	event_add_handler(EVENT_INITSTATUS, event_message, NULL);

	/* Init the game */
	set_file_paths();
	init_angband();
#ifdef UNIX
	/* Necessary for creating the randart file. */
	create_needed_dirs();
#endif

	return 0;
}

int teardown_tests(void *state) {
	file_delete("Test1");
	file_delete("Test2");
	file_delete("Test3");
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

static int test_newgame(void *state) {

	/* Try making a new game */
	eq(player_make_simple(NULL, NULL, "Tester"), true);

	eq(player->is_dead, false);
	prepare_next_level(player);
	on_new_level();
	notnull(cave);
	eq(player->chp, player->mhp);
	eq(player->timed[TMD_FOOD], PY_FOOD_FULL - 1);

	/* Should be all set up to save properly now */
	eq(savefile_save("Test1"), true);

	/* Make sure it saved properly */
	eq(file_exists("Test1"), true);

	ok;
}

static int test_loadgame(void *state) {
	reset_before_load();

	/* Try loading the just-saved game */
	eq(savefile_load("Test1", false), true);

	eq(player->is_dead, false);
	notnull(cave);
	eq(player->chp, player->mhp);
	eq(player->timed[TMD_FOOD], PY_FOOD_FULL - 1);

	ok;
}

static int test_step(void *state) {
	int dir;

	reset_before_load();

	/* Load the saved game */
	eq(savefile_load("Test1", false), true);

	dir = choose_direction(cave, player);
	if (dir >= 0) {
		cmdq_push(CMD_WALK);
		cmd_set_arg_direction(cmdq_peek(), "direction", dir);
		run_game_loop();
		cmdq_push(CMD_WALK);
		cmd_set_arg_direction(cmdq_peek(), "direction",
			reverse_direction(dir));
		run_game_loop();
	}
	eq(player->depth, 1);

	ok;
}

static int test_drop_pickup(void *state) {
	int dir;

	reset_before_load();

	/* Load the saved game */
	eq(savefile_load("Test1", false), true);

	dir = choose_direction(cave, player);
	player->opts.opt[OPT_pickup_inven] = true;
	if (dir >= 0) {
		cmdq_push(CMD_WALK);
		cmd_set_arg_direction(cmdq_peek(), "direction", dir);
		run_game_loop();
		if (player->upkeep->inven[0]->number > 1) {
			cmdq_push(CMD_DROP);
			cmd_set_arg_item(cmdq_peek(), "item",
				player->upkeep->inven[0]);
			cmd_set_arg_number(cmdq_peek(), "quantity", 1);
			run_game_loop();
			eq(square_object(cave, player->grid)->number, 1);
			cmdq_push(CMD_AUTOPICKUP);
			run_game_loop();
		}
		null(square_object(cave, player->grid));
	}

	ok;
}

static int test_drop_eat(void *state) {
	int num = 0;
	int dir;

	reset_before_load();

	/* Load the saved game */
	eq(savefile_load("Test1", false), true);
	num = player->upkeep->inven[0]->number;

	dir = choose_direction(cave, player);
	if (dir >= 0) {
		cmdq_push(CMD_WALK);
		cmd_set_arg_direction(cmdq_peek(), "direction", dir);
		run_game_loop();
		cmdq_push(CMD_DROP);
		cmd_set_arg_item(cmdq_peek(), "item", player->upkeep->inven[0]);
		cmd_set_arg_number(cmdq_peek(), "quantity",
					   player->upkeep->inven[0]->number);
		run_game_loop();
		eq(square_object(cave, player->grid)->number, num);
		cmdq_push(CMD_EAT);
		cmd_set_arg_item(cmdq_peek(), "item",
					 square_object(cave, player->grid));
		run_game_loop();
		if (num > 1) {
			eq(square_object(cave, player->grid)->number, num - 1);
		} else {
			null(square_object(cave, player->grid));
		}
	}

	ok;
}

/* Append a smithed artifact record as smithing does; return its index */
static int add_smithed_artifact(const char *name, int tval, int sval)
{
	struct artifact tmpl;
	int aidx = z_info->a_max;

	memset(&tmpl, 0, sizeof(tmpl));
	tmpl.name = (char *) name;
	tmpl.tval = tval;
	tmpl.sval = sval;
	tmpl.pval = 2;
	tmpl.att = 3;
	tmpl.dd = 2;
	tmpl.ds = 5;
	tmpl.weight = 70;
	tmpl.cost = 1234;
	tmpl.level = 0;
	tmpl.rarity = 1;
	tmpl.category = ARTIFACT_SELF_MADE;
	tmpl.modifiers[0] = 1;
	tmpl.el_info[ELEM_FIRE].res_level = 1;
	of_on(tmpl.flags, OF_FREE_ACT);
	tmpl.slays = mem_zalloc(z_info->slay_max * sizeof(bool));
	tmpl.slays[1] = true;
	add_ability(&tmpl.abilities, abilities);
	z_info->a_max = aidx + 1;
	a_info = mem_realloc(a_info, z_info->a_max * sizeof(*a_info));
	aup_info = mem_realloc(aup_info, z_info->a_max * sizeof(*aup_info));
	memset(&a_info[aidx], 0, sizeof(a_info[aidx]));
	artefact_copy(&a_info[aidx], &tmpl);
	a_info[aidx].name = string_make(tmpl.name);
	a_info[aidx].aidx = aidx;
	aup_info[aidx].aidx = aidx;
	aup_info[aidx].created = true;
	mem_free(tmpl.slays);
	release_ability_list(tmpl.abilities);
	player->self_made_arts++;
	return aidx;
}

/* Put an object of the given smithed artifact in the pack */
static void carry_smithed_artifact(int aidx)
{
	struct object *obj = object_new();

	object_prep(obj, lookup_kind(a_info[aidx].tval, a_info[aidx].sval), 0,
		MINIMISE);
	obj->artifact = &a_info[aidx];
	inven_carry(player, obj, false, false);
}

/* Smithed artifacts are kept in the savefile */
static int test_smithed_save(void *state) {
	struct object *obj, *found = NULL;
	const struct artifact *art;
	int tval, sval, i, file_max = z_info->a_file_max;

	notnull(player->gear);
	tval = player->gear->tval;
	sval = player->gear->sval;
	carry_smithed_artifact(add_smithed_artifact("of Testing", tval, sval));

	eq(savefile_save("Test2"), true);
	reset_before_load();
	eq(z_info->a_max, file_max);
	eq(savefile_load("Test2", false), true);

	/* The record is back, identical */
	eq(z_info->a_max, file_max + 1);
	eq(player->self_made_arts, 1);
	art = &a_info[file_max];
	require(streq(art->name, "of Testing"));
	eq(art->aidx, file_max);
	eq(art->tval, tval);
	eq(art->sval, sval);
	eq(art->pval, 2);
	eq(art->att, 3);
	eq(art->dd, 2);
	eq(art->ds, 5);
	eq(art->weight, 70);
	eq(art->cost, 1234);
	eq(art->level, 0);
	eq(art->rarity, 1);
	eq(art->category, ARTIFACT_SELF_MADE);
	eq(art->modifiers[0], 1);
	eq(art->el_info[ELEM_FIRE].res_level, 1);
	require(of_has(art->flags, OF_FREE_ACT));
	notnull(art->slays);
	require(art->slays[1]);
	null(art->brands);
	notnull(art->abilities);
	require(streq(art->abilities->name, abilities->name));
	null(art->abilities->next);
	require(aup_info[file_max].created);
	for (obj = player->gear; obj; obj = obj->next) {
		if (obj->artifact == art) found = obj;
	}
	notnull(found);

	/*
	 * Random generation never chooses it: with every other artifact
	 * already made and this one free, level 0 and rarity 1, no object
	 * of its kind becomes it
	 */
	for (i = 0; i < z_info->a_max; i++) {
		aup_info[i].created = true;
	}
	aup_info[file_max].created = false;
	for (i = 0; i < 500; i++) {
		obj = object_new();
		object_prep(obj, lookup_kind(tval, sval), 40, RANDOMISE);
		player->num_artefacts = 0;
		apply_magic(obj, 40, true, true, true);
		require(obj->artifact != art);
		object_delete(NULL, &obj);
	}
	ok;
}

/*
 * A dead character's smithed artifacts are not inherited: a new character
 * born from that save can smith, save and load again
 */
static int test_smithed_dead(void *state) {
	int tval, sval, file_max = z_info->a_file_max;

	player->is_dead = true;
	eq(savefile_save("Test3"), true);
	reset_before_load();
	eq(savefile_load("Test3", false), true);
	eq(player->is_dead, true);
	eq(z_info->a_max, file_max + 1);

	/* Birth removes the old record */
	eq(player_make_simple(NULL, NULL, "Tester"), true);
	eq(z_info->a_max, file_max);
	eq(player->self_made_arts, 0);
	prepare_next_level(player);
	on_new_level();

	notnull(player->gear);
	tval = player->gear->tval;
	sval = player->gear->sval;
	carry_smithed_artifact(add_smithed_artifact("of Testing", tval, sval));
	eq(savefile_save("Test3"), true);
	reset_before_load();
	eq(savefile_load("Test3", false), true);
	eq(z_info->a_max, file_max + 1);
	eq(player->self_made_arts, 1);
	ok;
}

const char *suite_name = "game/basic";
struct test tests[] = {
	{ "newgame", test_newgame },
	{ "loadgame", test_loadgame },
	{ "step", test_step },
	{ "droppickup", test_drop_pickup },
	{ "dropeat", test_drop_eat },
	{ "smithedsave", test_smithed_save },
	{ "smitheddead", test_smithed_dead },
	{ NULL, NULL }
};
