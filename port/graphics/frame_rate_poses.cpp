/* The places between two steps of the world, for 60 or 120 pictures a second (HALO2_PORT_FRAME_RATE,
   frame_rate.cpp).

   The world moves in 30 steps a second, so with 60 pictures every second one has no step of its own, and with 120 three in
   four. The picture that comes with a step shows everything a part of the way from the step before to this one: a half, or a
   quarter. The next ones go on by the same part, and the last shows the step itself. All moves evenly, later than the
   console's by a step less one picture: a sixtieth of a second, or a fortieth with 120.

   port_poses_note keeps the poses before the steps of a picture. port_poses_begin puts the poses between into the game's
   records and port_poses_end puts the game's own back, bit by bit, so the world never sees them. Both stand around the
   drawing (held_frames.cpp).

   The player's own camera is shown between too, but looks where the controls turned it with this picture.

   A pose is between only where the thing moved: what is new, was moved to another place, or turned
   by more than a quarter turn is drawn where it is.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include "bit_vector.h"
#include "globals.h"
#include "camera_modes.h"
#include "cutscene_state.h"
#include "data_array.h"
#include "first_person_storage.h"
#include "game_loop.h"
#include "game_time.h"
#include "local_player_lookup.h"
#include "matrix4x3.h"
#include "matrix_products.h"
#include "model_tag.h"
#include "object_datum.h"
#include "object_tag_definitions.h"
#include "object_transforms.h"
#include "player_control_view.h"
#include "player_action.h"
#include "player_control_gamepad_input.h"
#include "player_control_action_builder.h"
#include "player_datum.h"
#include "real_math_types.h"
#include "scratch_pose.h"
#include "unit_record.h"
#include "render_model_tag.h"
#include <math.h>
#include <string.h>
#include "frame_rate.h"
#include "frame_rate_poses.h"
#include "player_powers.h"
#include "bent_time.h"

enum
{
	k_most_objects = 2048,
	k_pose_bytes = 4 << 20, /* 80,000 nodes */
	k_most_users = 4,
	k_most_steps = 3 /* a picture with more steps shows the world as it is */
};

/* an object's places, and where its nodes are in the bytes noted with them */
struct s_object_place
{
	short identifier;
	short bytes;
	long at;
	point3f position;
	point3f bounds_center;
	point3f world_bounding_sphere_center;
};
struct s_weapon_pose
{
	long weapon_index;
	long node_count;
	transform4x3f nodes[MAXIMUM_FIRST_PERSON_NODES];
};
/* the point that a player's camera is held at */
struct s_camera_point
{
	long unit_index; /* the unit or its vehicle, NONE: no camera */
	point3f position;
};

/* the world before the steps of a picture */
struct s_noted
{
	long time; /* the game's, NONE: nothing noted */
	long object_count;
	s_object_place objects[k_most_objects];
	byte nodes[k_pose_bytes];
	s_weapon_pose weapons[k_most_users][MAXIMUM_FIRST_PERSON_WEAPONS];
	s_camera_point camera_points[k_most_users];
};
/* One is from before the last step, and stays for all pictures until the next. The other is noted with every picture, since
   no one can say yet whether it brings a step. After one the two change places */
static s_noted g_notes[2];
static s_noted *g_before = &g_notes[0];
static s_noted *g_newest = &g_notes[1];
/* In bent time (include/bent_time.h) the world has a step only every few steps of the players. This is from before its last
   one, and its objects go the way from there evenly until its next */
static s_noted g_world;
static real g_world_part;
static bool g_is_noted;      /* for this picture */
static long g_drawn_at;      /* the game's time at the last picture */
static real g_drawn_part;    /* and the way it showed */

/* the game's own while the pose between stands in its record */
struct s_object_own
{
	bool between;
	bool unfinished; /* the game left some nodes out, for the drawing to finish */
	point3f position;
	point3f bounds_center;
	point3f world_bounding_sphere_center;
};
static s_object_own g_objects[k_most_objects];
static byte g_own[k_pose_bytes];
static byte g_between[k_pose_bytes];
struct s_weapon_own
{
	bool between;
	transform4x3f nodes[MAXIMUM_FIRST_PERSON_NODES];
};
static s_weapon_own g_weapons[k_most_users][MAXIMUM_FIRST_PERSON_WEAPONS];

