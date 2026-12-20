/* player/project */
/* Projections on the player, monsters and terrain (Sil-Q spells1.c
 * resist_*, *_dam_pure, project_m, project_f and project). */
#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effects.h"
#include "game-event.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-msg.h"
#include "mon-predicate.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-abilities.h"
#include "player-attack.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"
#include "source.h"
#include "target.h"
#include "trap.h"
#include "z-rand.h"

static struct loc start;

/* Start the random numbers from a fixed point, so that a test which needs
 * certain rolls gets the same ones whatever ran before it */
static void seed_rng(uint32_t seed)
{
	Rand_quick = false;
	state_i = 0;
	Rand_state_init(seed);
}

#define MAX_MSGS 16

static char msgs[MAX_MSGS][256];
static int n_msgs;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (data->message.msg && n_msgs < MAX_MSGS) {
		my_strcpy(msgs[n_msgs++], data->message.msg, sizeof(msgs[0]));
	}
}

int setup_tests(void **state) {
	int i, x, y;

	set_file_paths();
	init_angband();
#ifdef UNIX
	create_needed_dirs();
#endif
	seed_rng(105);
	if (!player_make_simple(NULL, NULL, "Tester")) {
		cleanup_angband();
		return 1;
	}
	prepare_next_level(player);
	on_new_level();
	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	start = loc(cave->width / 2, cave->height / 2);
	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		if (mon->race) delete_monster_idx(cave, i);
	}
	for (x = -3; x <= 3; x++) {
		for (y = -1; y <= 1; y++) {
			struct loc grid = loc_sum(start, loc(x, y));
			square_set_feat(cave, grid, FEAT_FLOOR);
			square_remove_all_traps(cave, grid);
		}
	}
	monster_swap(player->grid, start);
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

/* Undo what an earlier test may have left behind when it failed part way,
 * and fix the random numbers */
static void fresh(uint32_t seed)
{
	int i, x, y;

	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		if (mon->race) delete_monster_idx(cave, i);
	}
	for (x = -3; x <= 3; x++) {
		for (y = -1; y <= 1; y++) {
			struct loc grid = loc_sum(start, loc(x, y));
			square_set_feat(cave, grid, FEAT_FLOOR);
			square_remove_all_traps(cave, grid);
		}
	}
	if (!loc_eq(player->grid, start)) monster_swap(player->grid, start);
	remove_ability(&player->abilities,
		lookup_ability(SKILL_MELEE, "Knock Back"));
	for (i = 0; i < player->body.count; i++) {
		player->body.slots[i].obj = NULL;
	}
	player->timed[TMD_BLIND] = 0;
	player->timed[TMD_OPP_FIRE] = 0;
	target_set_location(loc(0, 0));
	player->upkeep->update |= (PU_BONUS | PU_UPDATE_VIEW);
	update_stuff(player);
	n_msgs = 0;
	seed_rng(seed);
}

/* Temporary opposition adds one before vulnerability is converted
 * (spells1.c:1095-1108) */
static int test_opposition(void *state) {
	int base;

	fresh(1);
	base = player->state.el_info[ELEM_FIRE].res_level;

	eq(base, 1);
	player->timed[TMD_OPP_FIRE] = 10;
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	eq(player->state.el_info[ELEM_FIRE].res_level, 2);
	player->timed[TMD_OPP_FIRE] = 0;
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	ok;
}

/* Vulnerability multiplies damage (spells1.c:1189-1192) */
static int test_vulnerability(void *state) {
	int i, saved;

	fresh(2);
	saved = player->state.el_info[ELEM_FIRE].res_level;

	/* Equipment total -1 becomes -3: triple damage */
	player->state.el_info[ELEM_FIRE].res_level = -3;
	for (i = 0; i < 50; i++) {
		int dam = adjust_dam(player, 3, 4, PROJ_FIRE);
		require(dam >= 9 && dam <= 36);
		eq(dam % 3, 0);
	}
	player->state.el_info[ELEM_FIRE].res_level = saved;
	ok;
}

/* Darkness divides by the light of the grid, at least 1
 * (spells1.c:1147-1157) */
