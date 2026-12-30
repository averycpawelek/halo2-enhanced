/* Bent time (the cheat Time Powers): the world stands still or goes slowly while the players go on as ever.

   The game's clock and the players run every tick. The rest of the world has only some ticks, or none
   (bent_time_world_ticks). In a tick that the world does not have, its objects are held: they get no update, and the
   physics step takes them for bodies that nothing moves. A held body keeps its velocity, and every push on it adds to
   that, so all pushes let go at once when time goes on.

   Nothing here is in the original game or in its matching build. port/graphics/bent_time.cpp has it all. */

#ifndef BENT_TIME_H
#define BENT_TIME_H

#if GAME_BUILD

#ifdef PORT_CHEATS
/* with every picture outside a pause: a quick press can come and go between two ticks */
void __cdecl bent_time_read_buttons(void);
/* first in each tick */
void __cdecl bent_time_tick_begin(void);
bool __cdecl bent_time_world_ticks(void);
/* how fast the world goes, 0 to 1 */
float __cdecl bent_time_world_rate(void);
/* for the pictures between two of the world's ticks: the ticks since its last one, how much of the way to the
   next is gone when PART of the players' tick is, and whether an object goes with the world and not with a player */
long __cdecl bent_time_ticks_since_world(void);
float __cdecl bent_time_world_part(float part);
bool __cdecl bent_time_is_of_world(long object_index);
/* whether an object, or an effect on it (NONE: on nothing), waits in this tick. The players' units, what carries them and
   what they carry never do */
bool __cdecl bent_time_holds(long object_index);
bool __cdecl bent_time_holds_effect(long object_index, long weapon_view_index);
/* around the physics step, and in it: whether a rigid body is held */
void __cdecl bent_time_physics_begin(void);
void __cdecl bent_time_physics_end(void);
bool __cdecl bent_time_holds_body(void const *body);
#else
inline void bent_time_read_buttons(void) {}
inline void bent_time_tick_begin(void) {}
inline bool bent_time_world_ticks(void) { return true; }
inline float bent_time_world_rate(void) { return 1.0f; }
inline long bent_time_ticks_since_world(void) { return 0; }
inline float bent_time_world_part(float part) { return part; }
inline bool bent_time_is_of_world(long object_index) { return true; }
inline bool bent_time_holds(long object_index) { return false; }
inline bool bent_time_holds_effect(long object_index, long weapon_view_index) { return false; }
inline void bent_time_physics_begin(void) {}
inline void bent_time_physics_end(void) {}
inline bool bent_time_holds_body(void const *body) { return false; }
#endif

#endif

#endif
