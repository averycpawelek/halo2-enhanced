/* The campaign's cheats and skulls (HALO2_PORT_CHEATS), a list that the pause menu opens (field_of_view_row.cpp).
   A, left and right switch a row. B goes back to the pause menu and Start to the game. The text beside the list says
   what the row in focus does. One row opens a second list, the weapons of the level: A gives one and goes on with the
   game.

   The skulls are the game's own (g_campaign_modifiers_active, hud_messages.h), which a level's script switches on when
   the player finds one. The screen borrows the pause menu's definition, so no file of the game's has to have one.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include <xtl.h>
#include "menu_screens.h"
#include "player_slot_state.h"
#include "record_pool.h"
#include "pause_game.h"
#include "gamepad_buttons.h"
#include "screen_parameters.h"
#include "screen_widgets.h"
#include "user_interface_lists.h"
#include "widget_buttons_and_text.h"
#include "window_channels.h"
#include "window_manager.h"
#include "globals.h"
#include "screen_ids.h"
#include "hud_messages.h"
#include "cheats.h"
#include "cheats_screen.h"
#include "level_weapons.h"

c_ui_screen *__stdcall campaign_pause_screen_create(s_screen_parameters *parameters);

/* menu_screens.cpp's own names for the pause screen's label and image */
enum { _pause_label_objectives = 2, _pause_label_heading = 3, _pause_image_new_messages = 4 };

struct s_cheat_row
{
	char const *name;
	char const *what;
};

/* the cheats in the order of e_cheat, the way to the weapons, then the skulls in the order of e_campaign_modifier */
static s_cheat_row const g_rows[] =
{
	{ "Invincibility", "Nothing hurts you. A bottomless pit puts you back where you last stood." },
	{ "Unlimited Ammo", "Fire without reloading. Grenades and batteries are not used up either." },
	{ "Flying", "Jump to take off, then fly where you look. Hold jump to rise and crouch to sink." },
	{ "Grapple Hook", "The flashlight button fires a hook that pulls you in. Press again or jump to let go. No flashlight meanwhile." },
	{ "Windblast", "D-pad up throws enemies, vehicles and loose weapons away from you. Blasts add up." },
	{ "Blink", "D-pad down takes you where you look, up to 18 metres away." },
	{ "Watch", "The Back button follows what you launched. Look around with the stick. Press again to return." },
	{ "Time Powers", "D-pad right stops the world and lets it go on. D-pad left slows it down." },
	{ "Give Weapon", "Choose a weapon of this level." },
	{ "Envy Skull", "The flashlight button makes you invisible for a while." },
	{ "Birthday Skull", "Grunt Birthday Party: a headshot sets off a grenade." },
	{ "Assassin Skull", "Enemies are always camouflaged." },
	{ "Thunderstorm Skull", "Enemies are of higher rank. Counts for those who appear from now on." },
	{ "Famine Skull", "Dropped and placed weapons have half their ammo." },
	{ "IWHBYD Skull", "Rare lines of dialogue become common." },
	{ "Blind Skull", "Hides your weapon and everything on the display." },
	{ "Ghost Skull", "Characters do not flinch when they are hit." },
	{ "Black Eye Skull", "Your shield only recharges when you kill with a melee attack." },
	{ "Catch Skull", "Enemies throw grenades all the time." },
	{ "Sputnik Skull", "Explosions and hits throw things three times as hard." },
	{ "Iron Skull", "In co-op, a death sends both players back to the checkpoint." },
	{ "Mythic Skull", "Enemies have twice the health and shields. Counts for those who appear from now on." },
	{ "Angry Skull", "Enemies fire faster." },
	{ "Whuppopotamus Skull", "Enemies hear much better." },
};

enum { k_row_weapons = k_cheat_count, k_first_skull, k_row_count = k_first_skull + k_campaign_modifier_message_count,
	k_shown_rows = 6, k_most_weapons = 24 };

CHECK_SIZE(g_rows, k_row_count * sizeof(s_cheat_row));

static s_level_weapon g_weapons[k_most_weapons];
static long g_weapon_count;

static bool row_is_on(long row)
{
	return row < k_cheat_count ? port_cheat_on(row) != 0 : g_campaign_modifiers_active[row - k_first_skull];
}