static int test_dark_unlit(void *state) {
	int i;

	fresh(3);

	cave->squares[player->grid.y][player->grid.x].light = 0;
	for (i = 0; i < 50; i++) {
		int dam = adjust_dam(player, 3, 4, PROJ_DARK);
		require(dam >= 3 && dam <= 12);
	}
	cave->squares[player->grid.y][player->grid.x].light = 2;
	for (i = 0; i < 50; i++) {
		int dam = adjust_dam(player, 4, 4, PROJ_DARK);
		require(dam >= 2 && dam <= 8);
	}
	ok;
}

/* Stun from sound adds up (spells1.c:409-413, 2808-2826) */
static int test_monster_stun(void *state) {
	struct loc grid = loc_sum(start, loc(2, 0));
	struct monster *mon;
	bool hit, obvious;

	fresh(4);
	mon = t_add_monster(cave, grid, "Easterling warrior");

	require(mon);
	mon->hp = mon->maxhp = 30000;
	mon->m_timed[MON_TMD_STUN] = 0;
	project_m(source_player(), 0, grid, 3, 1, 0, PROJ_SOUND, 0, &hit,
		&obvious);
	eq(mon->m_timed[MON_TMD_STUN], 3);
	project_m(source_player(), 0, grid, 2, 1, 0, PROJ_SOUND, 0, &hit,
		&obvious);
	eq(mon->m_timed[MON_TMD_STUN], 5);
	delete_monster(cave, grid);
	ok;
}

/* Confusion adds up, to at most 200 (spells1.c:2858-2861, D-73): a
 * success on an already confused monster adds at least 11, which a
 * maximum of old and new at this difficulty could not give */
static int test_monster_confusion(void *state) {
	struct loc grid = loc_sum(start, loc(2, 0));
	struct monster *mon;
	bool hit, obvious;
	int i;

	fresh(5);
	mon = t_add_monster(cave, grid, "Easterling warrior");

	require(mon);
	mon->hp = mon->maxhp = 30000;
	for (i = 0; i < 50; i++) {
		mon->m_timed[MON_TMD_CONF] = 150;
		project_m(source_player(), 0, grid, 0, 0, 20, PROJ_CONFUSION, 0,
			&hit, &obvious);
		if (mon->m_timed[MON_TMD_CONF] != 150) break;
	}
	require(i < 50);
	require(mon->m_timed[MON_TMD_CONF] >= 161);
	require(mon->m_timed[MON_TMD_CONF] <= 200);
	delete_monster(cave, grid);
	ok;
}

/* Blasting a closed door leaves a broken door (spells1.c:1917-1932) */
static int test_blast_door(void *state) {
	struct loc grid = loc_sum(start, loc(1, 0));

	fresh(6);

	square_set_feat(cave, grid, FEAT_CLOSED);
	project_f(source_player(), grid, 100, PROJ_KILL_WALL);
	require(square_isbrokendoor(cave, grid));
	square_set_feat(cave, grid, FEAT_FLOOR);
	ok;
}

/* Door-locking closes an open door and locks it in one go
 * (spells1.c:1651-1705) */
static int test_lock_door(void *state) {
	struct loc grid = loc_sum(start, loc(1, 0));

	fresh(7);

	square_set_feat(cave, grid, FEAT_OPEN);
	project_f(source_player(), grid, 100, PROJ_LOCK_DOOR);
	require(square_iscloseddoor(cave, grid));
	require(square_islockeddoor(cave, grid));
	square_remove_all_traps(cave, grid);
	square_set_feat(cave, grid, FEAT_FLOOR);
	ok;
}

/* Put a monster with the given hit points near the player */
static struct monster *victim(const char *name, int dx, int dy, int hp,
		bool visible)
{
	struct monster *mon = t_add_monster(cave, loc_sum(start, loc(dx, dy)),
		name);

	/* Show what is left from before */
	show_monster_messages();

	mon->hp = hp;
	if (visible) {
		mflag_on(mon->mflag, MFLAG_VISIBLE);
	} else {
		mflag_off(mon->mflag, MFLAG_VISIBLE);
	}
	return mon;
}

