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

#endif