/* the cameras of the last pictures, and the game's own of this one */
enum { k_most_views = 16 };
struct s_seen_view
{
	double at; /* port_picture_clock's */
	s_camera_observer_view view;
};
struct s_sway
{
	real yaw;
	real pitch;
	real roll;
};
struct s_camera_pose
{
	bool known;
	bool stood; /* it moves with the steps: it stood still in the pictures from the step before the last to that one */
	long type;  /* e_camera_view_type */
	long since_step; /* the pictures since the last step's */
	s_camera_observer_view own;
	s_camera_observer_view before;  /* the last picture's when the last step came */
	s_camera_observer_view at_step; /* and that step's picture's */
	vector3f way_back;              /* of the player's own camera: from its place at the last step to the one before */
	vector3f shift;                 /* the same of the point it is held at */
	s_sway sway;                    /* how the player's own camera looks away from the controls */
	s_sway sway_at_step;
	s_sway sway_back;               /* from that at the last step to that at the one before */
	long seen;                      /* how many views there are */
	s_seen_view views[k_most_views]; /* the newest first */
};
static s_camera_pose g_cameras[k_most_users];

static inline s_object_header_datum *object_header(long slot)
{
	return (s_object_header_datum *)g_object_headers->data + slot;
}

static inline transform4x3f *object_nodes(s_object_common_datum *object)
{
	return (transform4x3f *)((byte *)object + object->node_matrices_offset);
}

static inline real dot(vector3f const &a, vector3f const &b)
{
	return a.i * b.i + a.j * b.j + a.k * b.k;
}

/* PART is how far the way from BEFORE to OWN has been gone, 0 to 1 */
static inline void point_between(point3f const &before, point3f const &own, real part, point3f *out)
{
	real const left = 1.0f - part;
	out->x = before.x * left + own.x * part;
	out->y = before.y * left + own.y * part;
	out->z = before.z * left + own.z * part;
}

/* the direction between two; false where they are a quarter turn apart or more */
static bool direction_between(vector3f const &before, vector3f const &own, real part, vector3f *out)
{
	if (!(dot(before, own) > 0.0f))
		return false;
	real const left = 1.0f - part;
	vector3f const sum = { before.i * left + own.i * part, before.j * left + own.j * part, before.k * left + own.k * part };
	real const scale = 1.0f / (real)sqrt(dot(sum, sum));
	out->i = sum.i * scale;
	out->j = sum.j * scale;
	out->k = sum.k * scale;
	return true;
}

/* OUT's part along AXIS taken away, and its length made 1 */
static void make_perpendicular(vector3f const &axis, vector3f *out)
{
	real const along = dot(axis, *out);
	out->i -= axis.i * along;
	out->j -= axis.j * along;
	out->k -= axis.k * along;
	real const scale = 1.0f / (real)sqrt(dot(*out, *out));
	out->i *= scale;
	out->j *= scale;
	out->k *= scale;
}

/* (left is not made from the other two: the weapon in the left hand is a mirror image) */
static bool node_between(transform4x3f const &before, transform4x3f const &own, real part, transform4x3f *out)
{
	transform4x3f node;
	if (!direction_between(before.forward, own.forward, part, &node.forward) ||
		!direction_between(before.left, own.left, part, &node.left) || !direction_between(before.up, own.up, part, &node.up))
		return false;
	make_perpendicular(node.forward, &node.up);
	make_perpendicular(node.forward, &node.left);
	make_perpendicular(node.up, &node.left);
	node.scale = before.scale * (1.0f - part) + own.scale * part;
	point_between(before.position, own.position, part, &node.position);
	*out = node;
	return true;
}

static void nodes_between(transform4x3f const *before, transform4x3f *nodes, real part, long count)
{
	for (long i = 0; i < count; i++)
		node_between(before[i], nodes[i], part, &nodes[i]);
}

