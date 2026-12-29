/* The campaign's pause menu with a row for the field of view (HALO2_PORT_FIELD_OF_VIEW) and one that opens the cheats
   (HALO2_PORT_CHEATS, cheats_screen.cpp), between the settings and the way out. Left and right change it, A goes on to the next one and from the widest to the first. The world behind the
   menu shows it at once.

   Without the settings the list has the console's five rows and does what src/menu_screens.cpp and src/pause_game.cpp do.
   The game's screen and list keep their size and their names, so the menu has classes of its own here.

   This file uses the game's build flags. port/link/doubled_known.tsv selects campaign_pause_screen_create. */

#include "base_definitions.h"
#include <xtl.h>
#include "menu_screens.h"
#include "player_slot_state.h"
#include "game_time.h"
#include "sound_playback.h"
#include "main_globals.h"
#include "player_slots.h"
#include "record_pool.h"
#include "pause_game.h"
#include "online_tasks.h"
#include "mission_objectives.h"
#include "localized_string_tables.h"
#include "unicode_strings.h"
#include "settings_menu_rows.h"
#include "gamepad_buttons.h"
#include "screen_parameters.h"
#include "screen_widgets.h"
#include "user_interface_lists.h"
#include "widget_buttons_and_text.h"
#include "window_channels.h"
#include "window_manager.h"
#include "globals.h"
#include "dialog_screens.h"
#include "screen_ids.h"
#include "field_of_view.h"
#include "cheats.h"
#include "cheats_screen.h"

/* pause_game.cpp */
void pause_game_list_choose_revert(c_ui_widget *screen);
void pause_game_list_choose_restart_level(c_ui_widget *screen, s_controller_reference **controller);
void pause_game_list_choose_settings(c_ui_screen *screen, s_controller_reference **controller);
void pause_game_list_choose_quit(c_ui_widget *screen, s_controller_reference **controller);

/* menu_screens.cpp's own names for the screen's labels and texts */
enum
{
	_pause_label_subtitle = 1,
	_pause_label_objectives = 2,
	_pause_image_new_messages = 4,

	_text_resume = 0x8000144,
	_text_revert_to_checkpoint = 0x130002ea,
	_text_restart_level = 0xd0002eb,
	_text_quit_level = 0xd0002ec,
	_text_quit_level_of_several = 0x40002ed,

	k_empty_box_character = 0x2610,
	k_checked_box_character = 0x2611,
	k_tab_character = 9,
	k_objective_tab_stop = 30
};

enum
{
	k_row_added = _pause_game_item_quit, /* where the console's list has its way out, which then comes behind them */
	k_most_rows = k_pause_game_item_count + 2
};

static inline bool is_view_row(long row)
{
	return row == k_row_added && port_view_degrees() != 0;
}

static inline bool is_cheats_row(long row)
{
	return row == k_row_added + (port_view_degrees() != 0) && port_cheats_offered();
}

class c_port_pause_row : public c_pause_game_list_item
{
public:
	virtual bool handle_event(s_widget_event *event);
};

class c_port_pause_list : public c_ui_item_list
{
public:
	c_port_pause_list(word user_flags);

	virtual void *get_item_data() { return items; }
	virtual long get_item_count() { return k_pause_game_item_count + (port_view_degrees() != 0) + (port_cheats_offered() != 0); }
	virtual void bind_item_row(c_ui_widget *widget, long unused);

	void handle_item(s_controller_reference **controller, long *item);

	c_port_pause_row items[k_most_rows];
	c_list_item_handler handler;
};

class c_port_pause_screen : public c_screen_with_menu
{
public:
	c_port_pause_screen(long channel, long window_slot, word user_flags);

	virtual void update_tree();
	virtual bool handle_event(s_widget_event *event);
	virtual void load(void *parameters);
	virtual screen_load_proc get_load_proc();

	c_port_pause_list list;
	s_ui_string_buffer text;
};

/* ---- the rows ---- */

