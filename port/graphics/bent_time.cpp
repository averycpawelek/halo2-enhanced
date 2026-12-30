/* Bent time: Stop Time and Slow Time, for the players of the campaign (include/bent_time.h).

   With the cheat Time Powers on, right on the D-pad stops the world or lets it go on, and left slows it to a quarter.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include "globals.h"
#include "cheats.h"
#include "bent_time.h"
#include "cutscene_state.h"
#include "data_array.h"
#include "game_havok_world.h"
#include "havok_collision_listeners.h"
#include "havok_components.h"
#include "havok_motion_kinds.h"
#include "havok_reference.h"
#include "input_gamepads.h"
#include "object_datum.h"
#include "object_iterator.h"
#include "object_kinds.h"
#include "object_queries.h"
#include "player_datum.h"
#include "player_queries.h"
#include "unit_record.h"
#include "biped_airborne.h"
#include "biped_airborne_and_motion.h"
#include "character_physics_records.h"

#define k_slow_rate 0.25f
#define k_ease 0.35f /* of the way to the new speed, each tick */
/* a character on the ground that has been pushed to more than this while held, in world units a second, takes off when time
   goes on. Walking would swallow the push otherwise */
#define k_launch_speed 4.0f

enum { k_most_held = 1024, _pad_left = _gamepad_button_pad_left - k_gamepad_analog_button_count,
	_pad_right = _gamepad_button_pad_right - k_gamepad_analog_button_count };

static bool g_stopped;
static bool g_slowed;
static real g_rate = 1.0f;
static real g_progress;
static bool g_world_ticks = true;
static bool g_was_held;
static long g_since_world;

struct s_held_body
{
	hkRigidBody *body;
	__m128 linear;
	__m128 angular;
};
static s_held_body g_held[k_most_held];
static long g_held_count;

static void let_all_go(void)
{
	g_stopped = false;
	g_slowed = false;
	g_rate = 1.0f;
	g_progress = 0.0f;
	g_world_ticks = true;
}

void __cdecl bent_time_read_buttons(void)
{
	if (!cheat_is_active(_cheat_time_powers))
		return;
	static bool was_down[k_maximum_gamepads][2];
	for (short pad = 0; pad < (short)k_maximum_gamepads; pad++)
	{
		s_input_state const *state = input_current_buttons_and_sticks_inlined(pad);
		bool const stop = state && state->button_frames_down[_pad_right];
		bool const slow = state && state->button_frames_down[_pad_left];
		if (stop && !was_down[pad][0])
			g_stopped = !g_stopped;
		if (slow && !was_down[pad][1])
			g_slowed = !g_slowed;
		was_down[pad][0] = stop;
		was_down[pad][1] = slow;
	}
}

/* the characters that were pushed off their feet while they were held */
static void launch_the_pushed(void)
{
	s_object_table_cursor walk;
	s_object *object;
	object_iterator_new(&walk, k_object_biped_flag, 0);
	while ((object = object_advance_walk(&walk)) != NULL)
	{
		s_biped_record *biped = (s_biped_record *)object;
		vector3f const &velocity = ((s_object_common_datum *)object)->linear_velocity;
		if (biped->controlling_player == NONE && ((s_object_common_datum *)object)->parent_index == NONE &&
			biped->physics_mode == _biped_physics_walking && !(biped->biped_flags_low & k_biped_airborne_flag) &&
			velocity.i * velocity.i + velocity.j * velocity.j + velocity.k * velocity.k > k_launch_speed * k_launch_speed)
			biped_mark_airborne(walk.object_index);
	}
}

void __cdecl bent_time_tick_begin(void)
{
	if (!cheat_is_active(_cheat_time_powers) || (g_cutscene_globals && g_cutscene_globals->is_playing))
		let_all_go();
	else
	{
		real const target = g_stopped ? 0.0f : g_slowed ? k_slow_rate : 1.0f;
		g_rate += (target - g_rate) * k_ease;
		if (g_rate - target < 0.01f && target - g_rate < 0.01f)
			g_rate = target;
		g_progress += g_rate;
		g_world_ticks = g_progress >= 0.9999f;
		if (g_world_ticks)
			g_progress = g_progress > 1.0f && g_rate < 1.0f ? g_progress - 1.0f : 0.0f;
	}
	if (g_world_ticks && g_was_held)
		launch_the_pushed();
	g_was_held = !g_world_ticks;
	g_since_world = g_world_ticks ? 0 : g_since_world + 1;
}

