/* cave/light */
/* Light, seen squares and view in update_view (Sil-Q cave.c update_view). */

#include "unit-test.h"
#include "test-utils.h"
#include "cave.h"
#include "game-world.h"
#include "generate.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "player-birth.h"
#include "player-calcs.h"
#include "player-util.h"
#include "effects.h"
#include "songs.h"
#include "trap.h"
#include "obj-make.h"
#include "obj-pile.h"
#include "obj-util.h"
#include "source.h"

int setup_tests(void **state) {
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
	return 0;
}

int teardown_tests(void *state) {
	wipe_mon_list(cave, player);
	cleanup_angband();
	return 0;
}

/* Make a floor area of radius 6 round the player, glowing or not */
static void clear_area(bool glow)
{
	int y, x;

	for (y = -6; y <= 6; y++) {
		for (x = -6; x <= 6; x++) {
			struct loc grid = loc_sum(player->grid, loc(x, y));

			if (!square_in_bounds_fully(cave, grid)) continue;
			if (square_monster(cave, grid)) delete_monster(cave, grid);
			square_set_feat(cave, grid, FEAT_FLOOR);
			if (glow) {
				sqinfo_on(square(cave, grid)->info, SQUARE_GLOW);
			} else {
				sqinfo_off(square(cave, grid)->info, SQUARE_GLOW);
			}
			square_unmark(cave, grid);
		}
	}
	player->upkeep->leaping = false;
}

static void clear_monsters(void)
{
	int y, x;

	for (y = -6; y <= 6; y++) {
		for (x = -6; x <= 6; x++) {
			struct loc grid = loc_sum(player->grid, loc(x, y));

			if (square_in_bounds(cave, grid) && square_monster(cave, grid))
				delete_monster(cave, grid);
		}
	}
}

static struct loc rel(int x, int y)
{
	return loc_sum(player->grid, loc(x, y));
}

/* A lantern with four Whispering shadows adjacent: nothing is seen */
static int test_shadows(void *state) {
	clear_area(false);
	player->upkeep->cur_light = 2;
	require(t_add_monster(cave, rel(1, 0), "Whispering shadow"));
	require(t_add_monster(cave, rel(-1, 0), "Whispering shadow"));
	require(t_add_monster(cave, rel(0, 1), "Whispering shadow"));
	require(t_add_monster(cave, rel(0, -1), "Whispering shadow"));
	update_view(cave, player);
	/* Lantern 2 + 1 at the centre, four shadows -1 each */
	eq(square_light(cave, player->grid), -1);
	require(!square_isseen(cave, player->grid));
	require(!square_isseen(cave, rel(1, 0)));
	require(square_isview(cave, rel(1, 0)));
	require(no_light(player));
	/* Lantern 1 at distance 2, shadow -1 */
	eq(square_light(cave, rel(2, 0)), 0);
	require(!square_isseen(cave, rel(2, 0)));
	clear_monsters();
	update_view(cave, player);
	require(!no_light(player));
	/* Distance 2 is inside the radius (<=) and lit */
	eq(square_light(cave, rel(2, 0)), 1);
	require(square_isseen(cave, rel(2, 0)));
	ok;
}

/* A lit floor square darkened to 0 is forgotten */
static int test_forget_glow(void *state) {
	struct loc far = rel(4, 0);

	clear_area(true);
	player->upkeep->cur_light = 1;
	update_view(cave, player);
	require(square_isseen(cave, far));
	require(square_ismark(cave, far));
	require(t_add_monster(cave, far, "Whispering shadow"));
	update_view(cave, player);
	require(square_light(cave, far) <= 0);
	require(!square_isseen(cave, far));
	require(!square_ismark(cave, far));
	clear_monsters();
	ok;
}

/* A Balrog's own square gets +1 only, so he stands in his own light */
static int test_glow_monster(void *state) {
	struct loc grid = rel(3, 0);

	clear_area(false);
	player->upkeep->cur_light = 0;
	require(t_add_monster(cave, grid, "Duruin, Least of the Balrogs"));
	update_view(cave, player);
	eq(square_light(cave, grid), 1);
	require(square_isseen(cave, grid));
	delete_monster(cave, grid);
	ok;
}

/* In a pit only adjacent squares are in view; not while leaping */
static int test_pit(void *state) {
	clear_area(true);
	player->upkeep->cur_light = 1;
	square_set_feat(cave, player->grid, FEAT_PIT);
	update_view(cave, player);
	require(square_isview(cave, rel(1, 1)));
	require(!square_isview(cave, rel(3, 0)));
	require(!square_isseen(cave, rel(3, 0)));
	player->upkeep->leaping = true;
	update_view(cave, player);
	require(square_isview(cave, rel(3, 0)));
	square_set_feat(cave, player->grid, FEAT_FLOOR);
	player->upkeep->leaping = false;
	ok;
}