bool c_port_pause_row::handle_event(s_widget_event *event)
{
	if ((event->type == _widget_event_left || event->type == _widget_event_right) &&
		is_view_row(datum_index & k_record_pool_index_mask))
	{
		port_view_step(event->type == _widget_event_right ? 1 : -1, false);
		((c_port_pause_list *)parent)->bind_item_row(this, 0);
		return true;
	}
	return c_pause_game_list_item::handle_event(event);
}

c_port_pause_list::c_port_pause_list(word user_flags) :
	c_ui_item_list(user_flags),
	handler(this, (list_item_method)&c_port_pause_list::handle_item)
{
	data = user_interface_data_new("pause game list", get_item_count(), sizeof(s_list_item_datum));
	record_pool_activate(data);
	for (long i = 0; i < data->maximum_count; i++)
		record_pool_allocate(data);
	delegate_register(&item_handlers, &handler);
}

/* the row's words, in the game's 16-bit letters: "Field of View: 70" */
static void view_row_text(word out[k_short_ui_text_capacity])
{
	static char const words[] = "Field of View: ";
	int const degrees = port_view_degrees();
	long n = 0;
	for (; words[n]; n++)
		out[n] = (byte)words[n];
	if (degrees >= 100)
		out[n++] = (word)('0' + degrees / 100);
	out[n++] = (word)('0' + degrees / 10 % 10);
	out[n++] = (word)('0' + degrees % 10);
	out[n] = 0;
}

void c_port_pause_list::bind_item_row(c_ui_widget *widget, long unused)
{
	c_label_widget_base *text = (c_label_widget_base *)widget->find_child(_ui_widget_label, 0, false);
	long const row = (short)widget_item(widget)->datum_index;
	long string_handle = NONE;
	if (!text)
		return;
	if (is_view_row(row))
	{
		word words[k_short_ui_text_capacity];
		view_row_text(words);
		text->widget_get_text_buffer()->set_text(words);
		return;
	}
	if (is_cheats_row(row))
	{
		static word const words[] = { 'C', 'h', 'e', 'a', 't', 's', 0 };
		text->widget_get_text_buffer()->set_text((word *)words);
		return;
	}
	switch (row)
	{
	case _pause_game_item_resume:
		string_handle = _text_resume;
		break;
	case _pause_game_item_revert:
		string_handle = _text_revert_to_checkpoint;
		break;
	case _pause_game_item_restart_level:
		string_handle = _text_restart_level;
		break;
	case _pause_game_item_settings:
		string_handle = _text_controller_settings;
		break;
	case NONE:
		break;
	default:
		string_handle = player_slot_count_active() > 1 ? _text_quit_level_of_several : _text_quit_level;
		break;
	}
	text->widget_text_set_from_screen(string_handle);
}

void c_port_pause_list::handle_item(s_controller_reference **controller, long *item)
{
	c_ui_screen *screen = get_screen();
	long const row = *item & k_record_pool_index_mask;
	if (is_view_row(row))
	{
		c_ui_widget *widget = get_focused_item();
		port_view_step(1, true);
		if (widget)
			bind_item_row(widget, 0);
		return;
	}
	if (is_cheats_row(row))
	{
		cheats_screen_open(screen, 1 << (*controller)->controller_index);
		return;
	}
	switch (row)
	{
	case _pause_game_item_resume:
		screen->start_animation(_widget_animation_close);
		break;
	case _pause_game_item_revert:
		pause_game_list_choose_revert(screen);
		break;
	case _pause_game_item_restart_level:
		pause_game_list_choose_restart_level(screen, controller);
		break;
	case _pause_game_item_settings:
		pause_game_list_choose_settings(screen, controller);
		break;
	default:
		pause_game_list_choose_quit(screen, controller);
		break;
	}
}

/* ---- the screen, as c_pause_game_screen of src/menu_screens.cpp ---- */

/* the linkers' mark that this file's function stands for the game's */
extern "C" char const port_link_replaces_campaign_pause_screen_create = 1;

