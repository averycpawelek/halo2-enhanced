/* The campaign's cheat Spawn Enemy (include/spawn_enemy.h). The game makes the enemy as it makes one that comes out of a
   dead one: without a squad, and one near by takes it in. It gets the weapon and grenades of a squad of this level with the
   same character, a different one each time, so that nothing appears that the level does not hold.

   In the levels where the Covenant fights beside the player, the enemy joins a team that is hostile to the player.

   This file uses the game's build flags. Lengths are world units (3.048 metres). */

#include "base_definitions.h"
#include <xtl.h>
#include <math.h>
#include "globals.h"
#include "cheats.h"
#include "spawn_enemy.h"
#include "bent_time.h"
#include "game_notes.h"
#include "real_math_types.h"
#include "tag_groups.h"
#include "tag_links.h"
#include "map_tags_and_load_progress.h"
#include "object_kinds.h"
#include "object_datum.h"
#include "object_queries.h"
#include "collision_flags.h"
#include "collision_queries.h"
#include "collision_result.h"
#include "unit_record.h"
#include "unit_object_type.h"
#include "unit_eye_position.h"
#include "player_datum.h"
#include "local_players.h"
#include "player_control_gamepad_input.h"
#include "scenario_squads.h"
#include "scenario_object_placement.h"
#include "character_tag_accessors.h"
#include "actor_datum.h"
#include "actor_lifecycle.h"
#include "actor_state_and_controls.h"
#include "actor_unit_management.h"
#include "ai_team_sides.h"
#include "game_allegiances.h"

