/* The player's powers (include/player_powers.h): four cheats of the campaign's pause menu, each with a button.

   - Grapple hook, the white button. The hook flies where the player looks and holds the level or an object. Its rope reels
     the player in, and does not stretch: a player who moves across it swings. A second press, a jump or the arrival lets go,
     and the player keeps the speed. A loose weapon comes to the player instead.
   - Windblast, the pad's up. Throws the characters, vehicles, crates and loose items in front of the player. It only ever
     adds to the velocity a thing has, so that blasts add up.
   - Blink, the pad's down. Puts the player where he looks, a short way off: on the floor, on a ledge, in front of a wall.
   - Watch, the back button. The camera follows what was thrown. The look turns it, and the character stands still.

   Buttons are read with every picture and carried out with the next tick. Lengths are world units (3.048 metres).
   The rope reckons in world units a tick, and the game in world units a second.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include <xtl.h>
#include <math.h>
#include <string.h>
#include "globals.h"
#include "cheats.h"
#include "player_powers.h"
#include "real_math_types.h"
#include "vector_products.h"
#include "matrix_products.h"
#include "vector_angle_and_perpendicular.h"
#include "object_kinds.h"
#include "object_datum.h"
#include "object_queries.h"
#include "object_iterator.h"
#include "object_transforms.h"
#include "object_attachment.h"
#include "object_tag_definitions.h"
#include "structure_location.h"
#include "camera_scripting_view.h"
#include "collision_flags.h"
#include "collision_queries.h"
#include "collision_result.h"
#include "character_physics_records.h"
#include "unit_record.h"
#include "unit_object_type.h"
#include "unit_eye_position.h"
#include "damage_report.h"
#include "bipeds.h"
#include "biped_airborne.h"
#include "biped_airborne_and_motion.h"
#include "game_havok_world.h"
#include "items.h"
#include "physics_globals.h"
#include "projectiles.h"
#include "creature_object_type.h"
#include "player_datum.h"
#include "local_players.h"
#include "player_control_gamepad_input.h"
#include "input_gamepads.h"
#include "window_manager.h"
#include "main_requests.h"
#include "cutscene_state.h"
#include "camera_modes.h"
#include "camera_command.h"
#include "camera_observer_motion.h"
#include "view_limits.h"
#include "render_view_storage.h"
#include "render_device.h"
#include "render_pass_states.h"
#include "vertex_inputs.h"
#include "frame_rate_poses.h"
#include "bent_time.h"

void __stdcall biped_apply_damage_impulse(long biped_object_index, vector3f const *impulse); /* bipeds.cpp */
void camera_install_update_callback(long index, void *proc, bool use_defaults);              /* camera_modes.cpp */
void camera_update_seat_view(long local_index, bool force);
void immediate_primitive_begin(long primitive);                                              /* render_filters_and_visibility.cpp */
void immediate_draw_finish(void);

#undef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))

