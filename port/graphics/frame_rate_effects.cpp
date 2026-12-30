/* What the console's game moves by one step a picture, with 60 or 120 pictures a second
   (HALO2_PORT_FRAME_RATE, frame_rate.cpp).

   Cloth, chains and the wind of a level take one step a picture whatever time has gone by. With
   more they step only with the world, 30 times a second, and get the time of all pictures since.
   Particles, trails, sounds and the camera's shake go by the time of each picture.

   Without the setting this does what game_loop_frame_update in src/game_loop.cpp does.

   This file uses the game's build flags. port/link/doubled_known.tsv selects this definition. */

#include "render_device_settings.h"
#include "base_definitions.h"
#include "globals.h"
#include "camera_lifecycle.h"
#include "camera_observer_motion.h"
#include "contrail_points.h"
#include "decal_records.h"
#include "effect_instances.h"
#include "game_loop.h"
#include "game_subsystem_callbacks.h"
#include "game_time.h"
#include "level_wind.h"
#include "object_drawing_state.h"
#include "object_render_cache.h"
#include "object_widgets.h"
#include "render_device.h"
#include "render_frame_views.h"
#include "render_lights_shadows_sky.h"
#include "scenario_value_interpolation.h"
#include "sound_frame_sources.h"
#include <string.h>
#include "frame_rate.h"
#include "frame_rate_poses.h"
#include "bent_time.h"

extern real g_game_loop_frame_seconds;

static long g_effects_at; /* the game's time at the last step of these */
static real g_effects_seconds; /* the time gone by since */

/* the time for what steps once a picture, or 0 where this picture has none */
static real step_seconds(real seconds)
{
	if (port_frame_rate() <= 30)
		return seconds;
	long const now = g_game_time_globals->game_time;
	g_effects_seconds += seconds;
	if (now == g_effects_at)
		return 0.0f;
	real const all = g_effects_seconds;
	g_effects_at = now;
	g_effects_seconds = 0.0f;
	return all;
}

void game_loop_frame_update(real seconds)
{
	real const world_seconds = seconds * bent_time_world_rate();
	if (seconds > 0.0f)
	{
		bent_time_read_buttons();
		real const step = step_seconds(world_seconds);
		contrails_advance_frame(world_seconds);
		decals_frame_update();
		if (step > 0.0f)
			object_widgets_update_frame(*(long const *)&step); /* the widgets take the bits of a real in a long */
		game_looping_sounds_update(seconds);
		if (step > 0.0f)
			level_wind_update();
		interpolators_update(seconds);
		if (memcmp(&g_runtime_device_configuration, &g_device_setup_storage.settings,
			sizeof(g_device_setup_storage.settings)) != 0)
		{
			frame_buffers_release();
			render_device_configure(&g_device_setup_storage.settings);
			frame_buffers_create();
		}
		g_game_loop_frame_seconds = seconds;
		camera_tumbling_axes_update(seconds);
	}
	effects_advance_frame(world_seconds);
	g_render_time += seconds;
}

/* ---- around the drawing ---- */

/* Lights and shadows fade by a step a drawing. The picture's brightness, the light on an object and the wind of the fog
   follow by a share, and electric arcs that belong to no object go on by a thirtieth of a second. A picture between two
   steps of the world gives back what its drawing moved, so that all go on with the steps alone. The records are those of
   render_lights_shadows_sky.cpp, render_frame_views.cpp, view_projection_and_weather.cpp and liquid_draw.cpp */
enum { k_views = 4, k_fades = 32, k_object_lights = 256, k_fog_states = 5 };
struct s_fade_list_entry
{
	byte input[0x14];
	real strength_delta;
	real current_strength;
	dword last_seen;
	dword created;
};
struct s_fade_list
{
	s_fade_list_entry entries[k_fades];
	long count;
};
extern s_fade_list g_light_view_fade_table[k_views];
extern s_fade_list g_shadow_view_fade_table[k_views];
extern s_render_frame_view g_render_game_frame_views[k_views + 1];