namespace
{

#define k_spawn_range 5.0f
#define k_spawn_wall_gap 0.8f
#define k_spawn_drop 6.0f

enum
{
	k_controllers = 4,
	k_swarm_size = 6,
	k_spawn_flying = 2, /* of s_actor_spawn_placement::movement_mode. Counts for those that can fly */
	k_flood_team = 4,
	k_sentinel_team = 5,
	k_heretic_team = 6,
	k_stops_at = k_collision_path_clearance_mask
};

/* each controller's choice: the tag and whether there is one */
struct s_choice
{
	bool made;
	long tag;
};
s_choice g_choices[k_controllers];
long g_spawned; /* chooses among the level's weapons for a character */

/* the choice can be from another level */
bool character_is_loaded(long tag)
{
	long const index = tag & k_tag_index_mask;
	return index < cache_file_globals.tags->instance_count && g_tag_instances[index].group_tag == _tag_code_character &&
		g_tag_instances[index].datum_index == tag;
}

/* the weapons and grenades of one of the level's squads with this character */
void choose_arms(long character, s_actor_spawn_placement *placement)
{
	s_loaded_scenario const *scenario = g_scenario;
	long count = 0;
	for (long pass = 0; pass < 2; pass++)
	{
		long wanted = count ? g_spawned % count : 0;
		if (pass && !count)
			return;
		for (long i = 0; i < scenario->squad_count; i++)
		{
			s_squad_placement_definition const *squad = &scenario->squads[i];
			for (long j = 0; j < squad->count; j++)
			{
				s_squad_starting_location const *start = &squad->entries[j];
				short const kind = start->character_type_index != NONE ? start->character_type_index : squad->character_type_index;
				short const primary = start->primary_weapon_index != NONE ? start->primary_weapon_index : squad->primary_weapon_index;
				if (kind < 0 || kind >= scenario->character_count || scenario->character_references[kind].tag_index != character ||
					primary < 0 || primary >= scenario->weapon_palette_count ||
					((s_scenario_palette_entry const *)scenario->weapon_palette)[primary].tag_index == NONE)
					continue;
				if (!pass)
					count++;
				else if (!wanted--)
				{
					placement->primary_weapon_index = primary;
					placement->secondary_weapon_index = start->secondary_weapon_index != NONE ?
						start->secondary_weapon_index : squad->secondary_weapon_index;
					placement->grenade_type = squad->grenade_type;
					return;
				}
			}
		}
	}
}

/* on the floor in front of the player, nearer if something is in the way. False if there is no floor */
bool find_place(long user, long unit, point3f *place, real *yaw)
{
	s_player_control_action_state const *control =
		(s_player_control_action_state const *)g_player_control_globals->entries + user;
	point3f eye;
	vector3f reach, down;
	s_collision_test_result hit;
	real distance = k_spawn_range;

	unit_get_eye_position(unit, &eye);
	real const i = (real)cos(control->facing_yaw), j = (real)sin(control->facing_yaw);
	vector3f_assign(&reach, i * k_spawn_range, j * k_spawn_range, 0.0f);
	if (collision_trace_line(k_stops_at, &eye, &reach, unit, NONE, &hit))
		distance = distance * hit.t - k_spawn_wall_gap;
	*yaw = (real)atan2(-j, -i);
	vector3f_assign(&down, 0.0f, 0.0f, -k_spawn_drop);
	for (; distance >= k_spawn_wall_gap; distance -= 1.0f)
	{
		real_point3d_set(place, eye.x + i * distance, eye.y + j * distance, eye.z);
		if (collision_trace_line(k_stops_at, place, &down, unit, NONE, &hit) && hit.t > 0.0f)
		{
			*place = hit.point;
			place->z += 0.05f;
			return true;
		}
	}
	return false;
}

/* a team that fights the player, the enemy's own if that does */
short hostile_team(short own)
{
	static short const teams[] = { k_ai_covenant_team, k_ai_prophet_team, k_heretic_team, k_flood_team, k_sentinel_team };
	if (game_is_team_hostile(own, k_ai_player_team))
		return own;
	for (long i = 0; i < NUMBEROF(teams); i++)
		if (game_is_team_hostile(teams[i], k_ai_player_team))
			return teams[i];
	return own;
}

void spawn(long user, long unit, long character)
{
	s_actor_spawn_placement placement;
	point3f place;
	real yaw;
	if (!find_place(user, unit, &place, &yaw))
	{
		port_game_note("an enemy from the cheats did not appear: there is no floor in front of the player");
		return;
	}
	placement.position = place;
	placement.yaw = yaw;
	placement.grenade_type = 0;
	placement.creature_count = k_swarm_size;
	placement.movement_mode = k_spawn_flying;
	choose_arms(character, &placement);
	g_spawned++;

	long const index = actor_create_from_placement(character, NONE, (s_squad_starting_location const *)&placement, false);
	if (index == NONE)
	{
		port_game_note("an enemy from the cheats did not appear: the game has no room for another");
		return;
	}
	s_actor_view *actor = actor_get(index);
	short const team = hostile_team(actor->team);
	if (team != actor->team)
		actor_assign_allegiance(index, team);
	if (actor->unit_index != NONE)
		object_move_to_clear_spot(actor->unit_index, NONE, &place, NULL, 0.0f, 0.3f, false);
	actor->reassignment_ticks = g_game_time_globals->ticks_per_second;
	actor->awaiting_squad_flag = true;
	actor->is_cleanup_eligible = true;
	actor_change_activation(index, true);
	port_game_note("an enemy from the cheats appeared");
}

} /* namespace */

void __cdecl spawn_enemy_choose(long controller, long character_tag)
{
	if (controller < 0 || controller >= k_controllers)
		return;
	g_choices[controller].made = true;
	g_choices[controller].tag = character_tag;
}

void __cdecl spawn_enemy_tick(void)
{
	/* while time is stopped the choice waits */
	if (g_current_game->game_type != _game_state_campaign || !bent_time_world_ticks())
		return;
	for (long user = 0; user < (long)k_local_player_limit; user++)
	{
		if (!local_player_exists(user))
			continue;
		s_player_datum const *player = PLAYER_DATUM_AT(g_local_player_assignments->entries[user]);
		long const controller = player->controller_index;
		if (controller < 0 || controller >= k_controllers || !g_choices[controller].made || player->unit_index == NONE)
			continue;
		g_choices[controller].made = false;
		if (character_is_loaded(g_choices[controller].tag))
			spawn(user, player->unit_index, g_choices[controller].tag);
	}
}
