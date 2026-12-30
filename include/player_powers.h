/* The player's powers in the campaign: a grapple hook, a windblast, a blink and a watch camera. Each is a cheat of its own
   (cheats.h), off until the player switches it on in the pause menu, and has a button of the gamepad while it is on.
   port/graphics/player_powers.cpp does the work. Nothing here is in the original game or in its matching build. */

#ifndef PLAYER_POWERS_H
#define PLAYER_POWERS_H

#if GAME_BUILD

#include "base_definitions.h"

struct s_player_input_sample;
struct s_biped_movement_input;
struct s_biped_physics_move;
union vector3f;

#ifdef PORT_CHEATS

/* With every picture: notes the presses of the powers' buttons, takes those buttons away from what they do otherwise, and
   gives the look to the watch camera. Call it before the sample is cleared for a camera or a menu. */
void __cdecl player_powers_read_controls(long user, long controller, s_player_input_sample *sample);

/* With every tick, before the objects move: carries out the presses and moves the hooks on. */
void __cdecl player_powers_tick(void);

/* Replaces the velocity that a walker's physics chose while a hook pulls it. Leaves every other biped alone. */
void __cdecl player_powers_pull(long biped_index, s_biped_movement_input const *input, s_biped_physics_move *move);

/* True while a hook pulls this biped and for half a second after: a fall then neither hurts nor stuns it. */
bool __cdecl player_powers_break_fall(long biped_index);

/* The part of the level where the object is that a player's camera follows, NONE without one. It has to stay awake. */
short __cdecl player_powers_watched_cluster(long user);

/* True while a player's camera follows an object. Gives the way back from where the object is to where it was a step ago. */
bool __cdecl player_powers_watch_shift(long user, vector3f *shift);

/* Draws the ropes into the world of the present view. */
void __cdecl player_powers_draw_ropes(void);

#else
inline void player_powers_read_controls(long, long, s_player_input_sample *) {}
inline void player_powers_tick(void) {}
inline void player_powers_pull(long, s_biped_movement_input const *, s_biped_physics_move *) {}
inline bool player_powers_break_fall(long) { return false; }
inline short player_powers_watched_cluster(long) { return NONE; }
inline bool player_powers_watch_shift(long, vector3f *) { return false; }
inline void player_powers_draw_ropes(void) {}
#endif

#endif

#endif
