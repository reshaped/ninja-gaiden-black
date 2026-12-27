// blocking loads run on a task and pause gameplay until the files arrive
#ifndef MAP_LOAD_H
#define MAP_LOAD_H

struct WordPair;

#define SCENE_MAPS 18

// scene and map pairs for scenes with their own maps. SCENE_NONE ends the list
extern WordPair scene_maps[SCENE_MAPS];
// refresh the scene's unit files on the next scene_stages_resident call. that
// call clears the flag
extern unsigned char scene_unit_files_due;

// defaults to MAP_YASIKI_00 for unlisted scenes
unsigned short scene_map(unsigned short scene);
// map values through MAP_NONE load missing files for the current map.
// pass MAP_NONE and call load_cover_end afterward
void stage_files_load_blocking(unsigned short stage, unsigned short map);
// leaves the HUD hidden and map_state at MAP_STATE_NONE
void scene_files_load_blocking(unsigned short scene);
// build an inactive stage of map_current with its pieces hidden. requires
// space, placements, reserves and rooms sections and a free stage slot. the
// slot limit goes unchecked. if no model is free the files stay resident
// without a stage
void stage_load_blocking(unsigned short map, unsigned short stage);
// restore saved placements in the other frame. MAP_NONE skips loading. leaves
// map_state at MAP_STATE_NONE
void other_map_load(unsigned short map);

// reassign units to rooms whose stage has their files or remove them. keep the
// player, attached units and items originally owned by the player
void stage_end_and_move_units(unsigned short stage);

#endif
