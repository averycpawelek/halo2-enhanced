/* Changes to the loaded map's tags, made in memory once a map's tags have arrived: longer draw distances
   (HALO2_PORT_DRAW_DISTANCE), and lights for gunfire, plasma in flight and Cairo's turning lamps (HALO2_PORT_MUZZLE_LIGHT).
   The map files are not changed, and without the two settings nothing is, but for the bolts' lights' tags.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include <xtl.h>
#include <string.h>
#include "globals.h"
#include "map_tags_and_load_progress.h"
#include "cache_file_slots.h"
#include "cache_file_record.h"
#include "cache_file_reads.h"
#include "files.h"
#include "async.h"
#include "async_file_tasks.h"
#include "level_weapons.h"
#include "cheats.h"
#include "weapon_definition.h"
#include "render_model_tag.h"

/* The host's text does not reach the game, so it has numbers only */
extern "C" int __cdecl port_muzzle_light_wanted(void);
extern "C" int __cdecl port_draw_distance_wanted(void);
extern "C" void __cdecl port_tag_note(char const *what, char const *name);

namespace
{
byte *tag_bytes(long index, dword group)
{
	if (index < 0 || index >= cache_file_globals.tags->instance_count || g_tag_instances[index].group_tag != group)
		return NULL;
	return (byte *)g_tag_instances[index].bytes;
}

template <typename T> T &at(byte *base, long offset)
{
	return *(T *)(base + offset);
}

/* the tags' names from the map file, one after another; NULL without them */
enum { k_most_names = 0xa0000 };
char g_tag_names[k_most_names];
char *tag_names_read(dword *size)
{
	enum { k_names_at = 0x2c4, k_names_size = 0x2c8 };
	char path[128];
	dword header[(k_names_size + 4) / 4];
	DWORD got = 0;
	char *names = NULL;
	long const length = strlen(cache_file_globals.header.name);
	if (length >= 64)
		return NULL;
	memcpy(path, "d:\\maps\\", 8);
	memcpy(path + 8, cache_file_globals.header.name, length);
	memcpy(path + 8 + length, ".map", 5);
	HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return NULL;
	if (ReadFile(file, header, sizeof(header), &got, NULL) && got == sizeof(header))
	{
		*size = header[k_names_size / 4];
		if (*size && *size <= k_most_names &&
			SetFilePointer(file, header[k_names_at / 4], NULL, FILE_BEGIN) == header[k_names_at / 4] &&
			ReadFile(file, g_tag_names, *size, &got, NULL) && got == *size && !g_tag_names[*size - 1])
			names = g_tag_names;
	}
	CloseHandle(file);
	return names;
}

/* Plasma in flight lights what it passes. The game gives a light to a plasma pistol's charged
   shot and to a grenade alone, so each other bolt gets one more attachment: a light made here after one of the map's own.
   The tags are known by their names, which the map file has and the loaded map does not. The new lights' tags stand after
   the map's in a longer copy of the table. They stand there with the setting off too, for a checkpoint may name them. */
struct s_bolt_light
{
	char const *name;             /* the end of the projectile's */
	real reach, colour[3];
};
s_bolt_light const g_bolt_lights[] =
{
	{ "\\plasma_rifle_bolt", 0.9f, { 0.25f, 0.62f, 1.0f } },
	{ "\\plasma_pistol_bolt", 0.8f, { 0.25f, 1.0f, 0.35f } },
	{ "\\brute_plasma_rifle_bolt", 0.9f, { 1.0f, 0.32f, 0.26f } },
	{ "\\plasma_cannon_bolt", 1.3f, { 0.25f, 0.85f, 1.0f } },
	{ "\\ghost_bolt", 1.0f, { 0.42f, 0.62f, 1.0f } },
	{ "\\banshee_bolt", 1.0f, { 0.42f, 0.62f, 1.0f } },
	{ "\\wraith_minigun_bolt", 1.0f, { 0.42f, 0.62f, 1.0f } },
	{ "\\plasma_turret_bolt", 1.2f, { 1.0f, 0.4f, 0.88f } },
	{ "\\phantom_turret", 1.2f, { 1.0f, 0.4f, 0.88f } },
	{ "\\flak_bolt", 1.3f, { 0.4f, 0.98f, 0.5f } },
};
enum { k_bolt_lights = sizeof(g_bolt_lights) / sizeof(g_bolt_lights[0]), k_light_tag_size = 228, k_most_tags = 0x4000,
	k_most_bolt_attachments = 8, k_attachments = 0x94, k_attachment_size = 0x18,
	/* no shadow map, no shadow of the bolt itself, never inside a wall, and not one of the three lights at a time */
	k_bolt_light_flags = 0x8 | 0x1000 | 0x8000 | 0x100000 };
s_tag_instance g_longer_tags[k_most_tags];
byte g_bolt_light_tags[k_bolt_lights][k_light_tag_size];
byte g_bolt_attachments[k_bolt_lights][k_most_bolt_attachments * k_attachment_size];

/* A gravity hammer for the player. The map's own is a weapon of the Brutes: the player's body has no animations for its
   class, and it has none for the hands. This copy has the hammer's model, and the sword's animations and way of striking.
   Its tags stand after the bolts' lights whether it is wanted or not, for a checkpoint may name them. */
enum { k_hammer_model, k_hammer_weapon, k_hammer_tags, k_weapon_tag_size = 0x334, k_render_model_tag_size = 0x84,
	k_render_model_nodes = 0x48, k_player_characters = 2 };
long g_hammer_tag = NONE;
long g_hammer_blast_effect = NONE;
long g_hammer_blast_damage = NONE;
byte g_hammer_weapon[k_weapon_tag_size];
byte g_hammer_model[k_render_model_tag_size];
s_render_model_node g_hammer_nodes[2];
s_weapon_player_animation g_hammer_animations[k_player_characters];
/* how the hammer lies in the hand that holds the sword: smaller, its shaft (the third row) near the way of the blades and
   raised a little to leave the aim free, and gripped below the middle. A scale, three axes and a place */
static real const g_hammer_grip[] = { 0.7f, 0.423f, 0.0f, -0.906f, 0.0f, 1.0f, 0.0f, 0.906f, 0.0f, 0.423f, -0.154f, 0.0f, -0.072f };
CHECK_SIZE(g_hammer_grip, sizeof(transform4x3f));

/* the tag of this group whose name is NAME, NONE without it */
long tag_named(char const *names, dword size, dword group, char const *wanted)
{
	char const *name = names;
	for (long i = 0; i < cache_file_globals.tags->instance_count && name < names + size; i++, name += strlen(name) + 1)
		if (g_tag_instances[i].group_tag == group && !strcmp(name, wanted))
			return i;
	return NONE;
}

void hammer_apply(long count)
{
	g_hammer_tag = g_hammer_blast_effect = g_hammer_blast_damage = NONE;
	dword size = 0;
	char const *names = tag_names_read(&size);
	if (!names)
		return;
	long const hammer = tag_named(names, size, 'weap', "objects\\weapons\\melee\\gravity_hammer\\gravity_hammer");
	long const sword = tag_named(names, size, 'weap', "objects\\weapons\\melee\\energy_blade\\energy_blade");
	long const model = tag_named(names, size, 'mode', "objects\\weapons\\melee\\gravity_hammer\\gravity_hammer");
	long const blow = tag_named(names, size, 'jpt!', "objects\\characters\\brute\\damage_effects\\tartarus_hammer_melee");
	if (hammer == NONE || sword == NONE || model == NONE || blow == NONE)
		return;

	/* the model, whose one node takes the name of the sword's, so that the hands carry it */
	byte const *const map_model = (byte const *)g_tag_instances[model].bytes;
	s_weapon_definition const *const blade = (s_weapon_definition const *)g_tag_instances[sword].bytes;
	if (at<long>((byte *)map_model, k_render_model_nodes) != 1 || blade->player_animation_count != k_player_characters)
		return;
	long held = NONE;
	for (long k = 0; k < k_player_characters; k++)
		if (blade->player_animations[k].render_model_index != NONE)
			held = blade->player_animations[k].render_model_index;
	if (held == NONE)
		return;
	memcpy(g_hammer_model, map_model, k_render_model_tag_size);
	memcpy(&g_hammer_nodes[0], at<byte *>(g_hammer_model, k_render_model_nodes + 4), sizeof(s_render_model_node));
	g_hammer_nodes[0].name = at<s_render_model_node *>((byte *)g_tag_instances[held & 0xffff].bytes, k_render_model_nodes + 4)->name;
	*(long *)g_hammer_nodes[0].unknown5c = k_node_offset_mark;
	memcpy(&g_hammer_nodes[1].inverse, g_hammer_grip, sizeof(g_hammer_grip));
	at<byte *>(g_hammer_model, k_render_model_nodes + 4) = (byte *)g_hammer_nodes;

	s_weapon_definition *const weapon = (s_weapon_definition *)g_hammer_weapon;
	memcpy(g_hammer_weapon, g_tag_instances[hammer].bytes, k_weapon_tag_size);
	weapon->melee = blade->melee;
	for (long k = 0; k < k_melee_entry_count; k++)
		if (at<long>((byte *)&weapon->melee.entries[k].damage, 4) != NONE)
			at<long>((byte *)&weapon->melee.entries[k].damage, 4) = g_tag_instances[blow].datum_index;
	/* how far it reaches for a target */
	memcpy(weapon->unknown208, blade->unknown208, 0x10);
	weapon->animation_weapon_class = blade->animation_weapon_class;
	weapon->animation_weapon_type = blade->animation_weapon_type;
	weapon->hud_layout_index = blade->hud_layout_index;
	memcpy(g_hammer_weapon + 0x308, (byte const *)blade + 0x308, 0xc);

	long const first = count + k_bolt_lights;
	for (long k = 0; k < k_hammer_tags; k++)
	{
		s_tag_instance *tag = &g_longer_tags[first + k];
		*tag = g_tag_instances[k == k_hammer_model ? model : hammer];
		tag->datum_index = g_tag_instances[0].datum_index + (first + k) * 0x10001;
	}
	g_longer_tags[first + k_hammer_model].bytes = g_hammer_model;
	g_longer_tags[first + k_hammer_weapon].bytes = g_hammer_weapon;
	for (long k = 0; k < k_player_characters; k++)
	{
		g_hammer_animations[k] = blade->player_animations[k];
		if (g_hammer_animations[k].render_model_index != NONE)
			g_hammer_animations[k].render_model_index = g_longer_tags[first + k_hammer_model].datum_index;
	}
	weapon->player_animation_count = k_player_characters;
	weapon->player_animations = g_hammer_animations;
	g_hammer_tag = g_longer_tags[first + k_hammer_weapon].datum_index;
	/* the blast of Tartarus's own, which the animations of his body start */
	long const effect = tag_named(names, size, 'effe', "effects\\objects\\characters\\brute\\tartarus_hammer_impact");
	long const blast = tag_named(names, size, 'jpt!', "objects\\characters\\brute\\damage_effects\\tartarus_hammer_explosion");
	if (effect != NONE && blast != NONE)
	{
		g_hammer_blast_effect = g_tag_instances[effect].datum_index;
		g_hammer_blast_damage = g_tag_instances[blast].datum_index;
	}
	port_tag_note("a gravity hammer for the player in", cache_file_globals.header.name);
}

void bolt_lights_apply()
{
	if (!cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags ||
		g_tag_instances != (s_tag_instance *)cache_file_globals.tags->instances)
		return;
	long const count = cache_file_globals.tags->instance_count;
	if (count + k_bolt_lights + k_hammer_tags > k_most_tags)
		return;
	/* a light of the map's that shines all round, for all that is not set below */
	byte *like = NULL;
	for (long i = 0; i < count && !like; i++)
	{
		byte *light = tag_bytes(i, 'ligh');
		if (light && at<short>(light, 4) == 0 && at<long>(light, 0x7c) == NONE)
			like = light;
	}
	if (!like)
		return;
	memcpy(g_longer_tags, g_tag_instances, count * sizeof(s_tag_instance));
	for (long n = 0; n < k_bolt_lights; n++)
	{
		byte *light = g_bolt_light_tags[n];
		memcpy(light, like, k_light_tag_size);
		at<dword>(light, 0) = k_bolt_light_flags;
		at<real>(light, 8) = at<real>(light, 0xc) = 1.0f;
		at<real>(light, 0x18) = at<real>(light, 0x1c) = g_bolt_lights[n].reach;
		for (long k = 0; k < 3; k++)
			at<real>(light, 0x40 + 4 * k) = at<real>(light, 0x4c + 4 * k) = at<real>(light, 0x58 + 4 * k) =
				at<real>(light, 0x64 + 4 * k) = g_bolt_lights[n].colour[k];
		at<real>(light, 0x70) = at<real>(light, 0x74) = 1.4f;
		for (long k = 0; k < 3; k++)
			at<short>(light, 0xb8 + 2 * k) = 1;
		s_tag_instance *tag = &g_longer_tags[count + n];
		tag->group_tag = 'ligh';
		tag->datum_index = g_tag_instances[0].datum_index + (count + n) * 0x10001;
		tag->bytes = light;
	}
	g_tag_instances = g_longer_tags;
	hammer_apply(count);
	if (!port_muzzle_light_wanted())
		return;
	dword size = 0;
	char *names = tag_names_read(&size);
	if (!names)
	{
		port_tag_note("no names of tags in", cache_file_globals.header.name);
		return;
	}
	char const *name = names;
	for (long i = 0; i < count && name < names + size; i++, name += strlen(name) + 1)
	{
		byte *projectile = tag_bytes(i, 'proj');
		if (!projectile)
			continue;
		for (long n = 0; n < k_bolt_lights; n++)
		{
			long const length = strlen(name), part = strlen(g_bolt_lights[n].name), had = at<long>(projectile, k_attachments);
			if (length < part || strcmp(name + length - part, g_bolt_lights[n].name) || had < 0 || had >= k_most_bolt_attachments)
				continue;
			byte *entries = g_bolt_attachments[n];
			memcpy(entries, at<byte *>(projectile, k_attachments + 4), had * k_attachment_size);
			memset(entries + had * k_attachment_size, 0, k_attachment_size);
			at<dword>(entries + had * k_attachment_size, 0) = 'ligh';
			at<long>(entries + had * k_attachment_size, 4) = g_longer_tags[count + n].datum_index;
			at<byte *>(projectile, k_attachments + 4) = entries;
			at<long>(projectile, k_attachments) = had + 1;
			port_tag_note("a bolt lights its way in", cache_file_globals.header.name);
			break;
		}
	}
}

/* The map's own lights, changed. Gunfire, grenades and explosions: their lights are picked by their tags' names, and each
   reaches further by the factor of its sort, has its own colour as the second one too, which shines on metal, and begins
   to fade further from the camera. The red lamps that turn on the walls of Cairo Station, a beam that lights little and
   casts no shadow: it reaches further and casts one, but for the lamp's own (stencil_shadows.cpp) */
enum { k_turning_lamp_flags = 0x22020a, k_flash_fade = 1 };
static real const k_flash_reach = 1.75f, k_blast_reach = 1.5f;

/* how much further the light of this name reaches, 0 for one that stays */
real reach_factor(char const *name)
{
	long const length = strlen(name);
	/* the lights of cutscenes and of the levels themselves are as their makers set them */
	if (strstr(name, "cinematics\\") || strstr(name, "scenarios\\"))
		return 0.0f;
	if (strstr(name, "muzzle") || strstr(name, "charged_bolt") || strstr(name, "overcharge") ||
		(length > 5 && !strcmp(name + length - 5, "_fire")) || (length > 7 && !strcmp(name + length - 7, "\\firing")))
		return k_flash_reach;
	if (strstr(name, "explosion") || strstr(name, "\\grenade\\"))
		return k_blast_reach;
	return 0.0f;
}

bool near_to(byte const *value, real wanted)
{
	real const off = *(real const *)value - wanted;
	return off < 0.002f && off > -0.002f;
}

char g_lit_map[32];

void map_lights_apply()
{
	static long wanted = NONE;
	if (wanted == NONE)
		wanted = port_muzzle_light_wanted();
	if (!wanted || !cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
		return;
	static dword done_tags;
	static long done_count;
	if (done_tags == (dword)(long)g_tag_instances[0].bytes && done_count == cache_file_globals.tags->instance_count &&
		!strncmp(g_lit_map, cache_file_globals.header.name, sizeof(g_lit_map)))
		return;
	done_tags = (dword)(long)g_tag_instances[0].bytes;
	done_count = cache_file_globals.tags->instance_count;
	strncpy(g_lit_map, cache_file_globals.header.name, sizeof(g_lit_map));
	for (long i = 0; i < done_count; i++)
	{
		byte *light = tag_bytes(i, 'ligh');
		if (light && at<dword>(light, 0) == k_turning_lamp_flags && near_to(light + 0x64, 1.0f) && near_to(light + 0x68, 0.0f))
		{
			at<dword>(light, 0) = (k_turning_lamp_flags & ~(0x8 | 0x20000)) | 0x1000 | 0x2000;
			at<real>(light, 0x18) = at<real>(light, 0x1c) = 2.0f * at<real>(light, 0x1c);
			at<real>(light, 0x74) = 1.6f;
			port_tag_note("a turning lamp lights further in", g_lit_map);
		}
	}
	dword size = 0;
	char *names = tag_names_read(&size);
	if (!names)
	{
		port_tag_note("no names of tags in", g_lit_map);
		return;
	}
	char const *name = names;
	long changed = 0;
	for (long i = 0; i < done_count && name < names + size; i++, name += strlen(name) + 1)
	{
		byte *light = tag_bytes(i, 'ligh');
		/* (lights that shine all round, with a reach) */
		if (!light || at<short>(light, 4) != 0 || !(at<real>(light, 0x18) > 0.0f))
			continue;
		real const factor = reach_factor(name);
		if (factor == 0.0f)
			continue;
		at<real>(light, 0x1c) = at<real>(light, 0x18) = at<real>(light, 0x18) * factor;
		for (long k = 0; k < 3; k++)
		{
			at<real>(light, 0x40 + 4 * k) = at<real>(light, 0x58 + 4 * k);
			at<real>(light, 0x4c + 4 * k) = at<real>(light, 0x64 + 4 * k);
		}
		at<dword>(light, 0) &= ~2u; /* it has a second colour */
		for (long k = 0; k < 3; k++)
			if (at<short>(light, 0xb8 + 2 * k) > k_flash_fade)
				at<short>(light, 0xb8 + 2 * k) = k_flash_fade;
		changed++;
	}
	if (changed)
		port_tag_note("gunfire lights further in", g_lit_map);
}

/* HALO2_PORT_DRAW_DISTANCE: objects fade out that many times as far away, and keep their finer models and their shadows
   half that many times as far. The distances are in the settings of each model tag (s_model_distance_settings): the end and
   the start of the fade, then five distances of detail, the farthest first. Without an end an object never fades. */
char g_far_map[32];

void draw_distance_apply()
{
	static long times = NONE;
	if (times == NONE)
		times = port_draw_distance_wanted();
	if (times < 2 || !cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
		return;
	static dword done_tags;
	static long done_count;
	if (done_tags == (dword)(long)g_tag_instances[0].bytes && done_count == cache_file_globals.tags->instance_count &&
		!strncmp(g_far_map, cache_file_globals.header.name, sizeof(g_far_map)))
		return;
	done_tags = (dword)(long)g_tag_instances[0].bytes;
	done_count = cache_file_globals.tags->instance_count;
	strncpy(g_far_map, cache_file_globals.header.name, sizeof(g_far_map));
	for (long i = 0; i < done_count; i++)
	{
		byte *model = tag_bytes(i, 'hlmt');
		if (!model)
			continue;
		for (long k = 0; k < 2; k++)
			if (at<real>(model, 0x28 + 4 * k) > 0.0f)
				at<real>(model, 0x28 + 4 * k) *= (real)times;
		for (long k = 0; k < 5; k++)
			at<real>(model, 0x34 + 4 * k) *= (real)times * 0.5f;
	}
	port_tag_note("objects are seen from further away in", g_far_map);
}
}

static void full_auto_apply();

extern "C" char const port_link_replaces_cache_file_queue_location_read = 1;

/* The game's own (src/cache_file_reads.cpp), with the changes made before it: by then a map's tags have arrived. */
long cache_file_queue_location_read(dword location, long size, void *buffer, dword *bytes_read, bool *done,
	long category, long priority)
{
	bolt_lights_apply();
	map_lights_apply();
	draw_distance_apply();
	full_auto_apply();

	HANDLE file = g_cache_file_table.files[g_cache_file_table.current].handle;
	/* the top two bits name the file: none, or a map that this one draws on */
	switch (location >> 30)
	{
	case 1 + _map_dependency_main_menu:
		file = g_cache_file_table.files[_cache_file_slot_main_menu].handle;
		break;
	case 1 + _map_dependency_shared:
		file = g_cache_file_table.files[_cache_file_slot_shared].handle;
		break;
	case 1 + _map_dependency_campaign_shared:
		file = g_cache_file_table.files[_cache_file_slot_campaign_shared].handle;
		break;
	}

	s_file_handle handle;

	handle.handle = file;
	return async_read_queue_task(handle, buffer, size, location & 0x3fffffff, category, priority, bytes_read, done);
}

/* ---- the weapons of the level, for the cheats (cheats_screen.cpp) ---- */

struct s_weapon_name
{
	char const *tag;  /* the end of the tag's name */
	char const *name;
};
/* those that a player can hold. A level's other weapons are parts of vehicles, turrets and enemies */
static s_weapon_name const g_weapon_names[] =
{
	{ "\\battle_rifle", "Battle Rifle" },
	{ "\\smg", "SMG" },
	{ "\\magnum", "Magnum" },
	{ "\\shotgun", "Shotgun" },
	{ "\\sniper_rifle", "Sniper Rifle" },
	{ "\\rocket_launcher", "Rocket Launcher" },
	{ "\\energy_blade", "Energy Sword" },
	{ "\\plasma_pistol", "Plasma Pistol" },
	{ "\\plasma_rifle", "Plasma Rifle" },
	{ "\\brute_plasma_rifle", "Brute Plasma Rifle" },
	{ "\\needler", "Needler" },
	{ "\\covenant_carbine", "Covenant Carbine" },
	{ "\\beam_rifle", "Beam Rifle" },
	{ "\\flak_cannon", "Fuel Rod Gun" },
	{ "\\brute_shot", "Brute Shot" },
	{ "\\sentinel_aggressor_beam", "Sentinel Beam" },
	{ "\\gravity_hammer", "Gravity Hammer" },
	{ "\\scarab_main_gun_handheld", "Scarab Gun" },
	{ "\\phantom_turret_handheld", "Phantom Gun" },
	{ "\\big_needler_handheld", "Turret Gun" },
};

/* the ends of the names of the enemies' characters. Allies, bosses with a scene of their own and what cannot fight are left out */
static s_weapon_name const g_enemy_names[] =
{
	{ "\\grunt", "Grunt" },
	{ "\\grunt_major", "Grunt Major" },
	{ "\\grunt_heavy", "Heavy Grunt" },
	{ "\\grunt_ultra", "Grunt Ultra" },
	{ "\\grunt_specops", "Spec Ops Grunt" },
	{ "\\jackal", "Jackal" },
	{ "\\jackal_major", "Jackal Major" },
	{ "\\jackal_sniper", "Jackal Sniper" },
	{ "\\bugger", "Drone" },
	{ "\\elite", "Elite" },
	{ "\\elite_major", "Elite Major" },
	{ "\\elite_ultra", "Elite Ultra" },
	{ "\\elite_stealth", "Stealth Elite" },
	{ "\\elite_ranger", "Elite Ranger" },
	{ "\\elite_specops", "Spec Ops Elite" },
	{ "\\elite_honor_guard", "Honor Guard" },
	{ "\\elite_councilor", "Elite Councilor" },
	{ "\\elite_zealot", "Elite Zealot" },
	{ "\\hunter", "Hunter" },
	{ "\\brute", "Brute" },
	{ "\\brute_major", "Brute Major" },
	{ "\\brute_captain", "Brute Captain" },
	{ "\\brute_honor_guard", "Brute Honor Guard" },
	{ "\\heretic_grunt", "Heretic Grunt" },
	{ "\\heretic", "Heretic Elite" },
	{ "\\heretic_major", "Heretic Major" },
	{ "\\flood_infection", "Infection Forms" },
	{ "\\flood_combat_human", "Flood Human" },
	{ "\\floodcombat_elite", "Flood Elite" },
	{ "\\floodcombat_elite_shielded", "Shielded Flood" },
	{ "\\flood_carrier", "Flood Carrier" },
	{ "\\flood_juggernaut", "Flood Juggernaut" },
	{ "\\sentinel_aggressor", "Sentinel" },
	{ "\\sentinel_aggressor_major", "Sentinel Major" },
	{ "\\sentinel_enforcer", "Enforcer" },
};

long __cdecl hammer_blast_effect(long weapon_tag)
{
	return weapon_tag != NONE && weapon_tag == g_hammer_tag ? g_hammer_blast_effect : NONE;
}

bool __cdecl hammer_blast_is(long damage_tag)
{
	return damage_tag != NONE && damage_tag == g_hammer_blast_damage;
}

/* the loaded tags of this group whose names end as those of NAMES do */
static long level_tags_list(s_weapon_name const *wanted, long wanted_count, dword group, s_level_weapon *weapons, long capacity)
{
	long found = 0;
	dword size = 0;
	if (!cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
		return 0;
	char *names = tag_names_read(&size);
	if (!names)
	{
		port_tag_note("no names of tags in", cache_file_globals.header.name);
		return 0;
	}
	for (long n = 0; n < wanted_count && found < capacity; n++)
	{
		long const part = strlen(wanted[n].tag);
		char const *name = names;
		for (long i = 0; i < cache_file_globals.tags->instance_count && name < names + size; i++, name += strlen(name) + 1)
		{
			long const length = strlen(name);
			if (length < part || strcmp(name + length - part, wanted[n].tag) || !tag_bytes(i, group))
				continue;
			weapons[found].tag = g_tag_instances[i].datum_index;
			if (!strcmp(wanted[n].tag, "\\gravity_hammer"))
			{
				if (g_hammer_tag == NONE)
					break;
				weapons[found].tag = g_hammer_tag;
			}
			weapons[found++].name = wanted[n].name;
			break;
		}
	}
	return found;
}

long level_weapons_list(s_level_weapon *weapons, long capacity)
{
	return level_tags_list(g_weapon_names, sizeof(g_weapon_names) / sizeof(g_weapon_names[0]), 'weap', weapons, capacity);
}

/* ---- full auto (cheats.h) ---- */

enum { k_weapon_names = sizeof(g_weapon_names) / sizeof(g_weapon_names[0]) };
static bool g_full_auto[k_weapon_names];
/* the tags of the switched weapons in the map of this name */
static long g_full_auto_tags[k_weapon_names];
static long g_full_auto_count;
static char g_full_auto_map[32];

static void full_auto_tags_find()
{
	s_level_weapon weapons[k_weapon_names];
	long const count = level_weapons_list(weapons, k_weapon_names);
	long found = 0;
	for (long i = 0; i < count; i++)
		if (full_auto_is_on(weapons[i].name))
			g_full_auto_tags[found++] = weapons[i].tag;
	g_full_auto_count = found;
	strncpy(g_full_auto_map, cache_file_globals.header.name, sizeof(g_full_auto_map));
}

/* a new map: the same weapons under their new tags */
static void full_auto_apply()
{
	bool any = false;
	for (long n = 0; n < k_weapon_names; n++)
		any |= g_full_auto[n];
	if (any && cache_file_globals.loaded && g_tag_instances && cache_file_globals.tags &&
		strncmp(g_full_auto_map, cache_file_globals.header.name, sizeof(g_full_auto_map)))
		full_auto_tags_find();
}

bool full_auto_is_on(char const *name)
{
	bool all = true;
	for (long n = 0; n < k_weapon_names; n++)
		if (!name)
			all &= g_full_auto[n];
		else if (g_weapon_names[n].name == name)
			return g_full_auto[n];
	return !name && all;
}

void full_auto_switch(char const *name)
{
	bool const on = !full_auto_is_on(name);
	for (long n = 0; n < k_weapon_names; n++)
		if (!name || g_weapon_names[n].name == name)
			g_full_auto[n] = on;
	full_auto_tags_find();
}

long full_auto_weapons_list(s_level_weapon *weapons, long capacity)
{
	long const count = level_weapons_list(weapons, capacity);
	long kept = 0;
	for (long i = 0; i < count; i++)
	{
		s_weapon_definition const *const weapon = (s_weapon_definition const *)g_tag_instances[weapons[i].tag & 0xffff].bytes;
		if (weapon && !weapon->is_melee_weapon)
			weapons[kept++] = weapons[i];
	}
	return kept;
}

bool __cdecl full_auto_tag_is(long weapon_tag)
{
	for (long i = 0; i < g_full_auto_count; i++)
		if (g_full_auto_tags[i] == weapon_tag)
			return true;
	return false;
}

long level_enemies_list(s_level_weapon *enemies, long capacity)
{
	return level_tags_list(g_enemy_names, sizeof(g_enemy_names) / sizeof(g_enemy_names[0]), 'char', enemies, capacity);
}