static void row_switch(long row)
{
	if (row < k_cheat_count)
		port_cheat_switch(row);
	else
		g_campaign_modifiers_active[row - k_first_skull] = !g_campaign_modifiers_active[row - k_first_skull];
}

/* adds plain letters to a text in the game's 16-bit ones, and gives the new length */
static long add_letters(word *out, long length, long capacity, char const *letters)
{
	while (*letters && length < capacity - 1)
		out[length++] = (byte)*letters++;
	out[length] = 0;
	return length;
}

class c_cheats_row : public c_pause_game_list_item
{
public:
	virtual bool handle_event(s_widget_event *event);
};

class c_cheats_list : public c_ui_item_list
{
public:
	c_cheats_list(word user_flags, bool of_weapons);

	virtual void *get_item_data() { return items; }
	virtual long get_item_count() { return k_shown_rows; }
	virtual void bind_item_row(c_ui_widget *widget, long unused);

	void handle_item(s_controller_reference **controller, long *item);

	bool weapons; /* the list of weapons, not the one of cheats */
	c_cheats_row items[k_shown_rows];
	c_list_item_handler handler;
};

class c_cheats_screen : public c_screen_with_menu
{
public:
	c_cheats_screen(long channel, long window_slot, word user_flags, bool of_weapons);

	virtual void update_tree();
	virtual bool handle_event(s_widget_event *event);
	virtual void load(void *parameters);
	virtual screen_load_proc get_load_proc();

	void set_label(c_ui_widget *label, char const *letters);

	c_cheats_list list;
	s_ui_string_buffer text;
};

/* ---- the rows ---- */

bool c_cheats_row::handle_event(s_widget_event *event)
{
	if ((event->type == _widget_event_left || event->type == _widget_event_right) && datum_index != NONE)
	{
		c_cheats_list *const list = (c_cheats_list *)parent;
		long const row = datum_index & k_record_pool_index_mask;
		if (!list->weapons && row != k_row_weapons)
		{
			row_switch(row);
			list->bind_item_row(this, 0);
		}
		return true;
	}
	return c_pause_game_list_item::handle_event(event);
}

c_cheats_list::c_cheats_list(word user_flags, bool of_weapons) :
	c_ui_item_list(user_flags),
	weapons(of_weapons),
	handler(this, (list_item_method)&c_cheats_list::handle_item)
{
	long const count = weapons ? (g_weapon_count > 0 ? g_weapon_count : 1) : (long)k_row_count;
	data = user_interface_data_new("cheats list", count, sizeof(s_list_item_datum));
	record_pool_activate(data);
	for (long i = 0; i < data->maximum_count; i++)
		record_pool_allocate(data);
	delegate_register(&item_handlers, &handler);
}

/* "Invincibility: On" */
void c_cheats_list::bind_item_row(c_ui_widget *widget, long unused)
{
	c_label_widget_base *label = (c_label_widget_base *)widget->find_child(_ui_widget_label, 0, false);
	long const datum = widget_item(widget)->datum_index;
	word words[k_short_ui_text_capacity];
	if (!label || datum == NONE)
		return;
	long const row = datum & k_record_pool_index_mask;
	if (weapons)
		add_letters(words, 0, k_short_ui_text_capacity, g_weapon_count > 0 ? g_weapons[row].name : "None");
	else
	{
		long const length = add_letters(words, 0, k_short_ui_text_capacity, g_rows[row].name);
		if (row != k_row_weapons)
			add_letters(words, length, k_short_ui_text_capacity, row_is_on(row) ? ": On" : ": Off");
	}
	label->widget_get_text_buffer()->set_text(words);
}

static void open_in_window_of(c_ui_screen *screen, long controller_mask, screen_load_proc load);
static c_ui_screen *__stdcall weapons_screen_create(s_screen_parameters *parameters);

void c_cheats_list::handle_item(s_controller_reference **controller, long *item)
{
	c_ui_widget *widget = get_focused_item();
	long const row = *item & k_record_pool_index_mask;
	long const player = (*controller)->controller_index;
	if (weapons)
	{
		if (row >= g_weapon_count)
			return;
		port_cheat_weapon_choose(player, g_weapons[row].tag);
		get_screen()->start_animation(_widget_animation_close);
		return;
	}
	if (row == k_row_weapons)
	{
		open_in_window_of(get_screen(), 1 << player, weapons_screen_create);
		return;
	}
	row_switch(row);
	if (widget)
		bind_item_row(widget, 0);
}

