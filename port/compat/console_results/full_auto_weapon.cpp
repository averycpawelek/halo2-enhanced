// Check two cheats of the player's (include/cheats.h): full auto, and no overheating with unlimited ammunition.
// weapon_tick runs with the trigger held for a second on two made-up weapons, with the numbers of the Brute Shot (one
// shot a pull, then 0.3 s of recovery) and of the Plasma Rifle (9 shots a second, each with 0.15 of heat). An
// enemy's weapon has to stay as it is.
// @with src/weapon_holder.cpp

#ifndef PORT_CHEATS
#define PORT_CHEATS
#endif
#include "../../../src/weapons.cpp"
#include "check.h"

s_record_pool *g_object_headers;
s_tag_instance *g_tag_instances;
s_current_game *g_current_game;
s_game_time_globals *g_game_time_globals;
s_random_globals *g_random_seeds;

enum { k_unit, k_weapon, k_objects, k_ticks = 30 };

static bool port_ammunition, port_full_auto;
extern "C" long __cdecl port_cheat_on(long cheat) { return cheat == _cheat_unlimited_ammunition && port_ammunition; }
bool __cdecl full_auto_tag_is(long weapon_tag) { return port_full_auto && weapon_tag == 0; }

/* what a shot asks of the rest of the game */
static long port_shots;
long unit_get_player_index(long) { return NONE; }
void unit_report_weapon_noise(long, long, long) { port_shots++; }
void unit_camouflage_weaken(long, real, real) {}
void unit_zoom_cancel(long, bool) {}
real unit_weapon_get_barrel_blend(long, long) { return 0.0f; }
bool unit_is_dual_wielding(long) { return false; }
void object_wake_with_parents(long) {}
void player_marker_set_activity(long, char) {}
void unit_on_weapon_state_changed(long, long, long) {}
bool game_engine_player_has_infinite_ammunition(long) { return port_ammunition; }
point3f *object_get_world_position(long, point3f *point) { return point; }
long first_person_find_user_of_weapon(long) { return NONE; }
void first_person_weapon_apply_state(long, long, long, long) {}
short first_person_weapon_animation_ticks(long, long, short) { return 1; }
s_object *object_try_get(long index, dword) { return index == NONE ? 0 : (s_object *)WEAPON_GET(index); }
void simulation_weapon_mark_ammunition_changed(long) {}
bool location_point_is_submerged(s_location const *, point3f const *, short *) { return false; }

static s_unit_record port_unit;
static s_weapon port_weapon;
static s_weapon_definition port_definition;
static s_weapon_barrel_definition port_barrel;
static s_weapon_trigger_definition port_trigger;

/* Holds the trigger for a second and returns the shots. */
static long hold_trigger(long player)
{
	memset(&port_weapon, 0, sizeof(port_weapon));
	port_unit.controlling_player = player;
	port_weapon.parent_index = port_weapon.unit_index = k_unit;
	port_weapon.in_inventory = true;
	port_weapon.animation_state_offset = NONE;
	port_weapon.target_object_index = port_weapon.overheat_effect_index = NONE;
	port_weapon.draw_delay_elapsed = true;
	port_weapon.triggers[0].is_rearmed = true;
	port_weapon.barrels[0].effect_index = port_weapon.animation_graph_index = NONE;
	port_weapon.current_animation.graph_index = port_weapon.current_animation.index = NONE;
	port_shots = 0;
	for (long i = 0; i < k_ticks; i++)
	{
		port_weapon.input_commands = 1 << _weapon_control_primary_bit;
		weapon_tick(k_weapon);
	}
	return port_shots;
}

static void port_test(void)
{
	static s_record_pool objects;
	static s_object_header_datum headers[k_objects];
	static s_tag_instance tags[1];
	static s_current_game game;
	static s_game_time_globals time;
	static s_random_globals random;
	g_object_headers = &objects;
	objects.data = (byte *)headers;
	((s_weapon_header *)headers)[k_unit].weapon = (s_weapon *)&port_unit;
	((s_weapon_header *)headers)[k_weapon].weapon = &port_weapon;
	g_tag_instances = tags;
	tags[0].bytes = (byte *)&port_definition;
	g_current_game = &game;
	game.game_type = _game_state_campaign;
	g_game_time_globals = &time;
	time.ticks_per_second = 30;
	time.seconds_per_tick = 1.0f / 30.0f;
	g_random_seeds = &random;

	port_definition.model_index = port_definition.overheat_effect = NONE;
	port_definition.trigger_count = port_definition.barrel_count = 1;
	port_definition.triggers = &port_trigger;
	port_definition.barrels = &port_barrel;
	port_trigger.second_barrel_index = NONE;
	port_barrel.magazine_index = NONE;

	/* the Brute Shot */
	port_trigger.behavior = _trigger_behavior_once_per_pull;
	port_barrel.minimum_burst = port_barrel.maximum_burst = 1;
	port_barrel.recovery_time = 0.3f;
	long shots = hold_trigger(0);
	printf("one pull: %d shots\n", (int)shots);
	port_check(shots == 1, "a held trigger fires once without the cheat");
	port_full_auto = true;
	shots = hold_trigger(0);
	printf("full auto: %d shots\n", (int)shots);
	port_check(shots == k_full_auto_shots_per_second, "a held trigger fires at the SMG's rate with full auto");
	port_check(hold_trigger(NONE) == 1, "an enemy's weapon of the same kind fires once");
	game.game_type = _game_state_multiplayer;
	port_check(hold_trigger(0) == 1, "and so does the player's outside the campaign");
	game.game_type = _game_state_campaign;
	port_full_auto = false;

	/* the Plasma Rifle */
	port_trigger.behavior = _trigger_behavior_automatic;
	port_barrel.minimum_burst = port_barrel.maximum_burst = 0;
	port_barrel.recovery_time = 0.0f;
	port_barrel.initial_shots_per_second = 9.0f;
	port_barrel.final_shots_per_second = 9.0f;
	port_barrel.heat_per_shot = 0.15f;
	port_definition.overheat_threshold = 1.0f;
	port_definition.detonation_heat_threshold = 2.0f;
	hold_trigger(0);
	port_check(port_weapon.is_overheated, "the weapon overheats without the cheat");
	port_ammunition = true;
	shots = hold_trigger(0);
	printf("unlimited ammunition: %d shots\n", (int)shots);
	port_check(!port_weapon.is_overheated && port_weapon.heat == 0.0f && shots >= 7, "and stays cold with unlimited ammunition");
	hold_trigger(NONE);
	port_check(port_weapon.is_overheated, "an enemy's weapon overheats all the same");
}