bool __cdecl bent_time_world_ticks(void)
{
	return g_world_ticks;
}

float __cdecl bent_time_world_rate(void)
{
	return g_rate;
}

long __cdecl bent_time_ticks_since_world(void)
{
	return g_since_world;
}

float __cdecl bent_time_world_part(float part)
{
	real const way = g_progress + g_rate * part;
	return way < 1.0f ? way : 1.0f;
}

bool __cdecl bent_time_is_of_world(long object_index)
{
	long const root = object_get_root(object_index);
	s_player_iterator players;
	players.data = g_player_records;
	players.index = NONE;
	players.datum_index = NONE;
	while (player_iterator_next_with_unit((long *)&players))
		if (object_get_root(players.player->unit_index) == root)
			return false;
	return true;
}

bool __cdecl bent_time_holds(long object_index)
{
	return !g_world_ticks && object_index != NONE && bent_time_is_of_world(object_index);
}

bool __cdecl bent_time_holds_effect(long object_index, long weapon_view_index)
{
	if (g_world_ticks || weapon_view_index != NONE)
		return false;
	return object_index == NONE || bent_time_holds(object_index);
}

bool __cdecl bent_time_holds_body(void const *body)
{
	if (g_world_ticks)
		return false;
	long const component = havok_entity_property_get((hkEntity const *)body, HAVOK_PROPERTY_COMPONENT_INDEX);
	return component != NONE && bent_time_holds(havok_component_get(component)->object_index);
}

/* The held bodies' velocities stand aside during the step: what looks at them there (damage by a collision, the sweep for
   the time of a contact) finds bodies at rest */
void __cdecl bent_time_physics_begin(void)
{
	g_held_count = 0;
	if (g_world_ticks)
		return;
	s_havok_island_entity_iterator walk;
	walk.groups = (s_havok_world_islands *)g_physics_simulation_world;
	walk.mode = _havok_island_walk_active;
	walk.visiting_inactive_islands = false;
	walk.group = NONE;
	walk.index = NONE;
	walk.unused_walk_flag = true;
	++g_havok_entity_iteration_depth;
	while (g_held_count < (long)k_most_held && havok_island_entity_iterator_next(&walk))
	{
		hkRigidBody *body = (hkRigidBody *)(!walk.visiting_inactive_islands ?
			walk.groups->active_islands[walk.group]->entities[walk.index] :
			walk.groups->inactive_islands[walk.group]->entities[walk.index]);
		if (body->m_fixed || !bent_time_holds_body(body))
			continue;
		s_held_body *held = &g_held[g_held_count++];
		held->body = body;
		held->linear = *(__m128 const *)&body->m_motion->m_linear_velocity;
		held->angular = *(__m128 const *)&body->m_motion->m_angular_velocity;
		*(__m128 *)&body->m_motion->m_linear_velocity = _mm_setzero_ps();
		*(__m128 *)&body->m_motion->m_angular_velocity = _mm_setzero_ps();
		++((c_havok_reference_counted *)body)->reference_count;
	}
	--g_havok_entity_iteration_depth;
}

/* a push that came in the step counts too */
void __cdecl bent_time_physics_end(void)
{
	for (long i = 0; i < g_held_count; i++)
	{
		s_held_body *held = &g_held[i];
		__m128 *linear = (__m128 *)&held->body->m_motion->m_linear_velocity;
		__m128 *angular = (__m128 *)&held->body->m_motion->m_angular_velocity;
		*linear = _mm_add_ps(*linear, held->linear);
		*angular = _mm_add_ps(*angular, held->angular);
		havok_reference_remove((c_havok_reference_counted *)held->body);
	}
	g_held_count = 0;
}