/* Project five points of damage at a square, from the player or a monster */
static void hit_with_five(struct source origin, int dx, int dy)
{
	bool hit, obvious;

	project_m(origin, 0, loc_sum(start, loc(dx, dy)), 5, 1, 0, PROJ_ARROW,
		0, &hit, &obvious);
}

static int count_msgs(const char *text)
{
	int i, n = 0;

	for (i = 0; i < n_msgs; i++) {
		if (strstr(msgs[i], text)) n++;
	}
	return n;
}

/* A monster dies at no hit points left, and each death by a projection of
 * the player prints one line (spells1.c:3049-3062, xtra2.c:2484-2506) */
static int test_player_kill_message(void *state) {
	int hp, seen;

	fresh(8);

	for (seen = 0; seen < 2; seen++) {
		for (hp = 4; hp <= 6; hp++) {
			const char *line = seen ? " dies." :
				"You hear a scream of agony!";

			victim("Orc soldier", 2, 0, hp, seen);
			n_msgs = 0;
			hit_with_five(source_player(), 2, 0);
			show_monster_messages();
			eq(count_msgs(line), hp <= 5 ? 1 : 0);
			eq(count_msgs("slain"), 0);
			if (hp <= 5) eq(n_msgs, 1);
			eq(square_monster(cave, loc_sum(start, loc(2, 0))) == NULL,
				hp <= 5);
			delete_monster(cave, loc_sum(start, loc(2, 0)));
		}
	}
	ok;
}

/* So does each death by a projection of another monster
 * (spells1.c:2988-3021) */
static int test_monster_kill_message(void *state) {
	struct monster *archer;
	int hp, seen;

	fresh(9);
	archer = victim("Orc archer", -2, 0, 20, true);

	for (seen = 0; seen < 2; seen++) {
		for (hp = 4; hp <= 5; hp++) {
			victim("Orc soldier", 2, 0, hp, seen);
			n_msgs = 0;
			hit_with_five(source_monster(archer->midx), 2, 0);
			show_monster_messages();
			eq(n_msgs, 1);
			eq(count_msgs(seen ? " dies." :
				"You hear a scream of agony!"), 1);
		}
	}
	delete_monster(cave, loc_sum(start, loc(-2, 0)));
	ok;
}

/* Unseen deaths are counted together whatever the races
 * (spells1.c:4384-4401); seen ones are not */
static int test_several_screams(void *state) {
	fresh(10);
	victim("Orc soldier", 2, 0, 1, false);
	victim("Wolf", 2, 1, 1, false);
	n_msgs = 0;
	hit_with_five(source_player(), 2, 0);
	hit_with_five(source_player(), 2, 1);
	show_monster_messages();
	eq(n_msgs, 1);
	require(streq(msgs[0], "You hear several screams of agony!"));

	victim("Orc soldier", 2, 0, 1, true);
	victim("Wolf", 2, 1, 1, true);
	n_msgs = 0;
	hit_with_five(source_player(), 2, 0);
	hit_with_five(source_player(), 2, 1);
	show_monster_messages();
	eq(n_msgs, 2);
	eq(count_msgs(" dies."), 2);
	ok;
}

/* A fall into a chasm prints one line if seen, and none if not; a fatal one
 * gives experience (monster2.c:1826-1878) */
static int test_chasm_fall(void *state) {
	struct loc from = loc_sum(start, loc(1, 0));
	struct loc to = loc_sum(start, loc(2, 0));
	int seen, hp, morale;

	fresh(11);

	/* Light the squares, so that only blindness hides the monster */
	square_set_feat(cave, to, FEAT_CHASM);
	sqinfo_on(square(cave, from)->info, SQUARE_GLOW);
	sqinfo_on(square(cave, to)->info, SQUARE_GLOW);
	player->upkeep->update |= PU_UPDATE_VIEW;
	update_stuff(player);
	for (seen = 0; seen < 2; seen++) {
		/* Moving updates the monster's visibility */
		player->timed[TMD_BLIND] = seen ? 0 : 50;
		for (hp = 1; hp <= 200; hp += 199) {
			for (morale = -201; morale <= -200; morale++) {
				struct monster *mon = victim("Orc soldier", 1, 0, hp, seen);
				int32_t exp = player->kill_exp;

				mon->morale = morale;
				n_msgs = 0;
				monster_swap(from, to);
				show_monster_messages();
				require(!square_monster(cave, to));
				eq(player->kill_exp > exp, hp == 1);
				eq(n_msgs, seen);
				if (!seen) continue;
				require(streq(msgs[0], morale < -200 ?
					"The Orc soldier leaps into the abyss!" :
					"The Orc soldier topples into the abyss!"));
			}
		}
	}
	square_set_feat(cave, to, FEAT_FLOOR);
	ok;
}