namespace
{

enum e_power
{
	_power_grapple = 0,
	_power_windblast,
	_power_blink,
	_power_watch,
	k_power_count
};

/* the button of each and its cheat */
struct s_power_control
{
	long button;
	long cheat;
};
s_power_control const g_power_controls[k_power_count] =
{
	{ _gamepad_button_white, _cheat_grapple },
	{ _gamepad_button_pad_up, _cheat_windblast },
	{ _gamepad_button_pad_down, _cheat_blink },
	{ _gamepad_button_back, _cheat_watch },
};

/* ---- the hook's numbers ---- */

#define k_hook_range (30.0f / 3.048f)
#define k_hook_flight_speed 2.0f    /* world units a tick */
#define k_hook_return_speed 2.5f
#define k_reel_speed (15.0f / 3.048f)         /* world units a second, about twice a run */
#define k_reel_acceleration (120.0f / 3.048f) /* world units a second each second */
#define k_swing_acceleration (25.0f / 3.048f) /* the stick's, across the rope */
#define k_hold_turn 0.5f            /* how much of the way to the hold the player's motion turns at once */
#define k_lift_speed 0.04f          /* off the ground, world units a tick */
#define k_arrival_distance 0.45f
#define k_character_arrival_distance 0.9f
#define k_character_speed_kept 0.25f
#define k_progress_distance 0.02f
#define k_item_reach 0.35f
#define k_item_speed 9.0f           /* world units a second */
#define k_item_acceleration 1.8f    /* world units a second each tick */
#define k_item_arrival_distance 0.6f
#define k_rope_width 0.005f
#define k_rope_least_angle 0.0024f  /* two or three lines of a picture */
#define k_rope_sag 0.12f
#define k_hook_size 0.03f

enum
{
	k_stall_ticks = 8,
	k_early_release_ticks = 3,
	k_jump_release_ticks = 3,
	k_soft_landing_ticks = 15,
	k_item_ticks = 60,
	k_rope_parts = 24,
	k_triangles = 3 /* _immediate_primitive_triangles */
};

enum
{
	k_hook_stops_at = k_collision_level_geometry_mask | k_collision_with_objects_flag | k_collision_biped_flag |
		k_collision_vehicle_flag | k_collision_weapon_flag | k_collision_equipment_flag | k_collision_garbage_flag |
		k_collision_scenery_flag | k_collision_machine_flag | k_collision_control_flag | k_collision_light_fixture_flag |
		k_collision_crate_flag | k_collision_creature_flag | k_collision_skip_surface_bit_1_flag,
	/* what a gust does not go through */
	k_gust_stops_at = k_collision_level_geometry_mask | k_collision_with_objects_flag | k_collision_scenery_flag |
		k_collision_machine_flag | k_collision_skip_surface_bit_1_flag,
	/* what a body does not go through, the level's invisible walls too */
	k_body_stops_at = k_collision_path_clearance_mask
};

/* ---- the other powers' numbers ---- */

#define k_gust_range 5.0f
#define k_gust_cosine 0.75f
#define k_gust_speed 120.0f /* world units a second, times the share of a push that the object takes */
#define k_gust_most_speed 30.0f /* what one blast adds at most */
#define k_gust_lift 0.35f
#define k_gust_shot_speed 9.0f

#define k_blink_range 6.0f
#define k_blink_gap 0.05f
#define k_blink_ledge_height 0.8f
#define k_floor_cosine 0.7f

#define k_watch_range 300.0f
#define k_watch_moving_speed 9.0f
#define k_watch_aim_cosine 0.9f
#define k_watch_distance 4.5f
#define k_watch_distance_per_speed 0.2f
#define k_watch_most_distance 30.0f
#define k_watch_ease_seconds 0.4f
#define k_watch_rest_speed 0.3f
#define k_watch_most_pitch 1.4f

enum { k_most_launched = 32, k_watch_rest_seconds = 3, k_watch_gone_seconds = 2, k_launched_seconds = 15 };

enum e_hook_state
{
	_hook_idle = 0,
	_hook_flying,
	_hook_pulling,
	_hook_fetching,
	_hook_returning
};

struct s_hook
{
	long state;
	point3f origin;       /* of its flight, and goes on as the player went when it was fired */
	vector3f carried;     /* that motion, a tick's */
	vector3f direction;
	real flown;
	long object_index;    /* what it holds, NONE for the level */
	point3f anchor;       /* where, in the space of the object's first node */
	point3f head[2];      /* at the last tick and at this one */
	long ticks;
	real nearest;
	long nearest_tick;
	real length;
	bool just_held;
	bool from_ground;
	bool jump_held;
	bool jumped;
	bool let_go;          /* the second press */
	long released_time;   /* NONE: never */
};

struct s_watch
{
	bool on;
	long object_index;
	point3f place[2];     /* of what it follows, at the last step and at this one */
	long place_time;
	vector3f velocity;
	short cluster_index;
	real yaw, pitch;
	real distance;
	long rest_ticks;
	long gone_ticks;
};

struct s_player_powers
{
	long unit_index;
	bool held[k_power_count];
	bool pressed[k_power_count];
	s_hook hook;
	s_watch watch;
};

struct s_launched
{
	long object_index;
	long time;
};

s_player_powers g_players[k_local_player_limit];
s_launched g_launched[k_most_launched];
long g_launched_next;
long g_last_time = NONE;
bool g_is_ready;

/* ---- small things ---- */

real length(vector3f const &v)
{
	return (real)sqrt(length_sq3f(&v));
}

vector3f way(point3f const &from, point3f const &to)
{
	vector3f v;
	vector3f_assign(&v, to.x - from.x, to.y - from.y, to.z - from.z);
	return v;
}

vector3f scaled(vector3f const &v, real scale)
{
	vector3f out;
	vector3f_assign(&out, v.i * scale, v.j * scale, v.k * scale);
	return out;
}

vector3f sum(vector3f const &a, vector3f const &b)
{
	vector3f out;
	vector3f_assign(&out, a.i + b.i, a.j + b.j, a.k + b.k);
	return out;
}

point3f moved(point3f const &p, vector3f const &v, real scale)
{
	point3f out;
	real_point3d_set(&out, p.x + v.i * scale, p.y + v.j * scale, p.z + v.k * scale);
	return out;
}

/* makes it one long and gives the length it had; one of no length stays */
real make_unit(vector3f *v)
{
	real const size = length(*v);
	if (size < 0.00001f)
		return 0.0f;
	*v = scaled(*v, 1.0f / size);
	return size;
}

long now(void)
{
	return g_game_time_globals->game_time;
}

s_object_common_datum *object_get(long index)
{
	return index == NONE ? NULL : (s_object_common_datum *)object_try_get(index, k_object_all_types_mask);
}

bool is_character(s_object_common_datum const *object)
{
	return object && object->object_type == _object_kind_biped;
}

long user_unit(long user)
{
	if (!local_player_exists(user))
		return NONE;
	return PLAYER_DATUM_AT(g_local_player_assignments->entries[user])->unit_index;
}

/* the player's living character, NULL without one */
s_biped_record *user_biped(long user, long *index)
{
	*index = user_unit(user);
	s_object_common_datum *object = object_get(*index);
	return is_character(object) && !object->body_depleted ? (s_biped_record *)object : NULL;
}

/* where the player looks: the crosshair's way, which the character's own aim follows a little later */
void user_view(long user, long unit, point3f *eye, vector3f *forward)
{
	s_player_control_action_state const *control =
		(s_player_control_action_state const *)g_player_control_globals->entries + user;
	unit_get_eye_position(unit, eye);
	if (OBJECT_DATUM_AT(unit)->parent_index != NONE)
	{
		unit_get_aim_direction(unit, forward);
		make_unit(forward);
		return;
	}
	real const level = (real)cos(control->facing_pitch);
	vector3f_assign(forward, (real)cos(control->facing_yaw) * level, (real)sin(control->facing_yaw) * level,
		(real)sin(control->facing_pitch));
}

point3f body_middle(long biped_index)
{
	point3f middle;
	real height, radius;
	biped_get_collision_capsule(biped_index, &middle, &height, &radius);
	middle.z += height * 0.5f;
	return middle;
}

/* ---- the hook ---- */

void hook_return(s_hook *hook)
{
	hook->state = _hook_returning;
	hook->ticks = 0;
	hook->object_index = NONE;
}

void hook_let_go(s_hook *hook)
{
	hook_return(hook);
	hook->released_time = now();
}

/* where it holds now, in the world. False when what it held is gone */
bool hook_anchor(s_hook const *hook, point3f *anchor)
{
	if (hook->object_index == NONE)
	{
		*anchor = hook->anchor;
		return true;
	}
	if (!object_get(hook->object_index))
		return false;
	transform4x3f matrix;
	object_get_root_matrix(hook->object_index, &matrix);
	transform4x3f_apply_point(&matrix, &hook->anchor, anchor);
	return true;
}

/* turns the motion toward the hold by a share of the angle between them. The speed stays */
void turn_toward(vector3f const &to_hold, real share, vector3f *velocity)
{
	vector3f in = to_hold;
	real const speed = length(*velocity);
	if (speed < 0.00001f || make_unit(&in) == 0.0f)
		return;
	real const along = dot3f(velocity, &in);
	vector3f across = sum(*velocity, scaled(in, -along));
	real const across_speed = make_unit(&across);
	if (across_speed == 0.0f)
		return;
	real const angle = (real)atan2(across_speed, along) * (1.0f - share);
	*velocity = sum(scaled(in, (real)cos(angle) * speed), scaled(across, (real)sin(angle) * speed));
}

/* the pull inward along `out` (from the hold to the player) that ends the tick `rope` from the hold, from `loose`, where the
   player would come without one. Negative where he comes that near by himself. Where no pull is enough, the best one */
real rope_impulse(vector3f const &loose, vector3f const &out, real rope)
{
	real const along = dot3f(&loose, &out);
	real const rest = along * along - length_sq3f(&loose) + rope * rope;
	return rest < 0.0f ? along : along - (real)sqrt(rest);
}

/* A tick of the rope, seen from the hold: the player at `offset`, before the tick's gravity. The rope pulls along itself
   alone. The winch shortens it by `speed` where `pull` is enough for that, else by less. Where keeping its length takes more,
   as for a pendulum, it keeps the length. A shorter rope would turn the player faster and faster about the hold, so it takes
   off the speed across it that the shortening adds. Gives the rope's new length */
real rope_tick(vector3f const &offset, real distance, vector3f *velocity, real rope, real shortest, real speed, real pull,
	real gravity)
{
	vector3f const out = scaled(offset, 1.0f / distance);
	vector3f loose = sum(offset, *velocity);
	loose.k -= gravity;
	real const hold = rope_impulse(loose, out, rope);
	real const reel = rope_impulse(loose, out, rope - speed > shortest ? rope - speed : shortest);
	real const impulse = hold >= pull ? hold : reel <= pull ? (reel > 0.0f ? reel : 0.0f) : pull;
	*velocity = sum(*velocity, scaled(out, -impulse));
	real const new_rope = length(sum(loose, scaled(out, -impulse)));
	if (impulse > 0.0f && new_rope < rope)
	{
		real const outward = dot3f(velocity, &out);
		real const taken = (rope - new_rope) / distance;
		vector3f const across = sum(*velocity, scaled(out, -outward));
		*velocity = sum(*velocity, scaled(across, -taken));
	}
	return new_rope;
}

/* The loose item that lies where the hook came down, NONE without one. Weapons are flat, and hard to hit on the ground */
long item_near(point3f const &point)
{
	s_object_table_cursor walk;
	long best = NONE;
	real best_distance = k_item_reach;
	object_iterator_new(&walk, k_object_weapon_flag | k_object_equipment_flag, 0);
	while (object_advance_walk(&walk))
	{
		s_object_common_datum const *object = OBJECT_DATUM_AT(walk.object_index);
		real const distance = length(way(point, object->bounds_center));
		if (object->parent_index != NONE || object->is_hidden || object->location.cluster_index == NONE || distance >= best_distance)
			continue;
		best = walk.object_index;
		best_distance = distance;
	}
	return best;
}

/* takes hold of what stopped it */
void hook_hold(s_hook *hook, s_biped_record *biped, long unit, s_collision_test_result const &hit)
{
	long const held = hit.type == _collision_hit_object ? hit.struck_object_index : item_near(hit.point);
	s_object_common_datum *object = object_get(held);
	hook->head[1] = hit.point;
	hook->anchor = hit.point;
	hook->object_index = NONE;
	hook->ticks = 0;
	if (object)
	{
		transform4x3f matrix;
		hook->object_index = held;
		object_get_root_matrix(hook->object_index, &matrix);
		matrix4x3_unapply_point(&matrix, &hit.point, &hook->anchor);
		if (((1 << object->object_type) & k_object_item_mask) && object->parent_index == NONE)
		{
			hook->state = _hook_fetching;
			return;
		}
	}
	point3f const middle = body_middle(unit);
	hook->state = _hook_pulling;
	hook->nearest = hook->length = length(way(middle, hit.point));
	hook->nearest_tick = 0;
	hook->just_held = true;
	hook->from_ground = !(biped->biped_flags & k_biped_airborne_flag);
	hook->let_go = false;
}

void hook_fly(s_hook *hook, s_biped_record *biped, long unit)
{
	real const step = MIN(k_hook_flight_speed, k_hook_range - hook->flown);
	point3f const from = moved(hook->origin, hook->direction, hook->flown);
	vector3f const path = sum(scaled(hook->direction, step), hook->carried);
	s_collision_test_result hit;
	if (collision_trace_line(k_hook_stops_at, &from, &path, unit, NONE, &hit))
	{
		hook_hold(hook, biped, unit, hit);
		return;
	}
	hook->origin = moved(hook->origin, hook->carried, 1.0f);
	hook->flown += step;
	hook->head[1] = moved(hook->origin, hook->direction, hook->flown);
	if (hook->flown >= k_hook_range - 0.001f)
		hook_return(hook);
}

void hook_fire(s_hook *hook, s_biped_record *biped, long user, long unit)
{
	vector3f velocity;
	object_root_read_velocities(unit, &velocity, NULL);
	user_view(user, unit, &hook->origin, &hook->direction);
	hook->carried = scaled(velocity, g_game_time_globals->seconds_per_tick);
	hook->flown = 0.0f;
	hook->state = _hook_flying;
	hook->ticks = 0;
	hook->object_index = NONE;
	hook->head[0] = hook->head[1] = body_middle(unit);
	hook_fly(hook, biped, unit);
}

/* a loose item comes to the player */
void hook_fetch(s_hook *hook, long unit)
{
	s_object_common_datum *item = object_get(hook->object_index);
	if (!item || item->parent_index != NONE)
	{
		hook_let_go(hook);
		return;
	}
	hook->head[1] = item->bounds_center;
	vector3f to_player = way(item->bounds_center, body_middle(unit));
	real const distance = make_unit(&to_player);
	vector3f velocity;
	object_root_read_velocities(hook->object_index, &velocity, NULL);
	hook->ticks++;
	if (distance < k_item_arrival_distance || hook->ticks > (long)k_item_ticks)
	{
		vector3f const stop = scaled(velocity, -0.8f);
		item_apply_impulse(&stop, hook->object_index, false);
		hook_let_go(hook);
		return;
	}
	vector3f change = sum(scaled(to_player, k_item_speed), scaled(velocity, -1.0f));
	real const size = length(change);
	if (size > k_item_acceleration)
		change = scaled(change, k_item_acceleration / size);
	change.k += g_physics_globals->gravity * g_game_time_globals->seconds_per_tick;
	/* the first pull frees it from where it lies. Later ones leave out the spin that a hit gives */
	if (hook->ticks == 1 || item->havok_component_index == NONE)
		item_apply_impulse(&change, hook->object_index, false);
	else
		object_apply_impulse(hook->object_index, NONE, NULL, &change, NULL);
}

void hook_tick(long user, s_player_powers *player, s_biped_record *biped, long unit, bool able)
{
	s_hook *hook = &player->hook;
	bool const pressed = player->pressed[_power_grapple];

	if (!able || !cheat_is_active(_cheat_grapple))
	{
		if (hook->state == _hook_pulling)
			hook->released_time = now();
		hook->state = _hook_idle;
		return;
	}
	bool const jump = ((biped->input_buttons >> _input_jump_bit) & 1) != 0;
	hook->jumped = jump && !hook->jump_held;
	hook->jump_held = jump;
	hook->head[0] = hook->head[1];
	switch (hook->state)
	{
	case _hook_idle:
		if (pressed)
			hook_fire(hook, biped, user, unit);
		break;
	case _hook_flying:
		hook->ticks++;
		if (pressed)
			hook_return(hook);
		else
			hook_fly(hook, biped, unit);
		break;
	case _hook_pulling:
		hook->let_go = pressed;
		break;
	case _hook_fetching:
		if (pressed)
			hook_let_go(hook);
		else
			hook_fetch(hook, unit);
		break;
	case _hook_returning:
		if (pressed)
			hook_fire(hook, biped, user, unit);
		else
		{
			vector3f to_hand = way(hook->head[1], body_middle(unit));
			if (make_unit(&to_hand) <= k_hook_return_speed)
				hook->state = _hook_idle;
			else
				hook->head[1] = moved(hook->head[1], to_hand, k_hook_return_speed);
		}
		break;
	}
	/* in the air, so that the walker's physics neither brakes the player nor holds him to the floor */
	if (hook->state == _hook_pulling)
	{
		biped_mark_airborne(unit);
		if (hook->just_held)
			biped->jump_ticks = 0;
	}
}

/* ---- the windblast ---- */

void note_launched(long object)
{
	long slot = g_launched_next;
	for (long i = 0; i < (long)k_most_launched; i++)
		if (g_launched[i].object_index == object)
			slot = i;
	if (slot == g_launched_next)
		g_launched_next = (g_launched_next + 1) % (long)k_most_launched;
	g_launched[slot].object_index = object;
	g_launched[slot].time = now();
}

/* Adds a push to what an object does already. Never sets a velocity: pushes add up, in one blast or in many */
void push_object(long index, s_object_common_datum *object, vector3f const &push, point3f const &from)
{
	switch (object->object_type)
	{
	case _object_kind_biped:
	{
		/* The game's way for the push of an explosion. It takes half of it off for the living, which this gives back. On the
		   ground a walker's physics would hold the push to its own acceleration, so a strong one puts it in the air, where the
		   velocity stays. jump_ticks at 0 keeps the ground under its feet from ending that at once */
		vector3f const whole = object->body_depleted ? push : scaled(push, 2.0f);
		biped_apply_damage_impulse(index, &whole);
		((s_biped_record *)object)->jump_ticks = 0;
		break;
	}
	case _object_kind_weapon:
	case _object_kind_equipment:
	case _object_kind_garbage:
		item_apply_impulse(&push, index, false);
		break;
	case _object_kind_creature:
		creature_mark_pushed(index);
		creature_apply_impulse(index, &push);
		break;
	default:
	{
		/* a little before its middle, so that it tumbles */
		vector3f toward = way(object->bounds_center, from);
		make_unit(&toward);
		point3f const point = moved(object->bounds_center, toward, object->bounds_radius * 0.3f);
		object_apply_impulse(index, NONE, &point, &push, NULL);
		break;
	}
	}
}

void windblast(long user, long unit)
{
	point3f eye;
	vector3f forward;
	long const root = object_get_root(unit);
	s_object_common_datum const *own = OBJECT_DATUM_AT(unit);
	s_object_table_cursor walk;

	user_view(user, unit, &eye, &forward);
	object_iterator_new(&walk, k_object_units_items_crates_creatures_mask | k_object_projectile_flag, 0);
	while (object_advance_walk(&walk))
	{
		long const index = walk.object_index;
		s_object_common_datum *object = OBJECT_DATUM_AT(index);
		if (index == root || object->parent_index != NONE || object->is_hidden || object->location.cluster_index == NONE)
			continue;
		vector3f direction = way(eye, object->bounds_center);
		real const distance = make_unit(&direction);
		bool const around = distance <= object->bounds_radius;
		if (distance > k_gust_range + object->bounds_radius || (!around && dot3f(&direction, &forward) < k_gust_cosine))
			continue;
		s_collision_test_result hit;
		if (collision_trace_between_points(k_gust_stops_at, &eye, &object->bounds_center, unit, index, &hit))
			continue;
		if (around)
			direction = forward;

		object->credited_player_index = g_local_player_assignments->entries[user];
		object->owner_object_index = unit;
		object->owner_team = own->owner_team;
		if (object->object_type == _object_kind_projectile)
		{
			/* a shot that comes in goes back out, faster */
			vector3f velocity = object->linear_velocity;
			real const inward = -dot3f(&velocity, &forward);
			vector3f const push = scaled(forward, k_gust_shot_speed + (inward > 0.0f ? 2.0f * inward : 0.0f));
			projectile_apply_impulse(index, &push);
			note_launched(index);
			continue;
		}
		s_object_definition const *definition =
			(s_object_definition const *)g_tag_instances[object->definition_index & k_tag_index_mask].bytes;
		if (!(definition->acceleration_scale > 0.0001f) || (((1 << object->object_type) & k_object_unit_mask) &&
			((((s_unit_record *)object)->state_flags >> _unit_ignore_reaction_bit) & 1)))
			continue;
		/* (the eyes are above most things: not into the ground) */
		if (direction.k < 0.0f)
			direction.k = 0.0f;
		direction.k += k_gust_lift;
		make_unit(&direction);
		real const part = distance / k_gust_range;
		real const speed = MIN(k_gust_speed * definition->acceleration_scale, k_gust_most_speed) *
			(1.0f - 0.5f * (part < 1.0f ? part : 1.0f));
		push_object(index, object, scaled(direction, speed), eye);
		note_launched(index);
	}
}

/* ---- the blink ---- */

/* Puts the player's feet at a place if his body fits there and nothing solid is on the way from his eyes. Else he stays */
bool blink_to(long unit, point3f const &eye, point3f const &feet)
{
	s_biped_record *biped = (s_biped_record *)OBJECT_DATUM_AT(unit);
	s_biped_definition const *definition =
		(s_biped_definition const *)g_tag_instances[biped->definition_index & k_tag_index_mask].bytes;
	point3f const before = biped->position;
	s_location location;
	s_collision_test_result hit;
	point3f found;

	point3f middle = feet;
	middle.z += definition->biped.physics.height_standing * 0.5f;
	location_find_for_position(&location, &middle);
	if (location.cluster_index == NONE ||
		collision_trace_between_points(k_body_stops_at, &eye, &middle, unit, NONE, &hit))
		return false;
	if (!object_move_to_clear_spot(unit, NONE, &feet, &found, 0.0f, 0.15f, false))
		return false;

	/* the search for room can go round a corner or through a thin wall */
	middle = found;
	middle.z += definition->biped.physics.height_standing * 0.5f;
	location_find_for_position(&location, &middle);
	if (location.cluster_index == NONE || length(way(found, feet)) > 1.0f ||
		collision_trace_between_points(k_body_stops_at, &eye, &middle, unit, NONE, &hit))
	{
		object_set_position_and_axes(unit, &before, NULL, NULL, NULL, false);
		return false;
	}
	object_store_velocities(unit, g_real_math_zero_vector3d, NULL, false);
	havok_object_set_velocity(unit, (void *)g_real_math_zero_vector3d, NULL, true);
	biped_mark_airborne(unit);
	return true;
}

/* the top of a low wall that the view meets */
bool find_ledge(long unit, point3f const &point, vector3f const &forward, real radius, point3f *feet)
{
	vector3f across, down;
	s_collision_test_result hit;
	vector3f_assign(&across, forward.i, forward.j, 0.0f);
	if (make_unit(&across) == 0.0f)
		return false;
	point3f above = moved(point, across, 2.0f * radius + k_blink_gap);
	above.z += k_blink_ledge_height;
	vector3f_assign(&down, 0.0f, 0.0f, -(k_blink_ledge_height + 0.2f));
	if (!collision_trace_line(k_body_stops_at, &above, &down, unit, NONE, &hit) || hit.t <= 0.0f ||
		hit.plane.n.k < k_floor_cosine)
		return false;
	*feet = hit.point;
	feet->z += 0.01f;
	return true;
}

/* on the floor that the view meets, up on a ledge, in front of a wall, or in the air; else nearer */
void blink(long user, long unit)
{
	s_biped_record const *biped = (s_biped_record const *)OBJECT_DATUM_AT(unit);
	s_biped_definition const *definition =
		(s_biped_definition const *)g_tag_instances[biped->definition_index & k_tag_index_mask].bytes;
	real const radius = definition->biped.physics.radius;
	real const height = definition->biped.physics.height_standing;
	point3f eye, feet;
	vector3f forward;
	s_collision_test_result hit;
	real distance = k_blink_range;

	user_view(user, unit, &eye, &forward);
	real eye_height = eye.z - biped->position.z;
	eye_height = eye_height < radius ? radius : eye_height > height ? height : eye_height;
	vector3f const reach = scaled(forward, k_blink_range);
	if (collision_trace_line(k_body_stops_at, &eye, &reach, unit, NONE, &hit))
	{
		distance *= hit.t;
		if (hit.plane.n.k >= k_floor_cosine)
		{
			feet = hit.point;
			feet.z += 0.01f;
			if (blink_to(unit, eye, feet))
				return;
		}
		else if (hit.plane.n.k > -k_floor_cosine && find_ledge(unit, hit.point, forward, radius, &feet) &&
			blink_to(unit, eye, feet))
			return;
		real const back = distance - radius - k_blink_gap;
		feet = moved(eye, forward, back > 0.0f ? back : 0.0f);
		feet.z -= hit.plane.n.k <= -k_floor_cosine ? height + k_blink_gap : eye_height;
		if (blink_to(unit, eye, feet))
			return;
	}
	else
	{
		feet = moved(eye, forward, k_blink_range);
		feet.z -= eye_height;
		if (blink_to(unit, eye, feet))
			return;
	}
	for (long quarter = 3; quarter > 0; quarter--)
	{
		feet = moved(eye, forward, distance * (real)quarter * 0.25f);
		feet.z -= eye_height;
		if (blink_to(unit, eye, feet))
			return;
	}
}

/* ---- the watch camera ---- */

/* where what it follows is, with the first picture after each step. An object that is gone leaves the last place */
void watch_place(s_watch *watch)
{
	if (watch->place_time == now())
		return;
	watch->place_time = now();
	s_object_common_datum const *object = object_get(watch->object_index);
	/* In bent time the pictures go on along the object's last step until its next one, and so does the camera */
	if (object && bent_time_holds(watch->object_index))
	{
		point3f const &place = OBJECT_DATUM_AT(object_get_root(watch->object_index))->bounds_center;
		if (place.x == watch->place[1].x && place.y == watch->place[1].y && place.z == watch->place[1].z)
			return;
	}
	watch->place[0] = watch->place[1];
	if (!object)
	{
		vector3f_assign(&watch->velocity, 0.0f, 0.0f, 0.0f);
		return;
	}
	s_object_common_datum const *root = OBJECT_DATUM_AT(object_get_root(watch->object_index));
	if (root->location.cluster_index == NONE)
		return;
	watch->place[1] = root->bounds_center;
	watch->cluster_index = root->location.cluster_index;
	object_root_read_velocities(watch->object_index, &watch->velocity, NULL);
}

real watch_wanted_distance(s_watch const *watch)
{
	real const distance = k_watch_distance + k_watch_distance_per_speed * length(watch->velocity);
	return MIN(distance, k_watch_most_distance);
}

void __stdcall watch_camera_on_update(void *state, void *input, void *output)
{
	s_camera_update_input const *update = (s_camera_update_input const *)input;
	s_observer_command *command = (s_observer_command *)output;
	s_watch *watch = &g_players[update->local_player_index].watch;

	watch_place(watch);
	real const ease = update->elapsed_seconds / k_watch_ease_seconds;
	watch->distance += (watch_wanted_distance(watch) - watch->distance) * MIN(ease, 1.0f);

	real const level = (real)cos(watch->pitch);
	command->position = watch->place[1];
	vector3f_assign(&command->forward, (real)cos(watch->yaw) * level, (real)sin(watch->yaw) * level, (real)sin(watch->pitch));
	vector3f_get_up_for_forward(&command->forward, &command->up);
	command->velocity = watch->velocity;
	command->offset = *g_real_math_zero_vector3d;
	command->distance = watch->distance;
	command->field_of_view = g_camera_default_fov;
	command->timer = 0.0f; /* no blend: a blend falls behind something fast */
	command->flags = k_camera_command_sets_view_flag;
	camera_command_make_valid(command);
	/* the character does not act on the sticks and buttons (player_control_build_action) */
	g_camera_modes.entries[update->local_player_index].blocks_input = true;
}

bool watch_has_camera(long user)
{
	return g_camera_modes.entries[user].proc == (void *)watch_camera_on_update;
}

void watch_end(long user)
{
	s_watch *watch = &g_players[user].watch;
	watch->on = false;
	watch->object_index = NONE;
	/* a cutscene or the death of the player has taken the camera already */
	if (watch_has_camera(user))
		camera_update_seat_view(user, true);
}

/* what the player launched last and still moves, the fastest first; else what moves fast and is nearest to the crosshair,
   such as a grenade or a rocket; else what the player looks at */
long watch_choose(long user, long unit)
{
	long best = NONE;
	real best_speed = k_watch_rest_speed;
	vector3f velocity;

	for (long i = 0; i < (long)k_most_launched; i++)
	{
		s_launched const *launched = &g_launched[i];
		s_object_common_datum const *object = object_get(launched->object_index);
		if (!object || object->location.cluster_index == NONE ||
			now() - launched->time > g_game_time_globals->ticks_per_second * (long)k_launched_seconds)
			continue;
		object_root_read_velocities(launched->object_index, &velocity, NULL);
		if (length(velocity) > best_speed)
		{
			best = launched->object_index;
			best_speed = length(velocity);
		}
	}
	if (best != NONE)
		return best;

	point3f eye;
	vector3f forward;
	real best_cosine = k_watch_aim_cosine;
	s_object_table_cursor walk;
	long const root = object_get_root(unit);
	user_view(user, unit, &eye, &forward);
	object_iterator_new(&walk, k_object_units_items_crates_creatures_mask | k_object_projectile_flag, 0);
	while (object_advance_walk(&walk))
	{
		s_object_common_datum const *object = OBJECT_DATUM_AT(walk.object_index);
		if (walk.object_index == root || object->parent_index != NONE || object->is_hidden ||
			object->location.cluster_index == NONE)
			continue;
		object_root_read_velocities(walk.object_index, &velocity, NULL);
		vector3f direction = way(eye, object->bounds_center);
		real const distance = make_unit(&direction);
		real const cosine = dot3f(&direction, &forward);
		if (length(velocity) < k_watch_moving_speed || distance > k_watch_range || cosine < best_cosine)
			continue;
		best = walk.object_index;
		best_cosine = cosine;
	}
	if (best != NONE)
		return best;

	s_collision_test_result hit;
	vector3f const reach = scaled(forward, k_watch_range);
	if (collision_trace_line(k_hook_stops_at, &eye, &reach, unit, NONE, &hit) && hit.type == _collision_hit_object)
	{
		s_object_common_datum const *object = object_get(hit.struck_object_index);
		if (object && ((1 << object->object_type) & k_object_units_items_crates_creatures_mask))
			return object_get_root(hit.struck_object_index);
	}
	return NONE;
}

void watch_begin(long user, long unit)
{
	s_watch *watch = &g_players[user].watch;
	long const target = watch_choose(user, unit);
	if (target == NONE || target == object_get_root(unit) || *g_camera_scripting_enabled)
		return;
	point3f eye;
	vector3f forward;
	user_view(user, unit, &eye, &forward);
	memset(watch, 0, sizeof(*watch));
	watch->object_index = target;
	watch->place_time = NONE;
	watch->cluster_index = NONE;
	watch->yaw = (real)atan2(forward.j, forward.i);
	watch->pitch = (real)asin(forward.k < -0.95f ? -0.95f : forward.k > 0.95f ? 0.95f : forward.k);
	watch_place(watch);
	watch->place[0] = watch->place[1];
	watch->distance = watch_wanted_distance(watch);
	watch->on = true;
	camera_install_update_callback(user, (void *)watch_camera_on_update, false);
}

void watch_tick(long user, s_player_powers *player, long unit, bool able)
{
	s_watch *watch = &player->watch;
	long const second = g_game_time_globals->ticks_per_second;

	if (!watch->on)
	{
		/* (a revert can bring a camera back that was in the saved world) */
		if (watch_has_camera(user))
			watch_end(user);
		if (able && player->pressed[_power_watch] && cheat_is_active(_cheat_watch))
			watch_begin(user, unit);
		return;
	}
	watch->rest_ticks = length(watch->velocity) < k_watch_rest_speed ? watch->rest_ticks + 1 : 0;
	watch->gone_ticks = object_get(watch->object_index) ? 0 : watch->gone_ticks + 1;
	if (!able || player->pressed[_power_watch] || !watch_has_camera(user) || !cheat_is_active(_cheat_watch) ||
		watch->rest_ticks > second * (long)k_watch_rest_seconds || watch->gone_ticks > second * (long)k_watch_gone_seconds)
		watch_end(user);
}

void player_forget(s_player_powers *player, long unit)
{
	memset(&player->hook, 0, sizeof(player->hook));
	memset(&player->watch, 0, sizeof(player->watch));
	memset(player->pressed, 0, sizeof(player->pressed));
	player->unit_index = unit;
	player->hook.object_index = NONE;
	player->hook.released_time = NONE;
	player->watch.object_index = NONE;
	player->watch.cluster_index = NONE;
}

/* ---- the rope ---- */

typedef real t_color[4]; /* alpha, red, green, blue */
t_color const k_rope_edge = { 1.0f, 0.08f, 0.09f, 0.1f };
t_color const k_rope_middle = { 1.0f, 0.42f, 0.55f, 0.62f };
t_color const k_hook_light = { 1.0f, 0.62f, 0.66f, 0.7f };
t_color const k_hook_dark = { 1.0f, 0.16f, 0.17f, 0.19f };
t_color const k_hook_tip = { 1.0f, 1.0f, 0.62f, 0.2f };

void draw_corner(point3f const &p, t_color const &color)
{
	immediate_vertex_set_color(color);
	D3DDevice_SetVertexData4f(k_vertex_attribute_position, p.x, p.y, p.z, 1.0f);
}

void draw_triangle(point3f const &a, point3f const &b, point3f const &c, t_color const &color_a, t_color const &color_b,
	t_color const &color_c)
{
	draw_corner(a, color_a);
	draw_corner(b, color_b);
	draw_corner(c, color_c);
}

/* half the rope's width across the view */
vector3f rope_side(point3f const &eye, point3f const &point, vector3f const &along)
{
	vector3f const to_point = way(eye, point);
	real const least = length(to_point) * k_rope_least_angle;
	vector3f side;
	cross3f(&along, &to_point, &side);
	if (make_unit(&side) == 0.0f)
		vector3f_assign(&side, 0.0f, 0.0f, 1.0f);
	return scaled(side, 0.5f * (least > k_rope_width ? least : k_rope_width));
}

void draw_rope(point3f const &eye, point3f const &start, point3f const &end, real sag)
{
	point3f points[k_rope_parts + 1];
	vector3f const whole = way(start, end);
	for (long i = 0; i <= (long)k_rope_parts; i++)
	{
		real const t = (real)i / (real)k_rope_parts;
		points[i] = moved(start, whole, t);
		points[i].z -= sag * 4.0f * t * (1.0f - t);
	}
	for (long i = 0; i < (long)k_rope_parts; i++)
	{
		point3f const &a = points[i];
		point3f const &b = points[i + 1];
		vector3f along = way(a, b);
		if (make_unit(&along) == 0.0f)
			continue;
		vector3f const side_a = rope_side(eye, a, along);
		vector3f const side_b = rope_side(eye, b, along);
		point3f const left_a = moved(a, side_a, 1.0f), right_a = moved(a, side_a, -1.0f);
		point3f const left_b = moved(b, side_b, 1.0f), right_b = moved(b, side_b, -1.0f);
		draw_triangle(left_a, a, left_b, k_rope_edge, k_rope_middle, k_rope_edge);
		draw_triangle(a, b, left_b, k_rope_middle, k_rope_middle, k_rope_edge);
		draw_triangle(a, right_a, b, k_rope_middle, k_rope_edge, k_rope_middle);
		draw_triangle(right_a, right_b, b, k_rope_edge, k_rope_edge, k_rope_middle);
	}
}

/* a pointed claw */
void draw_hook(point3f const &head, vector3f const &forward)
{
	vector3f side, up;
	vector3f_get_up_for_forward(&forward, &up);
	cross3f(&up, &forward, &side);
	point3f const tip = moved(head, forward, k_hook_size), back = moved(head, forward, -0.5f * k_hook_size);
	point3f const ring[4] = { moved(head, side, 0.4f * k_hook_size), moved(head, up, 0.4f * k_hook_size),
		moved(head, side, -0.4f * k_hook_size), moved(head, up, -0.4f * k_hook_size) };
	for (long i = 0; i < 4; i++)
	{
		t_color const &face = i & 1 ? k_hook_light : k_hook_dark;
		draw_triangle(tip, ring[i], ring[(i + 1) & 3], k_hook_tip, face, face);
		draw_triangle(back, ring[(i + 1) & 3], ring[i], k_hook_dark, face, face);
	}
}

} /* namespace */

