// Check what the lights on the weapon in hand queue when the list of visible geometry is full.
// For each light the game copies the weapon's entries behind those of the view, in a list with room for 850. With
// 850 in view the console writes past the end, and reads the copies' weights and replacement materials there too. It then
// draws with a material that is none and stops. Many shots in view get it there: Stop Time leaves them all in the air.
// A copy also has to bring its own weight and replacement material: its place still has those of an earlier entry.
// The game must queue the weapon's own materials alone, and leave the list behind the entries as it was.
//
// The weapon is made up: four entries of one part each.

#include "../../../src/render_first_person_geometry.cpp"
#include "geometry_materials.h"
#include "check.h"

s_visible_geometry g_visible_geometry;
s_index_cache_storage g_first_person_light_cache;
s_render_queues g_render_queues;
#ifdef FIRST_PERSON_LIGHT_LOOKS
s_first_person_light_look g_first_person_light_looks[k_first_person_light_first_block + k_first_person_light_limit]
	[k_first_person_geometry_limit];
#endif

extern "C" void *__cdecl port_memcpy(void *to, const void *from, size_t size) { return memmove(to, from, size); }

static long told;
extern "C" void __cdecl port_game_note(char const *) { told++; }

enum { k_weapon_entries = 4, k_own_material = 0x1000, k_replacement = 0x2000, k_leftover = 0x3000, k_weight = 200,
	k_leftover_weight = 7, k_leftover_slot = 5, k_first_mark = 1000 };

static struct { long index, material; byte weight; } queued[64];
static long queued_count;

void __fastcall render_queue_add_visible_part(long index, long, long, byte weight, s_visible_part_sort_context const *,
	long material, bool, dword, dword)
{
	if (queued_count < NUMBEROF(queued))
	{
		queued[queued_count].index = index;
		queued[queued_count].material = material;
		queued[queued_count].weight = weight;
	}
	queued_count++;
}

void *visible_geometry_get_section_data(short, bool, bool)
{
	static s_draw_geometry one_part;
	one_part.part_count = 1;
	return &one_part;
}

/* the part's own material goes by the entry's mark */
bool visible_part_get_sort_info(short index, s_visible_part_sort_context *context, short, short)
{
	context->material = k_own_material + g_visible_geometry.visible_geometry_entries[index].tag - k_first_mark;
	return true;
}

bool __fastcall visible_geometry_part_is_visible(dword const *, short, long) { return true; }

/* A view of IN_VIEW entries and a light that reaches the weapon. The places behind the view have what an earlier light left
   there. The third of the weapon's entries has a replacement material, as with camouflage. Lights the weapon. */
static void light_the_weapon(long in_view)
{
	memset(&g_visible_geometry, 0, sizeof(g_visible_geometry));
	memset(&g_first_person_light_cache, 0, sizeof(g_first_person_light_cache));
	queued_count = told = 0;
	g_visible_geometry.list.previous = g_visible_geometry.list.current = in_view;
	for (long i = 0; i < k_visible_entry_limit; i++)
	{
		g_visible_geometry.list.weights[i] = i < in_view ? k_weight : k_leftover_weight;
		g_visible_geometry.list.material_indices[i] = i < in_view ? k_no_replacement_material : k_leftover_slot;
	}
	g_visible_geometry.list.materials[k_leftover_slot] = k_leftover;
	for (long i = 0; i < k_weapon_entries; i++)
	{
		s_visible_geometry_entry *entry = &FIRST_PERSON_LIGHT_BLOCK(0).entries[i];
		entry->tag = k_first_mark + i;
		entry->render_flags = VISIBLE_ENTRY_FLAG(_visible_entry_is_marked_bit) | VISIBLE_ENTRY_FLAG(_visible_entry_is_first_person_bit);
		entry->flags = k_visible_entry_depth_group_mask;
		VISIBLE_ENTRY_OPACITY(entry) = 255;
#ifdef FIRST_PERSON_LIGHT_LOOKS
		s_first_person_light_look *look = &g_first_person_light_looks[k_first_person_light_first_block][i];
		look->weight = k_weight;
		look->material = i == 2 ? k_replacement : NONE;
#endif
	}
	FIRST_PERSON_LIGHT_BLOCK(0).count = k_weapon_entries;
	first_person_geometry_queue_lit(0, 0);
}

static void check_view(long in_view, char const *what)
{
	long const room = k_visible_entry_limit - in_view;
	long const expected = room < k_weapon_entries ? room : (long)k_weapon_entries;
	light_the_weapon(in_view);

	bool materials = queued_count == expected, inside = true, weights = true;
	for (long i = 0; i < queued_count && i < NUMBEROF(queued); i++)
	{
		materials &= queued[i].material == (i == 2 ? (long)k_replacement : k_own_material + i);
		weights &= queued[i].weight == k_weight;
		inside &= queued[i].index < k_visible_entry_limit;
	}
	printf("%ld in view, room for %ld more: ", in_view, room);
	port_check(materials, what);
	port_check(weights, "  with the weapon's own weights");
	port_check(inside && g_visible_geometry.list.current <= k_visible_entry_limit, "  at places inside the list");
	/* a copy past the end lands on the first weights */
	bool whole = true;
	for (long i = 0; i < in_view; i++)
		whole &= g_visible_geometry.list.weights[i] == k_weight;
	port_check(whole, "  and the view's weights are whole");
	port_check(told == (expected < k_weapon_entries), "  and the log says so when something is left out");
}

static void port_test(void)
{
	check_view(100, "all of the weapon is lit, with its own materials");
	check_view(k_visible_entry_limit - k_weapon_entries, "all of it still fits");
	check_view(k_visible_entry_limit - 1, "what fits is lit");
	check_view(k_visible_entry_limit, "nothing more fits, and nothing is lit");
}