/* Pushing a monster into a chasm is the end of it, whatever pushed it: a blow
 * with Knock Back (cmd1.c:4412-4416), a horn of force (use-obj.c:692-760) or
 * a projection of force */
static int test_chasm_push(void *state) {
	struct loc near = loc_sum(start, loc(1, 0));
	struct object *weapon = object_new();
	struct ability *knock = lookup_ability(SKILL_MELEE, "Knock Back");
	int weapon_slot = slot_by_name(player, "weapon");
	int how, hp, i;
	bool ident = false;

	fresh(12);

	object_prep(weapon, lookup_kind(TV_SWORD,
		lookup_sval(TV_SWORD, "Longsword")), 0, MINIMISE);
	weapon->number = 1;
	weapon->weight = 500;
	player->body.slots[weapon_slot].obj = weapon;
	add_ability(&player->abilities, knock);
	locate_ability(player->abilities, knock)->active = true;
	for (i = 2; i <= 3; i++) {
		int y;

		for (y = -1; y <= 1; y++) {
			square_set_feat(cave, loc_sum(start, loc(i, y)), FEAT_CHASM);
		}
	}
	square_set_feat(cave, near, FEAT_FLOOR);

	for (how = 0; how < 3; how++) {
		for (hp = 1; hp <= 5000; hp += 4999) {
			/* A fatal blow does not push */
			if (how == 0 && hp == 1) continue;
			for (i = 0; i < 200; i++) {
				struct monster *mon = square_monster(cave, near);

				ident = false;

				if (!mon) mon = victim("Orc soldier", 1, 0, hp, true);
				mon->hp = hp;
				mon->maxhp = 100;
				n_msgs = 0;
				player->chp = player->mhp;
				player->state.skill_use[SKILL_MELEE] = 60;
				player->state.stat_use[STAT_STR] = 20;
				if (how == 0) {
					py_attack_real(player, near, ATT_MAIN);
				} else if (how == 1) {
					target_set_location(near);
					effect_simple(EF_FORCE_BLAST, source_player(), "60", 0,
						0, 0, &ident);
				} else {
					project(source_player(), 0, near, 0, 0, 60,
						PROJ_FORCE, PROJECT_KILL | PROJECT_JUMP, 0, 0, NULL);
				}
				show_monster_messages();
				if (!square_monster(cave, near)) break;
			}
			require(i < 200);
			/* A visible monster's fall identifies the horn (D-102) */
			if (how == 1) require(ident);
			eq(count_msgs(" into the abyss!"), 1);
			require(strstr(msgs[n_msgs - 1], " into the abyss!"));
			require(loc_eq(player->grid, start));
			eq(cave_monster_count(cave), 0);
		}
	}

	for (i = 2; i <= 3; i++) {
		int y;

		for (y = -1; y <= 1; y++) {
			square_set_feat(cave, loc_sum(start, loc(i, y)), FEAT_FLOOR);
		}
	}
	remove_ability(&player->abilities, knock);
	player->body.slots[weapon_slot].obj = NULL;
	object_free(weapon);
	target_set_location(loc(0, 0));
	player->upkeep->update |= PU_BONUS;
	update_stuff(player);
	ok;
}

/* The horn of force judges a monster that stays on its feet by whether it is
 * seen after the pushes (use-obj.c:733-760): one seen before but not after
 * gives no line and does not identify, and the reverse does both */