/* ---- what the game calls ---- */

void __cdecl player_powers_read_controls(long user, long controller, s_player_input_sample *sample)
{
	if (user < 0 || user >= (long)k_local_player_limit)
		return;
	s_player_powers *player = &g_players[user];
	s_input_state const *pad = input_current_buttons_and_sticks_inlined((short)controller);
	bool const captured = window_manager_is_input_captured(controller) || main_has_pending_request() || cutscene_is_playing();

	for (long i = 0; i < (long)k_power_count; i++)
	{
		long const button = g_power_controls[i].button;
		bool const held = pad && (button < (long)k_gamepad_analog_button_count ? pad->analog_button_frames_down[button] :
			pad->button_frames_down[button - (long)k_gamepad_analog_button_count]) != 0;
		if (held && !player->held[i] && !captured && cheat_is_active(g_power_controls[i].cheat))
			player->pressed[i] = true;
		player->held[i] = held;
	}
	if (cheat_is_active(_cheat_grapple))
		sample->action_buttons &=
			~((1 << _input_light_bit) | (1 << _input_main_switch_bit) | (1 << _input_offhand_switch_bit));
	if (cheat_is_active(_cheat_blink))
		sample->request_flags &= ~(dword)k_input_lower_weapon;

	if (player->watch.on && !captured)
	{
		real const pitch = player->watch.pitch + sample->pitch_delta;
		player->watch.yaw += sample->yaw_delta;
		player->watch.pitch = pitch < -k_watch_most_pitch ? -k_watch_most_pitch :
			pitch > k_watch_most_pitch ? k_watch_most_pitch : pitch;
	}
}