/* Squares in view going dark disturb the player; walking does not */
static int test_disturb(void *state) {
	clear_area(true);
	player->upkeep->cur_light = 1;
	update_view(cave, player);
	update_view(cave, player);
	player->upkeep->running = 1;
	update_view(cave, player);
	eq(player->upkeep->running, 1);
	require(t_add_monster(cave, rel(4, 0), "Whispering shadow"));
	update_view(cave, player);
	eq(player->upkeep->running, 0);
	clear_monsters();
	update_view(cave, player);

	/* Torch-lit squares leaving the radius in the dark do not disturb */
	clear_area(false);
	update_view(cave, player);
	update_view(cave, player);
	player->upkeep->running = 1;
	player->upkeep->cur_light = 0;
	update_view(cave, player);
	eq(player->upkeep->running, 1);
	player->upkeep->cur_light = 1;
	update_view(cave, player);
	eq(player->upkeep->running, 1);
	player->upkeep->running = 0;
	ok;
}

/* Wall in a chasm at rel(dx, 0), so it is out of view and unreachable */
static struct loc walled_chasm(int dx)
{
	struct loc g = rel(dx, 0);
	int y, x;

	for (y = -1; y <= 1; y++) {
		for (x = -1; x <= 1; x++) {
			square_set_feat(cave, loc_sum(g, loc(x, y)), FEAT_GRANITE);
		}
	}
	square_set_feat(cave, g, FEAT_CHASM);
	return g;
}

/* Put the player at a fixed grid with room for the chasm 10 squares east */
static void place_player_with_room(void)
{
	struct loc grid = loc(20, 10);

	if (square_monster(cave, grid)) delete_monster(cave, grid);
	square_set_feat(cave, grid, FEAT_FLOOR);
	square_set_mon(cave, player->grid, 0);
	player_place(cave, player, grid);
}

/* Staff of Freedom: a passed chasm in view closes; a remembered chasm out
 * of view stays (Sil-Q spells2.c close_chasms) */
static int test_staff_chasms(void *state) {
	struct loc near, far;

	place_player_with_room();
	near = rel(2, 0);
	clear_area(true);
	require(square_in_bounds_fully(cave, rel(10, 0)));
	far = walled_chasm(10);
	square_mark(cave, far);
	square_set_feat(cave, near, FEAT_CHASM);
	player->upkeep->cur_light = 1;
	update_view(cave, player);
	require(square_isview(cave, near));
	require(!square_isview(cave, far));
	effect_simple(EF_CLOSE_CHASMS, source_player(), "100", 0, 0, 0, NULL);
	require(!square_ischasm(cave, near));
	require(square_ischasm(cave, far));
	require(!sqinfo_has(square(cave, near)->info, SQUARE_TEMP));
	square_set_feat(cave, far, FEAT_FLOOR);
	ok;
}

/* Song of Freedom: a near unremembered chasm closes; a far remembered one
 * that fails its check stays (Sil-Q spells1.c:4495, spells2.c:3393) */
static int test_song_chasms(void *state) {
	struct loc near, far;
	struct song *freedom = lookup_song("Freedom");
	int score;

	place_player_with_room();
	near = rel(2, 0);
	clear_area(true);
	require(square_in_bounds_fully(cave, rel(10, 0)));
	far = walled_chasm(10);
	square_mark(cave, far);
	square_set_feat(cave, near, FEAT_CHASM);
	square_unmark(cave, near);
	player->song[SONG_MAIN] = freedom;
	player->state.skill_use[SKILL_SONG] = 60;
	score = song_bonus(player, 60, freedom);
	require(score - 2 - 5 >= 31);
	cave->player_noise.centre = player->grid;
	update_flow(cave, &cave->player_noise, NULL);
	eq(flow_dist(cave->player_noise, near), 2);
	effect_simple(EF_SONG_OF_FREEDOM, source_player(), "0", 0, 0, 0, NULL);
	require(!square_ischasm(cave, near));
	require(square_ischasm(cave, far));
	player->song[SONG_MAIN] = NULL;
	square_set_feat(cave, far, FEAT_FLOOR);
	ok;
}

/* Darkening a room forgets plain floor but keeps visible traps
 * (Sil-Q spells2.c:3565-3576) */
static int test_unlight_trap(void *state) {
	struct loc tgrid = rel(2, 0), fgrid = rel(-2, 0);
	int y, x;

	clear_area(true);
	for (y = -6; y <= 6; y++) {
		for (x = -6; x <= 6; x++) {
			struct loc g = rel(x, y);
			if (square_in_bounds_fully(cave, g))
				sqinfo_on(square(cave, g)->info, SQUARE_ROOM);
		}
	}
	place_trap(cave, tgrid, lookup_trap("pit")->tidx, 0);
	if (!square_isvisibletrap(cave, tgrid))
		square_reveal_trap(cave, tgrid, false);
	require(square_isvisibletrap(cave, tgrid));
	square_mark(cave, tgrid);
	square_mark(cave, fgrid);
	light_room(player->grid, false);
	require(!square_isglow(cave, fgrid));
	require(square_ismark(cave, tgrid));
	require(!square_ismark(cave, fgrid));
	square_remove_all_traps(cave, tgrid);
	ok;
}