static real distance_squared(point3f const &a, point3f const &b)
{
	real const x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return x * x + y * y + z * z;
}

/* ---- before the steps ---- */

static void note_objects(s_noted *noted)
{
	long used = 0;
	noted->object_count = g_object_headers->high_water_index < (long)k_most_objects ?
		g_object_headers->high_water_index : (long)k_most_objects;
	for (long slot = 0; slot < noted->object_count; slot++)
	{
		s_object_header_datum const *header = object_header(slot);
		s_object_place *place = &noted->objects[slot];
		place->identifier = 0;
		if (!header->identifier || !header->object)
			continue;
		s_object_common_datum *object = header->object;
		if (object->node_matrices_size <= 0 || used + object->node_matrices_size > (long)k_pose_bytes)
			continue;
		place->identifier = header->identifier;
		place->bytes = object->node_matrices_size;
		place->at = used;
		place->position = object->position;
		place->bounds_center = object->bounds_center;
		place->world_bounding_sphere_center = object->world_bounding_sphere_center;
		memcpy(noted->nodes + used, object_nodes(object), place->bytes);
		used += place->bytes;
	}
}

static void note_weapons(s_noted *noted)
{
	for (long user = 0; user < (long)k_most_users; user++)
		for (long hand = 0; hand < MAXIMUM_FIRST_PERSON_WEAPONS; hand++)
		{
			s_first_person_weapon const *weapon = &first_person_users[user].weapons[hand];
			s_weapon_pose *pose = &noted->weapons[user][hand];
			pose->weapon_index = weapon->weapon_index;
			pose->node_count = weapon->node_count;
			if (weapon->weapon_index != NONE && weapon->node_count > 0 && weapon->node_count <= MAXIMUM_FIRST_PERSON_NODES)
				memcpy(pose->nodes, weapon->nodes, weapon->node_count * sizeof(transform4x3f));
		}
}

static real const k_most_point_way_squared = 4.0f; /* a longer way in a step: it was put there */

static void note_camera_points(s_noted *noted)
{
	for (long user = 0; user < (long)k_most_users; user++)
	{
		s_player_control_camera camera;
		player_control_get_camera(user, &camera);
		noted->camera_points[user].unit_index = camera.unit_index;
		if (camera.unit_index != NONE)
			noted->camera_points[user].position = camera.position;
	}
}

void port_poses_note(void)
{
	long const now = g_game_time_globals->game_time;
	g_is_noted = port_frame_rate() > 30 && !game_mode_uses_network() && g_object_headers && g_first_person_users;
	/* in a pause, and after the world was put to another time, there is nothing to go between */
	if (!g_is_noted || game_time_is_paused() || now != g_drawn_at)
	{
		g_before->time = NONE;
		g_world.time = NONE;
	}
	if (!g_is_noted)
		return;
	note_objects(g_newest);
	note_weapons(g_newest);
	note_camera_points(g_newest);
	g_newest->time = now;
}

/* ---- around the drawing ---- */

/* a way no object goes in STEPS steps at its speed: it was put there */
static bool was_moved_away(transform4x3f const *before, s_object_common_datum const *object, long steps)
{
	real const step = g_game_time_globals->seconds_per_tick * (real)steps;
	real const most = 1.0f + 2.0f * step * (real)sqrt(dot(object->linear_velocity, object->linear_velocity));
	return distance_squared(before->position, object_nodes((s_object_common_datum *)object)->position) > most * most;
}

static bool is_unfinished(s_object_common_datum const *object)
{
	return (bool)((object->object_flags >> _object_has_deferred_nodes_bit) & 1);
}

/* The game leaves some nodes out of a step, those of a face for one, and finishes them once, when the object is
   first drawn (object_nodes_complete_for_rendering). The turns it stored are the step's, but it has put the
   nodes on the pose between. This puts them on the game's own, as that function does. (For a unit that speaks it
   finishes a copy, made anew at each drawing, and leaves the unit's own nodes as they are) */
