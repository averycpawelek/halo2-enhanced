// Check that a visible part whose material is no shader is left out.
// The console draws a part with whatever tag it gets. A tag without a shader's data has address 0 in its place, and the
// game stops there (material_choose_detail_pass). The player's game leaves the part out and writes one line to the log.
//
// The part is made up: a good shader, and tag 0, which in each map is the globals.

#include "../../../src/render_queue.cpp"
#include "check.h"

s_tag_instance *g_tag_instances;
s_render_view_storage g_render_view_storage;
s_visible_geometry g_visible_geometry;
s_structure_bsp_tag *g_loaded_level_section;
s_cache_file_globals cache_file_globals;
real g_render_detail_scale = 1.0f;
real g_material_detail_scales[k_material_detail_level_count] = { 1.0f };

static long told;
static char const *said;
extern "C" void __cdecl port_game_note(char const *text) { told++; said = text; }

/* the view's queue, as the game chooses it for the view */
long __fastcall render_queue_choose(long group, bool, bool) { return group; }

enum { k_globals, k_model, k_template, k_shader, k_tags, k_past_the_tags = 0x3000 };

static long queued()
{
	return g_render_queues.groups[_render_queue_view].count;
}

/* Gives the renderer the part with these materials, and returns how many sources entered the queue. */
static long queue_part(long own_material, long replacement)
{
	s_visible_part_sort_context context;
	memset(&context, 0, sizeof(context));
	context.material = own_material;
	context.priority = 1.0f;
	long const before = queued();
	render_queue_add_visible_part(0, 0, _render_queue_view, 100, &context, replacement, true, ~0ul, 0);
	return queued() - before;
}

static void port_test(void)
{
	static s_tag_instance tags[k_tags];
	static byte globals[0x100];
	static s_cache_tags_header index;
	static s_material_shader shader;
	static s_material_shader_data data;
	static s_material_shader_template form;
	static s_shader_pass_tables tables;
	static s_shader_stage_group group;
	static s_render_model_tag_view model;
	static s_model_section_record section;
	static s_draw_geometry geometry;
	static s_geometry_part_range part;
	static s_record_source sources[8];

	group.stage_mask = RENDER_MODE_FLAG(_render_mode_lightmap);
	tables.group_count = 1;
	tables.groups = &group;
	form.tables = &tables;
	data.template_index = k_template;
	shader.data = &data;
	part.type = 1;
	geometry.part_count = 1;
	geometry.parts = &part;
	section.geometry = &geometry;
	model.sections = &section;
	tags[k_globals].bytes = globals;
	tags[k_globals].group_tag = 'matg';
	tags[k_model].bytes = (byte *)&model;
	tags[k_model].group_tag = 'mode';
	tags[k_template].bytes = (byte *)&form;
	tags[k_template].group_tag = 'stem';
	tags[k_shader].bytes = (byte *)&shader;
	tags[k_shader].group_tag = _tag_code_shader;
	index.instance_count = k_tags;
	cache_file_globals.tags = &index;
	g_tag_instances = tags;
	g_visible_geometry.visible_geometry_entries[0].tag = k_model;
	g_render_queues.groups[_render_queue_view].sources = sources;
	g_render_queues.groups[_render_queue_view].capacity = NUMBEROF(sources);

	port_check(queue_part(k_shader, NONE) == 1 && !told, "a part with a shader is queued");
	port_check(queue_part(k_shader, k_shader) == 1 && !told, "and one with another in its place");
	port_check(queue_part(k_globals, NONE) == 0, "one whose own material is no shader is left out");
	port_check(queue_part(k_shader, k_globals) == 0, "one with no shader in its place is left out");
	port_check(queue_part(k_past_the_tags, NONE) == 0, "one with a number past the map's tags is left out");
	port_check(told == 1, "the log has one line for them all");
	printf("%s\n", said ? said : "nothing said");
}