struct s_brightness
{
	real range[k_exposure_range_count][k_exposure_measure_count];
	dword frame_count;
};
static s_fade_list g_lights_kept[k_views];
static s_fade_list g_shadows_kept[k_views];
static s_brightness g_brightness_kept[k_views];
static bool g_kept;

struct s_object_light
{
	long object_index; /* NONE: no light to give back */
	s_light_sample light;
};
static s_object_light g_object_lights_kept[k_object_lights];

struct s_liquid_arc_noise
{
	byte bytes[0x50];
};
extern s_liquid_arc_noise g_liquid_shared_noise;
static s_liquid_arc_noise g_arcs_kept;

struct s_layered_fog_state
{
	byte before_direction[0x68];
	point2f direction;
	point2f target_direction;
	real speed;
	real after_speed[3];
};
CHECK_SIZE(s_layered_fog_state, 0x88);
extern s_layered_fog_state g_layered_fog_view_states[k_fog_states];
struct s_fog_wind
{
	point2f direction;
	real speed;
};
static s_fog_wind g_fog_kept[k_fog_states];

static void object_lights_keep(void)
{
	for (long i = 0; i < (long)k_object_lights; i++)
	{
		s_object_drawing_state const *state = OBJECT_RENDER_STATE_AT(i);
		bool const has_light = state->identifier && state->has_light && state->has_lighting;
		g_object_lights_kept[i].object_index = has_light ? state->object_index : NONE;
		if (has_light)
			g_object_lights_kept[i].light = state->light;
	}
}

static void object_lights_give_back(void)
{
	for (long i = 0; i < (long)k_object_lights; i++)
	{
		s_object_light const *kept = &g_object_lights_kept[i];
		s_object_drawing_state *state = OBJECT_RENDER_STATE_AT(i);
		/* (an object that comes into view takes the whole light at once, and keeps it) */
		if (kept->object_index != NONE && state->identifier && state->object_index == kept->object_index &&
			memcmp(&state->light, &state->target_light, sizeof(state->light)) != 0)
			state->light = kept->light;
	}
}

void port_fades_begin(bool stepped)
{
	/* (nothing steps in a pause, and there they go on with the pictures) */
	g_kept = !stepped && !game_time_is_paused();
	if (!g_kept)
		return;
	memcpy(g_lights_kept, g_light_view_fade_table, sizeof(g_lights_kept));
	memcpy(g_shadows_kept, g_shadow_view_fade_table, sizeof(g_shadows_kept));
	for (long view = 0; view < (long)k_views; view++)
	{
		memcpy(g_brightness_kept[view].range, g_render_game_frame_views[view].histogram_range,
			sizeof(g_brightness_kept[view].range));
		g_brightness_kept[view].frame_count = g_render_game_frame_views[view].frame_count;
	}
	object_lights_keep();
	g_arcs_kept = g_liquid_shared_noise;
	for (long view = 0; view < (long)k_fog_states; view++)
	{
		g_fog_kept[view].direction = g_layered_fog_view_states[view].direction;
		g_fog_kept[view].speed = g_layered_fog_view_states[view].speed;
	}
}

void port_fades_end(void)
{
	if (!g_kept)
		return;
	g_kept = false;
	memcpy(g_light_view_fade_table, g_lights_kept, sizeof(g_lights_kept));
	memcpy(g_shadow_view_fade_table, g_shadows_kept, sizeof(g_shadows_kept));
	for (long view = 0; view < (long)k_views; view++)
	{
		memcpy(g_render_game_frame_views[view].histogram_range, g_brightness_kept[view].range,
			sizeof(g_brightness_kept[view].range));
		g_render_game_frame_views[view].frame_count = g_brightness_kept[view].frame_count;
	}
	object_lights_give_back();
	g_liquid_shared_noise = g_arcs_kept;
	for (long view = 0; view < (long)k_fog_states; view++)
	{
		g_layered_fog_view_states[view].direction = g_fog_kept[view].direction;
		g_layered_fog_view_states[view].speed = g_fog_kept[view].speed;
	}
}
