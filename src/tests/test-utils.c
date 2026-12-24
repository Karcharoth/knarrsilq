/* test-utils.c
 *
 * Utility functions for tests
 *
 * Created by: myshkin
 *             26 Apr 2011
 */

#include "h-basic.h"
#include "cave.h"
#include "config.h"
#include "init.h"
#include "mon-make.h"
#include "mon-util.h"
#include "test-utils.h"
#include "unit-test.h"
#include "z-util.h"
#ifdef PRIVATE_USER_PATH
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#if defined(SOUND_SDL) || defined(SOUND_SDL2)
#include "sound.h"
#include "snd-sdl.h"

errr init_sound_sdl(struct sound_hooks *hooks, int argc, char **argv)
{
	return (0);
}

#endif

#if !defined(WIN32_CONSOLE_MODE) && defined(WINDOWS) && defined(SOUND) && !defined(SOUND_SDL) && !defined(SOUND_SDL2)
#include "sound.h"
#include "snd-win.h"

errr init_sound_win(struct sound_hooks *hooks, int argc, char **argv)
{
	return 0;
}
#endif

/*
 * Point the user, archive, save, panic and scores directories at a scratch
 * directory made once per test process, so that tests never write into the
 * player's own user directory.
 */
#ifdef PRIVATE_USER_PATH
static char test_user_dir[512] = "";

/*
 * Remove a directory and everything in it
 */
static void remove_tree(const char *path)
{
	DIR *dir = opendir(path);
	struct dirent *entry;
	char buf[1024];
	struct stat st;

	if (dir) {
		while ((entry = readdir(dir)) != NULL) {
			if (streq(entry->d_name, ".") || streq(entry->d_name, ".."))
				continue;
			path_build(buf, sizeof(buf), path, entry->d_name);
			if (lstat(buf, &st) == 0 && S_ISDIR(st.st_mode)) {
				remove_tree(buf);
			} else {
				(void) unlink(buf);
			}
		}
		closedir(dir);
	}
	(void) rmdir(path);
}

/*
 * Remove the scratch directory at exit
 */
static void remove_test_user_dir(void)
{
	remove_tree(test_user_dir);
}
#endif /* PRIVATE_USER_PATH */

static void set_test_user_paths(void)
{
#ifdef PRIVATE_USER_PATH
	char *userdir = test_user_dir;
	char buf[1024];

	if (!test_user_dir[0]) {
		const char *tmp = getenv("TMPDIR");

		strnfmt(test_user_dir, sizeof(test_user_dir),
			"%s/knarrsilq-test-XXXXXX", (tmp && tmp[0]) ? tmp : "/tmp");
		if (!mkdtemp(test_user_dir)) {
			quit_fmt("Cannot create '%s'", test_user_dir);
		}
		atexit(remove_test_user_dir);
	}

	string_free(ANGBAND_DIR_USER);
	ANGBAND_DIR_USER = string_make(userdir);
	string_free(ANGBAND_DIR_ARCHIVE);
	path_build(buf, sizeof(buf), userdir, "archive");
	ANGBAND_DIR_ARCHIVE = string_make(buf);
#ifdef USE_PRIVATE_PATHS
	string_free(ANGBAND_DIR_SCORES);
	path_build(buf, sizeof(buf), userdir, "scores");
	ANGBAND_DIR_SCORES = string_make(buf);
	string_free(ANGBAND_DIR_SAVE);
	path_build(buf, sizeof(buf), userdir, "save");
	ANGBAND_DIR_SAVE = string_make(buf);
	string_free(ANGBAND_DIR_PANIC);
	path_build(buf, sizeof(buf), userdir, "panic");
	ANGBAND_DIR_PANIC = string_make(buf);
#endif /* USE_PRIVATE_PATHS */
#endif /* PRIVATE_USER_PATH */
}

/*
 * Call this to initialise Angband's file paths before calling init_angband()
 * or similar.
 */