c_ui_screen *__stdcall campaign_pause_screen_create(s_screen_parameters *parameters)
{
	c_port_pause_screen *screen = new c_port_pause_screen(parameters->channel, parameters->window_slot,
		parameters->user_flags);

	screen->is_heap_allocated = true;
	screen->screen_queue_in_window(parameters);
	return screen;
}

c_port_pause_screen::c_port_pause_screen(long channel, long window_slot, word user_flags) :
	c_screen_with_menu(_screen_campaign_paused, channel, window_slot, user_flags, &list),
	list(user_flags)
{
	if (!(byte)game_time_is_paused())
	{
		g_game_time_globals->is_paused = true;
		sound_system_pause_or_resume(_sound_pause_request_pause);
	}
}

screen_load_proc c_port_pause_screen::get_load_proc()
{
	return campaign_pause_screen_create;
}

bool c_port_pause_screen::handle_event(s_widget_event *event)
{
	if (event->type == _widget_event_button && (event->param == _gamepad_button_back || event->param == _gamepad_button_b))
	{
		start_animation(_widget_animation_close);
		return true;
	}
	return c_ui_screen::handle_event(event);
}

void c_port_pause_screen::load(void *parameters)
{
	/* the level's file has the console's five rows for this list, and what is more would be left out and scroll. There is
	   room for a sixth above the line of the buttons */
	s_screen_pane *const pane = get_first_pane();
	s_list_definition *const definition = pane && pane->list_count > 0 ? pane->lists : 0;
	short const rows = definition ? definition->item_count : 0;
	if (definition && list.get_item_count() > rows)
		definition->item_count = (short)list.get_item_count();
	c_screen_with_menu::load(parameters);
	if (definition)
		definition->item_count = rows;

	c_long_label_widget *subtitle = (c_long_label_widget *)find_child(_ui_widget_label, _pause_label_subtitle, false);
	if (subtitle && online_is_logged_on() && !player_slot_is_guest(get_controller_index()))
		widget_text_set_subtitle(subtitle, _ui_subtitle_pause_while_online);
}

/* the level's objectives, one a line behind a box */
static void write_objectives(c_ui_widget *label, word *buffer)
{
	c_ui_text_base *const text = label->widget_get_text_buffer();
	long const strings = g_scenario->objectives_string_list_index;
	if (!text)
		return;
	*(word *)text->tab_stops = k_objective_tab_stop;
	text->tab_stop_count = 1;
	buffer[0] = 0;
	for (long i = 0; strings != NONE && i < k_mission_objective_count; i++)
	{
		long const state = mission_objectives_state(i);
		word box[] = { k_checked_box_character, k_tab_character, 0 };
		static word const line_end[] = { 13, 10, 0 };
		word objective[k_localized_text_capacity];
		if (state == _mission_objective_state_hidden)
			continue;
		if (state == _mission_objective_state_shown)
			box[0] = k_empty_box_character;
		objective[0] = 0;
		unicode_string_append(buffer, box, k_ui_text_capacity);
		buffer[k_ui_text_capacity - 1] = 0;
		localized_text_copy(strings, mission_objectives_text_id(i), objective);
		unicode_string_append(buffer, objective, k_ui_text_capacity);
		buffer[k_ui_text_capacity - 1] = 0;
		unicode_string_append(buffer, line_end, k_ui_text_capacity);
		buffer[k_ui_text_capacity - 1] = 0;
	}
	text->set_text(buffer);
}

void c_port_pause_screen::update_tree()
{
	c_ui_widget *messages = find_child(_ui_widget_image, _pause_image_new_messages, false);
	long const controller = get_controller_index();
	if (messages && controller != NONE)
		messages->is_visible = ((s_player_slot_view *)g_player_slots)[controller].has_new_messages;
	c_ui_widget::update_tree();

	c_ui_widget *objectives = find_child(_ui_widget_label, _pause_label_objectives, false);
	if (objectives)
		write_objectives(objectives, text.text);
}
