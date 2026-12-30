/* Lets a player choose any campaign level from the start (HALO2_PORT_ALL_LEVELS). Only the list of levels asks:
   the profile's own progress is neither read differently elsewhere nor written. Nothing here is in the original
   game or in its matching build. */

#ifndef OPEN_LEVELS_H
#define OPEN_LEVELS_H

#if GAME_BUILD

/* Returns nonzero if the level list shows every level. The port reads the setting (port/runtime/console.c).
   A program without the port always gets zero, and lists the levels as the original does. */
#ifdef PORT_OPEN_LEVELS
extern "C" long __cdecl port_all_levels_open(void) PORT_C_LABEL("port_all_levels_open");
#else
inline long port_all_levels_open(void) { return 0; }
#endif

#endif

#endif