const char *suite_name = "cave/light";
/* A remembered object is drawn on real floor even when the square is not
 * known (detection), and never on rubble: cave.c map_info */
static int test_object_floor(void *state) {
	struct loc grid;
	struct grid_data g;
	struct object_kind *kind = lookup_kind(TV_SWORD,
		lookup_sval(TV_SWORD, "Dagger"));
	struct object *obj;
	bool dummy;

	clear_area(false);
	clear_monsters();
	grid = rel(6, 0);
	require(kind);
	obj = object_new();
	object_prep(obj, kind, 0, MINIMISE);
	require(floor_carry(cave, grid, obj, &dummy));
	obj->marked = true;
	require(!square_isknown(cave, grid));
	map_info(grid, &g);
	ptreq(g.first_kind, kind);

	square_set_feat(cave, grid, FEAT_RUBBLE);
	square_mark(cave, grid);
	map_info(grid, &g);
	null(g.first_kind);

	square_set_feat(cave, grid, FEAT_FLOOR);
	square_excise_object(cave, grid, obj);
	object_delete(cave, &obj);
	ok;
}

/*
 * The view by the octant scan (Sil-Q cave.c update_view, step 2).  The map
 * is a glowing room with two pillars, doors and corridors; the expected
 * view for each player position is Sil-Q's, dumped from the running game
 * (S = in view and seen, . = not in view).
 */
static const char *scan_map[] = {
	"#####################",
	"#...................#",
	"#...................#",
	"#.....#......#......+",
	"#...................#",
	"#...................#",
	"#######+#####.#######",
	"      #.#   #.#      ",
	"      #.#   #.....+. ",
	"      #.#   ###.###  ",
	"      ###     #.#    ",
	"              ###    ",
	NULL
};

struct scan_case {
	struct loc at;
	const char *view[12];
};

static const struct scan_case scan_cases[] = {
	{ { 1, 1 }, {
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSS..SSSSSSSS...",
	"SSSSSSSSSS....SSSSSS.",
	"SSSSSSSSSS........SS.",
	".....................",
	".....................",
	".....................",
	".....................",
	"....................." } },
	{ { 13, 4 }, {
	"SSSSSSSSSS.......SSSS",
	"SSSSSSSSSSS.....SSSSS",
	"..SSSSSSSSSS...SSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"SSSSSSSSSSSSSSSSSSSSS",
	"............SSS......",
	"............SSS......",
	"............SSS......",
	".....................",
	"....................." } },
	{ { 15, 8 }, {
	".....................",
	".....................",
	".....................",
	".....................",
	".....................",
	".....................",
	".....................",
	"............SSSSSSS..",
	"............SSSSSSS..",
	"............SSSSSSS..",
	"..............SSS....",
	"..............SSS...." } },
};

static int test_view_scan(void *state) {
	struct loc origin = loc(5, 5);
	struct loc grid;
	size_t i;
	int x, y;

	/* Granite everywhere near, then the map, all glowing */
	for (grid.y = 1; grid.y < 40 && grid.y < cave->height - 1; grid.y++) {
		for (grid.x = 1; grid.x < 50 && grid.x < cave->width - 1; grid.x++) {
			if (square_monster(cave, grid)) delete_monster(cave, grid);
			square_set_feat(cave, grid, FEAT_GRANITE);
			sqinfo_on(square(cave, grid)->info, SQUARE_GLOW);
		}
	}
	for (y = 0; scan_map[y]; y++) {
		for (x = 0; scan_map[y][x]; x++) {
			int feat = scan_map[y][x] == '.' ? FEAT_FLOOR :
				scan_map[y][x] == '+' ? FEAT_CLOSED : FEAT_GRANITE;
			square_set_feat(cave, loc_sum(origin, loc(x, y)), feat);
		}
	}
	player->upkeep->leaping = false;
	player->upkeep->cur_light = 1;

	for (i = 0; i < N_ELEMENTS(scan_cases); i++) {
		square_set_mon(cave, player->grid, 0);
		player_place(cave, player, loc_sum(origin, scan_cases[i].at));
		update_view(cave, player);
		for (y = 0; y < 12; y++) {
			for (x = 0; x < 21; x++) {
				bool want = scan_cases[i].view[y][x] == 'S';

				grid = loc_sum(origin, loc(x, y));
				if (square_isview(cave, grid) != want
						|| square_isseen(cave, grid) != want) {
					printf("case %d: map (%d,%d) view %d seen %d, want %d\n",
						(int)i, x, y, square_isview(cave, grid),
						square_isseen(cave, grid), want);
					return 1;
				}
			}
		}
	}
	ok;
}

struct test tests[] = {
	{ "shadows", test_shadows },
	{ "forget glow", test_forget_glow },
	{ "glow monster", test_glow_monster },
	{ "pit", test_pit },
	{ "disturb", test_disturb },
	{ "staff chasms", test_staff_chasms },
	{ "song chasms", test_song_chasms },
	{ "unlight trap", test_unlight_trap },
	{ "object floor", test_object_floor },
	{ "view scan", test_view_scan },
	{ NULL, NULL }
};