/* ---- the screen ---- */

static void open_in_window_of(c_ui_screen *screen, long controller_mask, screen_load_proc load)
{
	s_screen_parameters parameters;
	screen->start_animation(_widget_animation_close);
	parameters.unused0c = 0;
	screen_parameters_initialize(&parameters, 0, 0, (short)controller_mask, screen->get_channel(), screen->get_window_slot(),
		(long)load);
	parameters.load(&parameters);
}

static c_ui_screen *__stdcall cheats_screen_create(s_screen_parameters *parameters)
{
	c_cheats_screen *screen = new c_cheats_screen(parameters->channel, parameters->window_slot, parameters->user_flags, false);

	screen->is_heap_allocated = true;
	screen->screen_queue_in_window(parameters);
	return screen;
}

static c_ui_screen *__stdcall weapons_screen_create(s_screen_parameters *parameters)
{
	g_weapon_count = level_weapons_list(g_weapons, k_most_weapons);
	c_cheats_screen *screen = new c_cheats_screen(parameters->channel, parameters->window_slot, parameters->user_flags, true);

	screen->is_heap_allocated = true;
	screen->screen_queue_in_window(parameters);
	return screen;
}

void cheats_screen_open(c_ui_screen *screen, long controller_mask)
{
	open_in_window_of(screen, controller_mask, cheats_screen_create);
}

c_cheats_screen::c_cheats_screen(long channel, long window_slot, word user_flags, bool of_weapons) :
	c_screen_with_menu(_screen_campaign_paused, channel, window_slot, user_flags, &list),
	list(user_flags, of_weapons)
{
}

screen_load_proc c_cheats_screen::get_load_proc()
{
	return list.weapons ? weapons_screen_create : cheats_screen_create;
}

bool c_cheats_screen::handle_event(s_widget_event *event)
{
	if (event->type == _widget_event_button && (event->param == _gamepad_button_back || event->param == _gamepad_button_b))
	{
		open_in_window_of(this, 1 << get_controller_index(), list.weapons ? cheats_screen_create : campaign_pause_screen_create);
		return true;
	}
	return c_ui_screen::handle_event(event);
}

void c_cheats_screen::load(void *parameters)
{
	/* room for as many rows as the pause menu shows; the rest scroll */
	s_screen_pane *const pane = get_first_pane();
	s_list_definition *const definition = pane && pane->list_count > 0 ? pane->lists : 0;
	short const rows = definition ? definition->item_count : 0;
	if (definition)
		definition->item_count = k_shown_rows;
	c_screen_with_menu::load(parameters);
	if (definition)
		definition->item_count = rows;
	set_label(&title, list.weapons ? "WEAPONS" : "CHEATS");
	set_label(find_child(_ui_widget_label, _pause_label_heading, false), "WHAT IT DOES:");
}

void c_cheats_screen::set_label(c_ui_widget *label, char const *letters)
{
	word words[k_short_ui_text_capacity];
	c_ui_text_base *const shown = label ? label->widget_get_text_buffer() : 0;
	if (!shown)
		return;
	add_letters(words, 0, k_short_ui_text_capacity, letters);
	shown->set_text(words);
}

void c_cheats_screen::update_tree()
{
	c_ui_widget *messages = find_child(_ui_widget_image, _pause_image_new_messages, false);
	if (messages)
		messages->is_visible = false;
	c_ui_widget::update_tree();

	c_ui_widget *label = find_child(_ui_widget_label, _pause_label_objectives, false);
	c_ui_text_base *const shown = label ? label->widget_get_text_buffer() : 0;
	long const datum = list.get_focused_datum();
	if (!shown)
		return;
	text.text[0] = 0;
	if (list.weapons)
		add_letters(text.text, 0, k_ui_text_capacity, g_weapon_count > 0 ?
			"A gives you the weapon. If you carry two already, it replaces the one you hold." : "This level has no weapons to give.");
	else if (datum != NONE)
		add_letters(text.text, 0, k_ui_text_capacity, g_rows[datum & k_record_pool_index_mask].what);
	shown->set_text(text.text);
}