static void finish_nodes(s_object_common_datum *object)
{
	s_object_definition const *definition =
		(s_object_definition const *)g_tag_instances[object->definition_index & k_tag_index_mask].bytes;
	s_model_tag_view const *model =
		(s_model_tag_view const *)g_tag_instances[definition->model_tag_index & k_tag_index_mask].bytes;
	s_render_model_tag_view const *render_model =
		(s_render_model_tag_view const *)g_tag_instances[model->render_model_index & k_tag_index_mask].bytes;
	rigid_transform_scaled const *turns = (rigid_transform_scaled const *)((byte const *)object + object->orientations_offset);
	transform4x3f *nodes = object_nodes(object);
	long const count = object->orientations_size / (long)sizeof(rigid_transform_scaled);
	for (long node = 1; node < count; node++)
		if (bit_vector_test(model->deferred_node_mask, node))
		{
			s_render_model_node const *own = TABLE_ENTRY(s_render_model_node, render_model->nodes, node);
			matrix4x3_from_orientation(&nodes[node], &turns[node]);
			matrix4x3_concatenate(&nodes[own->parent_node_index], &nodes[node], &nodes[node]);
		}
}

static void objects_begin(real part, long steps)
{
	long const count = g_object_headers->high_water_index < g_before->object_count ?
		g_object_headers->high_water_index : g_before->object_count;
	for (long slot = 0; slot < count; slot++)
	{
		s_object_header_datum const *header = object_header(slot);
		s_object_place const *before = &g_before->objects[slot];
		if (!before->identifier || header->identifier != before->identifier || !header->object)
			continue;
		s_object_common_datum *object = header->object;
		transform4x3f const *nodes = (transform4x3f const *)(g_before->nodes + before->at);
		s_object_place const *from = before;
		real way = part;
		if (g_world.time != NONE && bent_time_is_of_world((header->identifier << 16) | slot))
		{
			from = &g_world.objects[slot];
			if (slot >= g_world.object_count || from->identifier != before->identifier || from->bytes != before->bytes)
				continue;
			nodes = (transform4x3f const *)(g_world.nodes + from->at);
			way = g_world_part;
		}
		if (way >= 1.0f || object->node_matrices_size != before->bytes || !memcmp(nodes, object_nodes(object), before->bytes) ||
			was_moved_away(nodes, object, steps))
			continue;
		s_object_own *own = &g_objects[slot];
		memcpy(g_own + before->at, object_nodes(object), before->bytes);
		own->position = object->position;
		own->bounds_center = object->bounds_center;
		own->world_bounding_sphere_center = object->world_bounding_sphere_center;
		nodes_between(nodes, object_nodes(object), way, before->bytes / (long)sizeof(transform4x3f));
		point_between(from->position, own->position, way, &object->position);
		point_between(from->bounds_center, own->bounds_center, way, &object->bounds_center);
		point_between(from->world_bounding_sphere_center, own->world_bounding_sphere_center, way,
			&object->world_bounding_sphere_center);
		memcpy(g_between + before->at, object_nodes(object), before->bytes);
		own->unfinished = is_unfinished(object);
		own->between = true;
	}
}

static void objects_end(void)
{
	for (long slot = 0; slot < g_before->object_count; slot++)
	{
		s_object_own *own = &g_objects[slot];
		if (!own->between)
			continue;
		s_object_place const *before = &g_before->objects[slot];
		s_object_common_datum *object = object_header(slot)->object;
		bool const finished = own->unfinished && !is_unfinished(object) &&
			memcmp(object_nodes(object), g_between + before->at, before->bytes) != 0;
		memcpy(object_nodes(object), g_own + before->at, before->bytes);
		object->position = own->position;
		object->bounds_center = own->bounds_center;
		object->world_bounding_sphere_center = own->world_bounding_sphere_center;
		if (finished)
			finish_nodes(object);
		own->between = false;
	}
}