void __cdecl player_powers_tick(void)
{
	/* time that goes back is a checkpoint or another level: nothing noted before holds */
	bool const is_new = !g_is_ready || now() < g_last_time;
	if (is_new)
	{
		for (long i = 0; i < (long)k_most_launched; i++)
			g_launched[i].object_index = NONE;
		g_is_ready = true;
	}
	g_last_time = now();

	for (long user = 0; user < (long)k_local_player_limit; user++)
	{
		s_player_powers *player = &g_players[user];
		long unit;
		s_biped_record *biped = user_biped(user, &unit);
		if (is_new || player->unit_index != unit)
			player_forget(player, unit);
		bool const able = biped && !cutscene_is_playing();
		bool const on_foot = able && biped->parent_index == NONE && biped->physics_mode == _biped_physics_walking;

		/* a player who watches stands still */
		if (player->watch.on)
			player->pressed[_power_grapple] = player->pressed[_power_windblast] = player->pressed[_power_blink] = false;

		hook_tick(user, player, biped, unit, on_foot);
		if (able && player->pressed[_power_windblast])
			windblast(user, unit);
		if (on_foot && player->pressed[_power_blink])
		{
			if (player->hook.state != _hook_idle)
				hook_let_go(&player->hook);
			blink(user, unit);
		}
		watch_tick(user, player, unit, able);
		memset(player->pressed, 0, sizeof(player->pressed));
	}
}

