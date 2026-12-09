/* player/min-depth */
/* The minimum depth follows the accumulated depth counter */

#include "unit-test.h"
#include "test-utils.h"
#include "init.h"
#include "player-birth.h"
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
	return 0;
}

int teardown_tests(void *state) {
	cleanup_angband();
	return 0;
}

static int test_counter(void *state) {
	player->on_the_run = false;
	player->depth = 5;
	player->turn = 1000000;
	player->min_depth_counter = 0;
	eq(player_min_depth(player), 1);
	player->min_depth_counter = 99999;
	eq(player_min_depth(player), 1);
	player->min_depth_counter = 100000;
	eq(player_min_depth(player), 2);
	player->min_depth_counter = 750000;
	eq(player_min_depth(player), 8);
	player->min_depth_counter = 5000000;
	eq(player_min_depth(player), z_info->dun_depth);
	ok;
}

static int test_overrides(void *state) {
	player->min_depth_counter = 300000;
	player->depth = z_info->dun_depth;
	player->on_the_run = false;
	eq(player_min_depth(player), z_info->dun_depth);
	player->depth = 5;
	player->on_the_run = true;
	eq(player_min_depth(player), 0);
	player->on_the_run = false;
	ok;
}

const char *suite_name = "player/min-depth";
struct test tests[] = {
	{ "counter", test_counter },
	{ "overrides", test_overrides },
	{ NULL, NULL }
};