static void weapons_begin(real part)
{
	for (long user = 0; user < (long)k_most_users; user++)
		for (long hand = 0; hand < MAXIMUM_FIRST_PERSON_WEAPONS; hand++)
		{
			s_first_person_weapon *weapon = &first_person_users[user].weapons[hand];
			s_weapon_pose const *before = &g_before->weapons[user][hand];
			s_weapon_own *own = &g_weapons[user][hand];
			if (weapon->weapon_index == NONE || weapon->weapon_index != before->weapon_index ||
				weapon->node_count != before->node_count || weapon->node_count <= 0 ||
				weapon->node_count > MAXIMUM_FIRST_PERSON_NODES)
				continue;
			memcpy(own->nodes, weapon->nodes, weapon->node_count * sizeof(transform4x3f));
			nodes_between(before->nodes, weapon->nodes, part, weapon->node_count);
			own->between = true;
		}
}

static void weapons_end(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
		for (long hand = 0; hand < MAXIMUM_FIRST_PERSON_WEAPONS; hand++)
		{
			s_weapon_own *own = &g_weapons[user][hand];
			if (own->between)
				memcpy(first_person_users[user].weapons[hand].nodes, own->nodes,
					g_before->weapons[user][hand].node_count * sizeof(transform4x3f));
			own->between = false;
		}
}

/* The way back from the point that a player's camera is held at (the eyes, or the middle of a vehicle's mass) to where it
   stood before the last step. It is asked for with that step, while the objects still have the game's own places */
static void camera_shifts_find(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
	{
		s_camera_point const *before = &g_before->camera_points[user];
		vector3f *shift = &g_cameras[user].shift;
		s_player_control_camera now;
		shift->i = shift->j = shift->k = 0.0f;
		if (before->unit_index == NONE)
			continue;
		player_control_get_camera(user, &now);
		if (now.unit_index != before->unit_index ||
			distance_squared(before->position, now.position) > k_most_point_way_squared)
			continue;
		shift->i = before->position.x - now.position.x;
		shift->j = before->position.y - now.position.y;
		shift->k = before->position.z - now.position.z;
	}
}

/* The game finds the place of the camera behind a vehicle by the look's height, on a way it cuts into 1,024 parts
   (camera_track_find_pitch_time in unit_cameras.cpp). A slow look goes on by less than one part a picture, and then the
   vehicle hops before a world that turns evenly. This puts the camera where the look is, and not at the nearest part */
extern void camera_track_sample(s_unit_definition_camera const *camera, real time, point3f *position, vector3f *direction,
	bool alternate);
extern real camera_track_find_pitch_time(s_unit_definition_camera const *camera, real angle, bool alternate);
enum { _unit_alternate_camera_bit = 17 }; /* unit_cameras.cpp's */

static real camera_track_time(s_unit_definition_camera const *camera, real pitch, bool alternate)
{
	real lower = 0.0f;
	real upper = 1.0f;
	for (long i = 0; i < 20; i++)
	{
		real const middle = (lower + upper) * 0.5f;
		vector3f direction;
		camera_track_sample(camera, middle, NULL, &direction, alternate);
		if (pitch > (real)atan2(direction.k, sqrt(direction.i * direction.i + direction.j * direction.j)))
			lower = middle;
		else
			upper = middle;
	}
	return (lower + upper) * 0.5f;
}

static void camera_to_exact_place(long user, s_camera_observer_view *view)
{
	s_player_control_camera held;
	player_control_get_camera(user, &held);
	real const across = (real)sqrt(view->forward.i * view->forward.i + view->forward.j * view->forward.j);
	if (held.unit_index == NONE || !held.camera || across < 0.001f)
		return;
	s_unit_record const *unit = (s_unit_record const *)object_header(held.unit_index & 0xffff)->object;
	bool const alternate = (bool)((unit->state_flags >> _unit_alternate_camera_bit) & 1);
	real const pitch = (real)atan2(view->forward.k, across);
	vector3f direction;
	point3f nearest;
	point3f exact;
	camera_track_sample(held.camera, camera_track_find_pitch_time(held.camera, pitch, alternate), &nearest, &direction,
		alternate);
	camera_track_sample(held.camera, camera_track_time(held.camera, pitch, alternate), &exact, &direction, alternate);
	real const ahead = (exact.x - nearest.x) / across;
	real const right = (exact.y - nearest.y) / across;
	view->position.x += ahead * view->forward.i - right * view->forward.j;
	view->position.y += ahead * view->forward.j + right * view->forward.i;
	view->position.z += exact.z - nearest.z;
}

