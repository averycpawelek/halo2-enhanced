/* The player's cheats in the campaign (HALO2_PORT_CHEATS), chosen in the pause menu (port/graphics/cheats_screen.cpp).
   They last until the program ends. The skulls are the game's own campaign modifiers (hud_messages.h) and need nothing
   here. Nothing here is in the original game or in its matching build. */

#ifndef CHEATS_H
#define CHEATS_H

#if GAME_BUILD

#include "globals.h"

enum e_cheat
{
	_cheat_invincible,
	_cheat_unlimited_ammunition,
	_cheat_flying,
	/* the player's powers (player_powers.h) */
	_cheat_grapple,
	_cheat_windblast,
	_cheat_blink,
	_cheat_watch,
	_cheat_time_powers, /* bent_time.h */

	k_cheat_count
};

/* The port keeps the choices (port/runtime/console.c). A program without the port has no cheats. */
#ifdef PORT_CHEATS
extern "C" long __cdecl port_cheats_offered(void) PORT_C_LABEL("port_cheats_offered");
extern "C" long __cdecl port_cheat_on(long cheat) PORT_C_LABEL("port_cheat_on");
extern "C" void __cdecl port_cheat_switch(long cheat) PORT_C_LABEL("port_cheat_switch");
/* The weapon's tag that the player of a controller chose in the pause menu, until the game hands it over
   (player_interaction.cpp). NONE without one. */
extern "C" long __cdecl port_cheat_weapon(long controller) PORT_C_LABEL("port_cheat_weapon");
extern "C" void __cdecl port_cheat_weapon_choose(long controller, long tag) PORT_C_LABEL("port_cheat_weapon_choose");
/* The blast of the player's gravity hammer (port/graphics/tag_changes.cpp): the effect that a strike with this weapon
   starts, NONE for every other weapon, and whether this damage is that effect's. */
long __cdecl hammer_blast_effect(long weapon_tag);
bool __cdecl hammer_blast_is(long damage_tag);
/* Whether the player switched this weapon of the level to full auto (port/graphics/tag_changes.cpp). */
bool __cdecl full_auto_tag_is(long weapon_tag);
#else
inline long port_cheats_offered(void) { return 0; }
inline long port_cheat_on(long cheat) { return 0; }
inline void port_cheat_switch(long cheat) {}
inline long port_cheat_weapon(long controller) { return NONE; }
inline void port_cheat_weapon_choose(long controller, long tag) {}
inline long hammer_blast_effect(long weapon_tag) { return NONE; }
inline bool hammer_blast_is(long damage_tag) { return false; }
inline bool full_auto_tag_is(long weapon_tag) { return false; }
#endif

/* A render model of the port's own (port/graphics/tag_changes.cpp) can stand off the part of the hands that carries it.
   The node then has this mark, and the inverse matrix of the node behind it says where the model goes. */
enum { k_node_offset_mark = 'offs' };

/* True in the campaign alone, whatever was chosen. */
inline bool cheat_is_active(long cheat)
{
	return g_current_game->game_type == _game_state_campaign && port_cheat_on(cheat);
}

#endif

#endif