static int test_horn_sight_after_push(void *state) {
	struct loc near = loc_sum(start, loc(1, 0));
	int before;

	fresh(13);

	for (before = 0; before < 2; before++) {
		int i;

		/* Seen before, blind after; or unseen before, seen after */
		player->timed[TMD_BLIND] = before ? 50 : 0;
		sqinfo_on(square(cave, loc_sum(start, loc(2, 0)))->info, SQUARE_GLOW);
		sqinfo_on(square(cave, loc_sum(start, loc(3, 0)))->info, SQUARE_GLOW);
		player->upkeep->update |= PU_UPDATE_VIEW;
		update_stuff(player);
		for (i = 0; i < 200; i++) {
			struct monster *mon = victim("Orc soldier", 1, 0, 5000, before);
			bool ident = false;

			n_msgs = 0;
			target_set_location(near);
			effect_simple(EF_FORCE_BLAST, source_player(), "60", 0, 0, 0,
				&ident);
			show_monster_messages();
			if (!loc_eq(mon->grid, near)) {
				eq(monster_is_visible(mon), !before);
				eq(count_msgs(" is blown backwards by the force."), !before);
				eq(ident, !before);
				delete_monster(cave, mon->grid);
				break;
			}
			delete_monster(cave, mon->grid);
		}
		require(i < 200);
	}
	player->timed[TMD_BLIND] = 0;
	target_set_location(loc(0, 0));
	ok;
}

/* The death line of Morgoth comes before the lines about his defeat
 * (xtra2.c:2488-2542, 2290-2310) */
static int test_morgoth_death(void *state) {
	struct monster *mon;

	fresh(14);
	mon = victim("Morgoth, Lord of Darkness", 1, 0, 1, true);

	n_msgs = 0;
	mon_take_hit(mon, player, 5, NULL);
	require(n_msgs >= 5);
	require(streq(msgs[0], "You have slain Morgoth, Lord of Darkness."));
	require(streq(msgs[1], "BUG: Morgoth has been defeated in combat."));
	eq(count_msgs("BUG: "), 1);

	lookup_monster("Morgoth, Lord of Darkness")->max_num = 1;
	victim("Morgoth, Lord of Darkness", 1, 0, 1, true);
	n_msgs = 0;
	hit_with_five(source_player(), 1, 0);
	show_monster_messages();
	require(n_msgs >= 5);
	require(strstr(msgs[0], " dies."));
	require(streq(msgs[1], "BUG: Morgoth has been defeated in combat."));
	eq(count_msgs(" dies."), 1);
	ok;
}

/* The player's own square is described even when it is not marked
 * (xtra2.c:3798-3804, cmd1.c:5130-5144) */
static int test_own_square_name(void *state) {
	struct loc away = loc_sum(start, loc(3, 0));
	char name[50];

	fresh(15);

	square_set_feat(cave, start, FEAT_LESS);
	square_unmark(cave, start);
	square_apparent_name(cave, start, name, sizeof(name));
	require(streq(name, "up staircase"));
	require(streq(square_apparent_look_prefix(cave, start), "an "));
	require(prefix(square_apparent_look_in_preposition(cave, start), "in"));
	square_set_feat(cave, start, FEAT_FLOOR);

	square_unmark(cave, away);
	square_apparent_name(cave, away, name, sizeof(name));
	require(streq(name, "unknown square"));
	ok;
}

const char *suite_name = "player/project";
struct test tests[] = {
	{ "opposition", test_opposition },
	{ "vulnerability", test_vulnerability },
	{ "dark_unlit", test_dark_unlit },
	{ "monster_stun", test_monster_stun },
	{ "monster_confusion", test_monster_confusion },
	{ "blast_door", test_blast_door },
	{ "lock_door", test_lock_door },
	{ "player_kill_message", test_player_kill_message },
	{ "monster_kill_message", test_monster_kill_message },
	{ "several_screams", test_several_screams },
	{ "chasm_fall", test_chasm_fall },
	{ "chasm_push", test_chasm_push },
	{ "horn_sight_after_push", test_horn_sight_after_push },
	{ "morgoth_death", test_morgoth_death },
	{ "own_square_name", test_own_square_name },
	{ NULL, NULL }
};
