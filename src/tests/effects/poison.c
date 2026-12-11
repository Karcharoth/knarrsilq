/*
 * effects/poison
 * Test that poison damage from a potion is entered in the combat rolls.
 */

#include "unit-test.h"
#include "test-utils.h"
#include "effects.h"
#include "game-event.h"
#include "init.h"
#include "player-birth.h"

static int attacks, damages, damage_before_attack;

static void attack_handler(game_event_type type, game_event_data *data,
		void *user)
{
	attacks++;
}

static void damage_handler(game_event_type type, game_event_data *data,
		void *user)
{
	if (damages >= attacks) damage_before_attack++;
	damages++;
}

int setup_tests(void **state) {
	set_file_paths();
	if (!init_angband()) {
		return 1;
	}
	if (!player_make_simple(NULL, NULL, "Tester")) {
		cleanup_angband();
		return 1;
	}
	event_add_handler(EVENT_COMBAT_ATTACK, attack_handler, NULL);
	event_add_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	return 0;
}

int teardown_tests(void *state) {
	event_remove_handler(EVENT_COMBAT_ATTACK, attack_handler, NULL);
	event_remove_handler(EVENT_COMBAT_DAMAGE, damage_handler, NULL);
	cleanup_angband();
	return 0;
}

/* Each poison damage roll follows an attack entry of its own */
static int test_attack_first(void *state) {
	attacks = 0;
	damages = 0;
	damage_before_attack = 0;
	effect_simple(EF_POISON_DAMAGE, source_player(), "5d4", 0, 0, 0, NULL);
	effect_simple(EF_POISON_DAMAGE, source_player(), "5d4", 0, 0, 0, NULL);
	eq(attacks, 2);
	eq(damages, 2);
	eq(damage_before_attack, 0);
	ok;
}

const char *suite_name = "effects/poison";
struct test tests[] = {
	{ "attack first", test_attack_first },
	{ NULL, NULL }
};
