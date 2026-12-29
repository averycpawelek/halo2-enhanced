/* The weapons of the loaded level that a player can hold (tag_changes.cpp). A level has the weapons its makers put in its
   map file and no others. */

#ifndef PORT_LEVEL_WEAPONS_H
#define PORT_LEVEL_WEAPONS_H

struct s_level_weapon
{
	char const *name;
	long tag;
};

/* writes up to CAPACITY of them and returns their number. It reads the map file */
long level_weapons_list(s_level_weapon *weapons, long capacity);

#endif
