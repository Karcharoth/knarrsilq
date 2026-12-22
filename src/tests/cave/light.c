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

const char *suite_name = "cave/light";
struct test tests[] = {
	{ "shadows", test_shadows },
	{ "forget glow", test_forget_glow },
	{ "glow monster", test_glow_monster },
	{ "pit", test_pit },
	{ "disturb", test_disturb },
	{ NULL, NULL }
};