/* a cut to another place: more than one unit of the world (3 metres) in a picture, or a turn of some 25 degrees */
static bool is_a_cut(s_camera_observer_view const &before, s_camera_observer_view const &own)
{
	return distance_squared(before.position, own.position) > 1.0f || dot(before.forward, own.forward) < 0.9f ||
		dot(before.up, own.up) < 0.9f;
}

/* the view between two; the later one's directions where they are too far apart */
static void view_between(s_camera_observer_view const &before, s_camera_observer_view const &own, real part,
	s_camera_observer_view *out)
{
	s_camera_observer_view view = own;
	point_between(before.position, own.position, part, &view.position);
	direction_between(before.forward, own.forward, part, &view.forward);
	direction_between(before.up, own.up, part, &view.up);
	make_perpendicular(view.forward, &view.up);
	view.vertical_field_of_view = before.vertical_field_of_view * (1.0f - part) + own.vertical_field_of_view * part;
	*out = view;
}

/* the place a camera shows: where it is and looks */
static bool is_the_same_place(s_camera_observer_view const &a, s_camera_observer_view const &b)
{
	return !memcmp(&a.position, &b.position, sizeof(a.position)) && !memcmp(&a.forward, &b.forward, sizeof(a.forward));
}

static void view_keep(s_camera_pose *pose, s_camera_observer_view const &view, bool follows)
{
	if (!follows)
		pose->seen = 0;
	else
		memmove(&pose->views[1], &pose->views[0], sizeof(pose->views) - sizeof(pose->views[0]));
	pose->views[0].at = port_picture_clock();
	pose->views[0].view = view;
	if (pose->seen < (long)k_most_views)
		pose->seen++;
}

/* what the camera saw at a time gone by; the oldest view it still has where that is later */
static void view_at(s_camera_pose const *pose, double at, s_camera_observer_view *view)
{
	double const near_enough = 0.0005;
	for (long i = 0; i < pose->seen; i++)
	{
		s_seen_view const *seen = &pose->views[i];
		if (seen->at > at + near_enough && i + 1 < pose->seen)
			continue;
		if (i == 0 || seen->at >= at - near_enough)
			*view = seen->view;
		else
			view_between(seen->view, seen[-1].view, (real)((at - seen->at) / (seen[-1].at - seen->at)), view);
		return;
	}
}

/* how long the world shown is behind the world's own */
static double seconds_behind(void)
{
	real const left = 1.0f - port_picture_share() * g_game_time_globals->scale;
	return left > 0.0f ? left * g_game_time_globals->seconds_per_tick / g_game_time_globals->scale : 0.0;
}

/* A camera that is not the player's own is shown as it was when the world shown was the world's. Most move with every
   picture: that is a view of a picture gone by. Some move with the steps, and stood still in the pictures between: theirs is
   between, as an object's is */
static void camera_before(s_camera_pose const *pose, real part, s_camera_observer_view *view)
{
	if (pose->stood && is_the_same_place(pose->at_step, pose->own))
	{
		if (part < 1.0f)
			view_between(pose->before, pose->own, part, view);
	}
	else
		view_at(pose, port_picture_clock() - seconds_behind(), view);
}

/* with a step: what the pictures until the next one go by */
static void camera_step(s_camera_pose *pose, s_camera_observer_view const &last, s_camera_observer_view const &own,
	bool follows)
{
	bool const is_near = follows && distance_squared(last.position, own.position) <= 1.0f;
	/* The player's camera looks where the controls turned it with each picture. Its place goes with the world's steps, and by
	   a little with the look too: the eyes are not where the head turns. So the way of the step alone is taken back */
	pose->way_back.i = is_near ? last.position.x - own.position.x : 0.0f;
	pose->way_back.j = is_near ? last.position.y - own.position.y : 0.0f;
	pose->way_back.k = is_near ? last.position.z - own.position.z : 0.0f;
	pose->stood = follows && pose->since_step > 0 && is_the_same_place(last, pose->at_step);
	pose->since_step = 0;
	pose->before = last;
	pose->at_step = own;
}

