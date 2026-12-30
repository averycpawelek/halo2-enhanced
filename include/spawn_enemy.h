/* The campaign's cheat Spawn Enemy: the player chooses an enemy of the level in the pause menu, and it appears in front of
   the player. port/graphics/spawn_enemy.cpp does the work. Nothing here is in the original game or in its matching build. */

#ifndef SPAWN_ENEMY_H
#define SPAWN_ENEMY_H

#if GAME_BUILD

#ifdef PORT_CHEATS
/* the enemy's character tag that the player of a controller chose. It appears with the next tick in which the world moves */
void __cdecl spawn_enemy_choose(long controller, long character_tag);

/* With every tick, before the AI runs. */
void __cdecl spawn_enemy_tick(void);
#else
inline void spawn_enemy_choose(long, long) {}
inline void spawn_enemy_tick(void) {}
#endif

#endif

#endif