void __cdecl player_powers_pull(long biped_index, s_biped_movement_input const *input, s_biped_physics_move *move)
{
	s_hook *hook = NULL;
	for (long user = 0; user < (long)k_local_player_limit; user++)
		if (g_players[user].unit_index == biped_index && g_players[user].hook.state == _hook_pulling)
			hook = &g_players[user].hook;
	if (!hook || biped_index == NONE)
		return;

	s_biped_record *biped = (s_biped_record *)OBJECT_DATUM_AT(biped_index);
	real const tick = g_game_time_globals->seconds_per_tick;
	point3f anchor;
	if (biped->physics_mode != _biped_physics_walking || !hook_anchor(hook, &anchor))
	{
		hook_let_go(hook);
		return;
	}
	/* what it holds is taken to move on as it did. A jump of its own is a teleporter or a script */
	vector3f motion = way(hook->head[0], anchor);
	if (hook->just_held || length(motion) > 4.0f)
		motion = *g_real_math_zero_vector3d;
	hook->head[1] = anchor;

	point3f const middle = body_middle(biped_index);
	vector3f const offset = way(anchor, middle);
	real const distance = length(offset);
	s_object_common_datum const *object = object_get(hook->object_index);
	bool const at_character = is_character(object);
	real const arrival = at_character ? k_character_arrival_distance : k_arrival_distance;
	vector3f velocity = scaled(input->body_velocity, tick);
	if (hook->just_held)
	{
		turn_toward(scaled(offset, -1.0f), k_hold_turn, &velocity);
		if (hook->from_ground && velocity.k < k_lift_speed)
			velocity.k = k_lift_speed;
		hook->just_held = false;
	}
	velocity = sum(velocity, scaled(motion, -1.0f));

	/* A fast player is let go a little early, so that he flies on and is not whipped about the hold */
	real release = arrival;
	if (!at_character && distance > 0.001f)
	{
		real const inward = -dot3f(&velocity, &offset) / distance;
		release += (inward > 0.0f ? inward : 0.0f) * (real)k_early_release_ticks;
	}
	hook->ticks++;
	/* something in the way kept the player farther off than the rope: it gives */
	bool const held_back = distance > hook->length + k_progress_distance;
	hook->length = held_back || distance < hook->length ? distance : hook->length;
	bool const jumps = hook->jumped && hook->ticks > (long)k_jump_release_ticks;
	bool const arrives = distance < release || hook->length <= arrival + 0.0001f;
	if (distance < hook->nearest - k_progress_distance)
	{
		hook->nearest = distance;
		hook->nearest_tick = hook->ticks;
	}
	else if (!held_back)
		hook->nearest_tick = hook->ticks;
	long const most_ticks = (long)((k_hook_range * 1.5f / k_reel_speed + k_reel_speed / k_reel_acceleration + 1.0f) / tick);
	if (arrives || jumps || hook->let_go || hook->ticks - hook->nearest_tick > (long)k_stall_ticks ||
		hook->ticks > most_ticks || distance > k_hook_range * 1.5f)
	{
		/* the player flies on with the speed he has */
		move->velocity = input->body_velocity;
		move->velocity.k -= input->gravity * tick;
		if (jumps)
			move->velocity.k += ((s_biped_definition const *)
				g_tag_instances[biped->definition_index & k_tag_index_mask].bytes)->biped.jump_velocity;
		else if (arrives && at_character)
			move->velocity = scaled(move->velocity, k_character_speed_kept);
		hook_let_go(hook);
		return;
	}

	/* the stick pushes across the rope. Along it is the winch's part */
	vector3f push;
	vector3f_assign(&push, input->direction.i * biped->throttle.i - input->direction.j * biped->throttle.j,
		input->direction.j * biped->throttle.i + input->direction.i * biped->throttle.j, 0.0f);
	if (length(push) > 1.0f)
		make_unit(&push);
	push = sum(push, scaled(offset, -dot3f(&push, &offset) / (distance * distance)));
	velocity = sum(velocity, scaled(push, k_swing_acceleration * tick * tick));

	real const gravity = input->gravity * tick * tick;
	hook->length = rope_tick(offset, distance, &velocity, hook->length, arrival, k_reel_speed * tick,
		k_reel_acceleration * tick * tick, gravity);
	velocity = sum(velocity, motion);
	velocity.k -= gravity;
	move->velocity = scaled(velocity, 1.0f / tick);
}