static void move_back(vector3f const &way, real part, s_camera_observer_view *view)
{
	view->position.x += way.i * (1.0f - part);
	view->position.y += way.j * (1.0f - part);
	view->position.z += way.k * (1.0f - part);
}

/* ---- the sway ---- */

/* A hit, a tremor and the steps of a walk turn the player's camera away from where the controls look. The game moves that
   with the world's steps, while the controls turn the view with every picture: so the sway alone is shown between. A tremor
   has a chance part too, new with every picture. It is taken with the steps alone, 30 times a second as on the console */
static real const k_most_sway = 0.05f;          /* radians in a step; a longer way was no sway */
static real const k_most_sway_height = 0.99f;   /* a view straight up or down has no heading */

static real turn_between(real from, real to)
{
	real const turn = to - from;
	return turn > 3.1415927f ? turn - 6.2831853f : turn < -3.1415927f ? turn + 6.2831853f : turn;
}

/* the up and the left of a view that does not roll */
static void level_axes(vector3f const &forward, vector3f *up, vector3f *left)
{
	real const across = (real)sqrt(forward.i * forward.i + forward.j * forward.j);
	left->i = -forward.j / across;
	left->j = forward.i / across;
	left->k = 0.0f;
	up->i = -left->j * forward.k;
	up->j = left->i * forward.k;
	up->k = across;
}

static void sway_find(long user, s_camera_observer_view const &own, s_sway *sway)
{
	s_player_control_action_state const *controls =
		(s_player_control_action_state const *)&g_player_control_globals->entries[user];
	vector3f up, left;
	sway->yaw = sway->pitch = sway->roll = 0.0f;
	if ((real)fabs(own.forward.k) > k_most_sway_height)
		return;
	level_axes(own.forward, &up, &left);
	sway->yaw = turn_between(controls->facing.yaw, (real)atan2(own.forward.j, own.forward.i));
	sway->pitch = (real)asin(own.forward.k) - controls->facing.pitch;
	sway->roll = (real)atan2(dot(own.up, left), dot(own.up, up));
}

/* the way from one sway to another; none where it is too long for one */
static s_sway sway_between(s_sway const &from, s_sway const &to)
{
	s_sway way = { turn_between(from.yaw, to.yaw), to.pitch - from.pitch, turn_between(from.roll, to.roll) };
	if ((real)fabs(way.yaw) > k_most_sway || (real)fabs(way.pitch) > k_most_sway || (real)fabs(way.roll) > k_most_sway)
		way.yaw = way.pitch = way.roll = 0.0f;
	return way;
}

static void sway_step(s_camera_pose *pose, bool follows)
{
	s_sway const before = follows ? pose->sway_at_step : pose->sway;
	pose->sway_at_step = pose->sway;
	pose->sway_back = sway_between(pose->sway, before);
}

static void sway_shown(s_camera_pose const *pose, real part, s_camera_observer_view *view)
{
	vector3f up, left;
	s_sway way = sway_between(pose->sway, pose->sway_at_step);
	way.yaw += pose->sway_back.yaw * (1.0f - part);
	way.pitch += pose->sway_back.pitch * (1.0f - part);
	way.roll += pose->sway_back.roll * (1.0f - part);
	if ((way.yaw == 0.0f && way.pitch == 0.0f && way.roll == 0.0f) || (real)fabs(view->forward.k) > k_most_sway_height)
		return;
	level_axes(view->forward, &up, &left);
	real const roll = (real)atan2(dot(view->up, left), dot(view->up, up)) + way.roll;
	real const yaw = (real)atan2(view->forward.j, view->forward.i) + way.yaw;
	real const pitch = (real)asin(view->forward.k) + way.pitch;
	view->forward.i = (real)(cos(yaw) * cos(pitch));
	view->forward.j = (real)(sin(yaw) * cos(pitch));
	view->forward.k = (real)sin(pitch);
	level_axes(view->forward, &up, &left);
	real const along = (real)cos(roll), across = (real)sin(roll);
	view->up.i = up.i * along + left.i * across;
	view->up.j = up.j * along + left.j * across;
	view->up.k = up.k * along + left.k * across;
}

