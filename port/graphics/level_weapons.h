/* The weapons of the loaded level that a player can hold, and its enemies (tag_changes.cpp). A level has those its makers
   put in its map file and no others. */

#ifndef PORT_LEVEL_WEAPONS_H
#define PORT_LEVEL_WEAPONS_H

struct s_level_weapon
{
	char const *name;
	long tag;
};

/* writes up to CAPACITY of them and returns their number. It reads the map file */
long level_weapons_list(s_level_weapon *weapons, long capacity);

/* the same for the enemies whose characters the level has. The order is the menu's */
long level_enemies_list(s_level_weapon *enemies, long capacity);

/* The weapons that the player switched to full auto (cheats.h). NAME is one of level_weapons_list's, or 0 for all of them.
   The choices are kept by name, for the same weapon has another tag in the next level. */
bool full_auto_is_on(char const *name);
void full_auto_switch(char const *name);

/* the weapons of the level that shoot, which can be switched so */
long full_auto_weapons_list(s_level_weapon *weapons, long capacity);

#endif