bool __cdecl player_powers_break_fall(long biped_index)
{
	for (long user = 0; user < (long)k_local_player_limit; user++)
	{
		s_hook const *hook = &g_players[user].hook;
		if (biped_index == NONE || g_players[user].unit_index != biped_index)
			continue;
		return hook->state == _hook_pulling || (hook->released_time != NONE && now() >= hook->released_time &&
			now() - hook->released_time <= (long)k_soft_landing_ticks);
	}
	return false;
}

short __cdecl player_powers_watched_cluster(long user)
{
	s_watch const *watch = &g_players[user].watch;
	return watch->on && object_get(watch->object_index) ? watch->cluster_index : (short)NONE;
}

bool __cdecl player_powers_watch_shift(long user, vector3f *shift)
{
	s_watch const *watch = &g_players[user].watch;
	if (!watch->on || !watch_has_camera(user))
		return false;
	*shift = way(watch->place[1], watch->place[0]);
	return true;
}

void __cdecl player_powers_draw_ropes(void)
{
	long const viewer = g_render_view_storage.view_context.local_user;
	bool begun = false;

	if (viewer == NONE)
		return;
	s_camera_observer_view const *view = &g_camera_observer_cameras[viewer].view;
	for (long user = 0; user < (long)k_local_player_limit; user++)
	{
		s_hook const *hook = &g_players[user].hook;
		long unit;
		if (hook->state == _hook_idle || !user_biped(user, &unit) || unit != g_players[user].unit_index)
			continue;
		/* objects stand between the last step and this one in this picture, and so does the hook */
		point3f start, head = moved(hook->head[0], way(hook->head[0], hook->head[1]), port_poses_part());
		if (hook->state == _hook_pulling)
			hook_anchor(hook, &head);
		if (user == viewer && camera_get_view_type(user) == _camera_view_first_person)
		{
			/* the left wrist, at the bottom left of the view */
			vector3f left;
			cross3f(&view->up, &view->forward, &left);
			start = moved(view->position, view->forward, 0.25f);
			start = moved(start, left, 0.09f);
			start = moved(start, view->up, -0.12f);
		}
		else
			start = OBJECT_DATUM_AT(unit)->bounds_center;
		vector3f forward = way(start, head);
		if (make_unit(&forward) == 0.0f)
			continue;
		if (!begun)
		{
			immediate_draw_begin_world(1);
			immediate_primitive_begin(k_triangles);
			begun = true;
		}
		draw_rope(view->position, start, head, hook->state == _hook_flying || hook->state == _hook_returning ? k_rope_sag : 0.0f);
		draw_hook(head, forward);
	}
	if (begun)
		immediate_draw_finish();
}