static void cameras_begin(real part, bool stepped)
{
	for (long user = 0; user < (long)k_most_users; user++)
	{
		s_camera_pose *pose = &g_cameras[user];
		s_camera_observer_view *view = &g_camera_observer_cameras[user].view;
		long const type = camera_get_view_type(user);
		s_camera_observer_view const last = pose->own;
		/* (the player can turn as far in a picture as a cut does) */
		vector3f watched; /* the way back of what the camera of a power follows, however fast that goes */
		bool const watches = player_powers_watch_shift(user, &watched);
		bool const follows = pose->known && pose->type == type &&
			(type == _camera_view_first_person || watches || !is_a_cut(last, *view));
		pose->own = *view;
		view_keep(pose, pose->own, follows);
		pose->since_step++;
		sway_find(user, pose->own, &pose->sway);
		if (stepped || !follows)
		{
			camera_step(pose, last, pose->own, follows);
			sway_step(pose, follows);
		}
		if (type == _camera_view_first_person)
		{
			move_back(pose->way_back, part, view);
			sway_shown(pose, part, view);
		}
		else if (type == _camera_view_following)
		{
			/* it stands around the point it is held at, on the side the look gives */
			move_back(pose->shift, part, view);
			camera_to_exact_place(user, view);
			sway_shown(pose, part, view);
		}
		else if (watches)
			move_back(watched, g_world.time != NONE ? g_world_part : part, view);
		else if (follows)
			camera_before(pose, part, view);
		pose->type = type;
		pose->known = true;
	}
}

static void cameras_end(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
		if (g_cameras[user].known)
			g_camera_observer_cameras[user].view = g_cameras[user].own;
}

/* How much of the way from the noted world to the game's own this picture shows, 1: all. The picture that comes with a step
   shows one picture's part of it. After STEPS steps at once the way is as many times as long */
static real part_of_way(long steps, bool stepped)
{
	real const share = port_picture_share() * g_game_time_globals->scale;
	real part = g_game_time_globals->leftover_ticks + share;
	if (g_before->time == NONE || steps < 1 || steps > (long)k_most_steps || part >= 0.999f)
		return 1.0f;
	part = ((real)(steps - 1) + part) / (real)steps;
	return !stepped && part < g_drawn_part ? 1.0f : part; /* (never back) */
}

void port_poses_begin(void)
{
	if (!g_is_noted)
		return;
	long const now = g_game_time_globals->game_time;
	bool const stepped = now != g_newest->time;
	if (stepped)
	{
		s_noted *const noted = g_newest;
		g_newest = g_before;
		g_before = noted;
		camera_shifts_find();
	}
	long const steps = now - g_before->time;
	real const part = part_of_way(steps, stepped);
	/* the world's own way, while it is slower than the players */
	if (bent_time_world_rate() >= 1.0f)
		g_world.time = NONE;
	else if (stepped && g_before->time != NONE && bent_time_ticks_since_world() < steps)
		g_world = *g_before;
	g_world_part = bent_time_world_part(part);
	if (g_before->time != NONE && (part < 1.0f || g_world.time != NONE))
		objects_begin(part, steps);
	if (part < 1.0f)
		weapons_begin(part);
	cameras_begin(part, stepped);
	port_fades_begin(stepped);
	g_drawn_at = now;
	g_drawn_part = part;
}

real port_poses_part(void)
{
	return g_is_noted ? g_drawn_part : 1.0f;
}

void port_poses_end(void)
{
	if (!g_is_noted)
		return;
	cameras_end();
	weapons_end();
	objects_end();
	port_fades_end();
	g_is_noted = false; /* (a picture without a turn of the world notes nothing) */
}