void set_file_paths(void) {
	char configpath[512], libpath[512], datapath[512];

	/*
	 * Allow TEST_DEFAULT_PATH to set all the paths for init_file_paths()
	 * if it is set and the user has not requested that the default paths
	 * be used.  TEST_DEFAULT_PATH would typically point to the top level
	 * of a source distribution + PATH_SEP + lib.  Could use a relative
	 * path, in which case it should be set so that it works from the
	 * working directory when a test case is run.
	 */
	my_strcpy(configpath, DEFAULT_CONFIG_PATH, sizeof(configpath));
	my_strcpy(libpath, DEFAULT_LIB_PATH, sizeof(libpath));
	my_strcpy(datapath, DEFAULT_DATA_PATH, sizeof(datapath));
#ifdef TEST_DEFAULT_PATH
	if (!forcepath) {
		my_strcpy(configpath, TEST_DEFAULT_PATH, sizeof(configpath));
		my_strcpy(libpath, TEST_DEFAULT_PATH, sizeof(libpath));
		my_strcpy(datapath, TEST_DEFAULT_PATH, sizeof(datapath));
	}
#endif /* TEST_DEFAULT_PATH */

	configpath[511] = libpath[511] = datapath[511] = '\0';

	if (!suffix(configpath, PATH_SEP))
		my_strcat(configpath, PATH_SEP, sizeof(configpath));
	if (!suffix(libpath, PATH_SEP))
		my_strcat(libpath, PATH_SEP, sizeof(libpath));
	if (!suffix(datapath, PATH_SEP))
		my_strcat(datapath, PATH_SEP, sizeof(datapath));

	init_file_paths(configpath, libpath, datapath);
	set_test_user_paths();
}

/*
 * Call this function to simulate init_stuff() and populate the *_info arrays
 */
void read_edit_files(void) {
	set_file_paths();
	init_game_constants();
	init_arrays();
}

struct chunk *t_build_arena(int height, int width) {
	if (!height)
		height = z_info->dungeon_hgt;
	if (!width)
		width = z_info->dungeon_wid;
	struct chunk *c = cave_new(height, width);

	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
			square_set_feat(c, loc(x, y), FEAT_FLOOR);

	for (int y = 0; y < height; y++) {
		square_set_feat(c, loc(0, y), FEAT_PERM);
		square_set_feat(c, loc(width - 1, y), FEAT_PERM);
	}

	for (int x = 0; x < width; x++) {
		square_set_feat(c, loc(x, 0), FEAT_PERM);
		square_set_feat(c, loc(x, height - 1), FEAT_PERM);
	}

	return c;
}

struct monster *t_add_monster(struct chunk *c, struct loc g, const char *race) {
	struct monster_race *r = lookup_monster(race);
	struct monster_group_info info = { 0, 0 };
	place_new_monster(c, g, r, false, false, info, ORIGIN_DROP);
	struct monster *m = square_monster(c, g);
	assert(m);
	return m;
}

/**
 * Return an empty grid next to centre, making one if there is none: the first
 * neighbour that is not permanent wall loses any monster, objects and traps
 * and becomes floor.  Returns loc(0, 0) only if every neighbour is permanent.
 */
struct loc t_free_neighbour(struct chunk *c, struct loc centre) {
	int i;

	for (i = 0; i < 8; i++) {
		struct loc grid = loc_sum(centre, ddgrid_ddd[i]);
		if (square_in_bounds_fully(c, grid) && square_isempty(c, grid))
			return grid;
	}
	for (i = 0; i < 8; i++) {
		struct loc grid = loc_sum(centre, ddgrid_ddd[i]);
		if (!square_in_bounds_fully(c, grid) ||
				square_isperm(c, grid) || square_isplayer(c, grid))
			continue;
		if (square_monster(c, grid)) delete_monster(c, grid);
		square_excise_pile(c, grid);
		square_destroy_trap(c, grid);
		square_set_feat(c, grid, FEAT_FLOOR);
		return grid;
	}
	return loc(0, 0);
}
