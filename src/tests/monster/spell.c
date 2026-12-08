/* monster/spell */
/* Monster ranged attacks (Sil-Q melee1.c make_attack_ranged, melee2.c
 * find_range, choose_ranged_attack and spells1.c project_p). */
#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "effects.h"
#include "game-event.h"
#include "game-input.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-attack.h"
#include "mon-make.h"
#include "mon-move.h"
#include "mon-spell.h"
#include "mon-util.h"
#include "obj-gear.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-tval.h"
#include "obj-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-timed.h"
#include "player-util.h"
#include "project.h"
#include "songs.h"
#include "trap.h"

static char last_msg[256];
static char all_msgs[2048];
static int n_msgs;

static void msg_handler(game_event_type type, game_event_data *data,
		void *user)
{
	const char *m = data->message.msg;
	if (!m) return;
	my_strcpy(last_msg, m, sizeof(last_msg));
	my_strcat(all_msgs, m, sizeof(all_msgs));
	my_strcat(all_msgs, "|", sizeof(all_msgs));
	n_msgs++;
}

static void reset_msgs(void)
{
	last_msg[0] = '\0';
	all_msgs[0] = '\0';
	n_msgs = 0;
}

static struct loc start;

int setup_tests(void **state) {
	int i, x;

	set_file_paths();
	init_angband();
#ifdef UNIX
	create_needed_dirs();
#endif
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
	for (x = -3; x <= 10; x++) {
		for (i = -1; i <= 1; i++) {
			struct loc grid = loc_sum(start, loc(x, i));
			square_set_feat(cave, grid, FEAT_FLOOR);
			square_remove_all_traps(cave, grid);
		}
	}
	monster_swap(player->grid, start);
	event_add_handler(EVENT_MESSAGE, msg_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_MESSAGE, msg_handler, NULL);
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

/* Make the area east of the player plain floor (an earthquake changes it) */
static void clear_arena(void)
{
	int x, y;

	for (x = -3; x <= 10; x++) {
		for (y = -1; y <= 1; y++) {
			struct loc grid = loc_sum(start, loc(x, y));
			square_set_feat(cave, grid, FEAT_FLOOR);
			square_remove_all_traps(cave, grid);
		}
	}
}

/* Place a monster, making its grid fit for it first */
static struct monster *add_monster(struct loc grid, const char *name)
{
	struct monster_race *race = lookup_monster(name);
	struct monster *mon = square_monster(cave, grid);

	if (mon) delete_monster(cave, grid);
	square_set_feat(cave, grid, FEAT_FLOOR);
	square_remove_all_traps(cave, grid);
	if (rf_has(race->flags, RF_UNIQUE)) race->cur_num = 0;
	return t_add_monster(cave, grid, name);
}

/* Place a fresh, visible monster dx grids east of the player */
static struct monster *caster(const char *race, int dx)
{
	struct loc grid = loc_sum(start, loc(dx, 0));
	struct monster *mon;

	clear_arena();
	mon = add_monster(grid, race);
	mon->hp = mon->maxhp = 30000;
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	mon->mana = z_info->mana_max;
	mon->cdis = distance(player->grid, grid);
	update_view(cave, player);
	mflag_on(mon->mflag, MFLAG_VISIBLE);
	cave->mon_current = mon->midx;
	return mon;
}

static void clear_monsters(void)
{
	int i;

	for (i = cave_monster_max(cave) - 1; i >= 1; i--) {
		struct monster *mon = cave_monster(cave, i);
		if (mon->race) delete_monster_idx(cave, i);
	}
	cave->mon_current = -1;
}

static void restore_player(void)
{
	int i;

	for (i = 0; i < TMD_MAX; i++) player->timed[i] = 0;
	player->upkeep->was_entranced = false;
	player->is_dead = false;
	player->upkeep->update |= (PU_BONUS | PU_HP);
	update_stuff(player);
	player->chp = player->mhp;
}

/* A player who fails the save is terrified; one who saves is unafraid,
 * unless already afraid (melee1.c:2417-2424) */
static int test_scare(void *state) {
	struct monster *mon = caster("Easterling warrior", 3);
	int i, n_unafraid = 0;

	for (i = 0; i < 20; i++) {
		player->timed[TMD_AFRAID] = 0;
		player->state.skill_use[SKILL_WILL] = -100;
		reset_msgs();
		do_mon_spell(RSF_SCARE, mon);
		if (strstr(all_msgs, "You are unafraid.")) n_unafraid++;
		require(player->timed[TMD_AFRAID] >= 3);
	}
	eq(n_unafraid, 0);

	player->timed[TMD_AFRAID] = 0;
	player->state.skill_use[SKILL_WILL] = 200;
	reset_msgs();
	do_mon_spell(RSF_SCARE, mon);
	require(streq(last_msg, "You are unafraid."));
	eq(player->timed[TMD_AFRAID], 0);

	/* Already afraid: fear is extended even on a save */
	player->timed[TMD_AFRAID] = 5;
	player->state.skill_use[SKILL_WILL] = 200;
	do_mon_spell(RSF_SCARE, mon);
	require(player->timed[TMD_AFRAID] >= 8);

	/* Rage counts as a save */
	player->timed[TMD_AFRAID] = 0;
	player->timed[TMD_RAGE] = 5;
	player->state.skill_use[SKILL_WILL] = -100;
	reset_msgs();
	do_mon_spell(RSF_SCARE, mon);
	require(streq(last_msg, "You are unafraid."));
	eq(player->timed[TMD_AFRAID], 0);
	clear_monsters();
	restore_player();
	ok;
}

/* SLOW: "You resist." on a save, 2d4 slow otherwise (melee1.c:2472-2479) */
static int test_slow(void *state) {
	struct monster *mon = caster("Easterling warrior", 3);

	player->state.skill_use[SKILL_WILL] = -100;
	reset_msgs();
	do_mon_spell(RSF_SLOW, mon);
	require(player->timed[TMD_SLOW] >= 2);
	require(!strstr(all_msgs, "You resist."));
	player->timed[TMD_SLOW] = 0;
	player->state.skill_use[SKILL_WILL] = 200;
	reset_msgs();
	do_mon_spell(RSF_SLOW, mon);
	require(streq(last_msg, "You resist."));
	eq(player->timed[TMD_SLOW], 0);
	clear_monsters();
	restore_player();
	ok;
}

/* HOLD: no chaining, and the save message only when not entranced
 * (melee1.c:2452-2462) */
static int test_hold(void *state) {
	struct monster *mon = caster("Easterling warrior", 3);

	player->state.skill_use[SKILL_WILL] = -100;
	player->upkeep->was_entranced = true;
	do_mon_spell(RSF_HOLD, mon);
	eq(player->timed[TMD_ENTRANCED], 0);
	player->upkeep->was_entranced = false;
	player->state.skill_use[SKILL_WILL] = -100;
	do_mon_spell(RSF_HOLD, mon);
	require(player->timed[TMD_ENTRANCED] >= 4);

	player->timed[TMD_ENTRANCED] = 3;
	player->state.skill_use[SKILL_WILL] = 200;
	reset_msgs();
	do_mon_spell(RSF_HOLD, mon);
	require(!strstr(all_msgs, "You stare back unafraid!"));
	eq(player->timed[TMD_ENTRANCED], 3);
	player->timed[TMD_ENTRANCED] = 0;
	player->state.skill_use[SKILL_WILL] = 200;
	reset_msgs();
	do_mon_spell(RSF_HOLD, mon);
	require(streq(last_msg, "You stare back unafraid!"));
	clear_monsters();
	restore_player();
	ok;
}

/* SCREECH: "Your mind reels." and +20 stun below 100 only
 * (melee1.c:2346-2353); "its" literal (2332-2342) */
static int test_screech(void *state) {
	struct monster *mon = caster("Easterling warrior", 2);

	player->state.skill_use[SKILL_WILL] = -100;
	reset_msgs();
	do_mon_spell(RSF_SCREECH, mon);
	require(strstr(all_msgs, "fixes its malevolent gaze upon you"));
	require(strstr(all_msgs, "Your mind reels."));
	eq(player->timed[TMD_STUN], 20);

	player->timed[TMD_STUN] = 100;
	player->state.skill_use[SKILL_WILL] = -100;
	reset_msgs();
	do_mon_spell(RSF_SCREECH, mon);
	require(strstr(all_msgs, "The air is filled with an unearthly screeching."));
	require(!strstr(all_msgs, "Your mind reels."));
	eq(player->timed[TMD_STUN], 100);
	clear_monsters();
	restore_player();
	ok;
}

/* An unseen caster is "It" (melee1.c:2157) */
static int test_unseen_name(void *state) {
	struct monster *mon = caster("Easterling warrior", 3);

	mflag_off(mon->mflag, MFLAG_VISIBLE);
	player->chp = player->mhp = 30000;
	reset_msgs();
	do_mon_spell(RSF_EARTHQUAKE, mon);
	require(strstr(all_msgs, "It slams his hammer into the ground.|") ==
		all_msgs);
	clear_monsters();
	restore_player();
	ok;
}

/* Mana is paid for spells, not for songs (melee1.c:2146-2149); web and
 * rally pay their table cost */
static int test_mana(void *state) {
	struct monster *mon = caster("Gorgol, the Butcher", 3);
	int mana = mon->mana;

	require(make_ranged_attack_spell(mon, RSF_RALLY));
	eq(mon->mana, mana - 10);
	mana = mon->mana;
	require(make_ranged_attack_spell(mon, RSF_ARROW1));
	eq(mon->mana, mana);
	clear_monsters();
	restore_player();
	ok;
}

/* RALLY: + (spower * 10 / (d + 4)) * 10 morale to orcs, men and raukar
 * (melee1.c:2573-2598) */
static int test_rally(void *state) {
	struct monster *gorgol = caster("Gorgol, the Butcher", 2);
	struct monster *orc = add_monster(loc_sum(start, loc(8, 0)),
		"Orc soldier");
	struct monster *wolf = add_monster(loc_sum(start, loc(7, 0)),
		"Wolf");
	int16_t morale = orc->tmp_morale, wmorale = wolf->tmp_morale;

	require(gorgol->race->spell_power == 12);
	do_mon_spell(RSF_RALLY, gorgol);
	eq(orc->tmp_morale, morale + 120);
	eq(wolf->tmp_morale, wmorale);
	clear_monsters();
	restore_player();
	ok;
}

/* DIM: torch fuel -20d20, minimum 1 (melee1.c:2491-2530) */
static int test_dim(void *state) {
	struct monster *mon = caster("Mewlip", 3);
	struct object_kind *kind = lookup_kind(TV_LIGHT,
		lookup_sval(TV_LIGHT, "Wooden Torch"));
	struct object *torch = object_new();
	int slot = slot_by_name(player, "light");

	object_prep(torch, kind, 0, RANDOMISE);
	torch->timeout = 1000;
	player->body.slots[slot].obj = torch;
	reset_msgs();
	do_mon_spell(RSF_DIM, mon);
	require(strstr(all_msgs, "Your torch sputters."));
	require(strstr(all_msgs, "The Mewlip whispers of"));
	require(torch->timeout <= 980 && torch->timeout >= 600);
	torch->timeout = 5;
	do_mon_spell(RSF_DIM, mon);
	eq(torch->timeout, 1);
	player->body.slots[slot].obj = NULL;
	object_delete(NULL, &torch);
	clear_monsters();
	restore_player();
	ok;
}

/* Range preferences (melee2.c:43-135) */
static int test_find_range(void *state) {
	struct monster *mon = caster("Easterling warrior", 10);

	player->truce = true;
	monster_find_range(mon);
	eq(mon->min_range, 25);
	eq(mon->best_range, 25);
	player->truce = false;

	rf_on(mon->race->flags, RF_NEVER_BLOW);
	mon->stance = STANCE_CONFIDENT;
	mon->mspeed = player->state.speed + 5;
	monster_find_range(mon);
	rf_off(mon->race->flags, RF_NEVER_BLOW);
	require(mon->min_range >= 7);
	clear_monsters();
	restore_player();
	ok;
}

/* Song of Challenge: aggressive monsters make no ranged attacks
 * (melee2.c:4789-4791) */
static int test_challenge(void *state) {
	struct monster *mon = caster("Gorgol, the Butcher", 3);
	struct song *song = lookup_song("Challenge");

	mon->stance = STANCE_AGGRESSIVE;
	require(monster_cast_chance(mon) > 0);
	player->song[SONG_MAIN] = song;
	eq(monster_cast_chance(mon), 0);
	player->song[SONG_MAIN] = NULL;
	clear_monsters();
	restore_player();
	ok;
}

/* Darkness needs the player's grid to be permanently lit; a monster in the
 * way removes only archery (melee2.c:326-328, 421-434) */
static int test_spell_filter(void *state) {
	struct monster *mon = caster("Easterling warrior", 4);
	bitflag f[RSF_SIZE];

	rsf_wipe(f);
	rsf_on(f, RSF_DARKNESS);
	sqinfo_off(square(cave, player->grid)->info, SQUARE_GLOW);
	remove_bad_spells(mon, f);
	require(!rsf_has(f, RSF_DARKNESS));
	rsf_on(f, RSF_DARKNESS);
	sqinfo_on(square(cave, player->grid)->info, SQUARE_GLOW);
	remove_bad_spells(mon, f);
	require(rsf_has(f, RSF_DARKNESS));
	sqinfo_off(square(cave, player->grid)->info, SQUARE_GLOW);

	add_monster(loc_sum(start, loc(2, 0)), "Wolf");
	rsf_wipe(f);
	rsf_on(f, RSF_ARROW1);
	rsf_on(f, RSF_SCARE);
	remove_bad_spells(mon, f);
	require(!rsf_has(f, RSF_ARROW1));
	require(rsf_has(f, RSF_SCARE));
	clear_monsters();
	restore_player();
	ok;
}

/* A web that hits leaves a visible web trap and keeps the terrain
 * (spells1.c:3446-3476, deviation for the terrain) */
static int test_web(void *state) {
	struct monster *mon = caster("Attercop", 3);
	int i;

	square_set_feat(cave, player->grid, FEAT_LESS);
	player->state.skill_use[SKILL_EVASION] = -100;
	for (i = 0; i < 200 && !square_iswebbed(cave, player->grid); i++) {
		reset_msgs();
		project_p(source_monster(mon->midx), player->grid, 0, 0,
			PROJ_WEB);
	}
	require(square_iswebbed(cave, player->grid));
	require(strstr(all_msgs, "You are enveloped in a thick web."));
	require(!strstr(all_msgs, "You are hit by"));
	require(square_isstairs(cave, player->grid));
	require(square_isvisibletrap(cave, player->grid));
	square_remove_all_traps(cave, player->grid);
	square_set_feat(cave, player->grid, FEAT_FLOOR);
	clear_monsters();
	restore_player();
	ok;
}

/* Knocking the player out through the timed-effect code is safe */
static int test_knockout(void *state) {
	player->timed[TMD_STUN] = 0;
	player_set_timed(player, TMD_STUN, 110, true, true);
	eq(player->timed[TMD_STUN], 105);
	require(player->timed[TMD_BLIND] >= 2);
	player_set_timed(player, TMD_STUN, 0, true, true);
	eq(player->timed[TMD_STUN], 0);
	restore_player();
	ok;
}

const char *suite_name = "monster/spell";
struct test tests[] = {
	{ "scare", test_scare },
	{ "slow", test_slow },
	{ "hold", test_hold },
	{ "screech", test_screech },
	{ "unseen_name", test_unseen_name },
	{ "mana", test_mana },
	{ "rally", test_rally },
	{ "dim", test_dim },
	{ "find_range", test_find_range },
	{ "challenge", test_challenge },
	{ "spell_filter", test_spell_filter },
	{ "web", test_web },
	{ "knockout", test_knockout },
	{ NULL, NULL }
};
