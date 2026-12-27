// a scene list names the files to load. a scene place specifies the map and
// stage for playback
#ifndef SCENE_LIST_H
#define SCENE_LIST_H
#include "file/load.h"
#include "map/load_list.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// types of entries in a scene list. a row selects a set of files for a unit
// kind or stage (file/rows.h)
enum SceneLoadKind {
    SCENE_LOAD_SCRIPT, // the scene's own file, of its commands and blocks
    SCENE_LOAD_CHARACTER, // a row of a character kind's files
    SCENE_LOAD_OBJECT, // a row of an object kind's files
    SCENE_LOAD_ITEM, // a row of an item kind's files
    SCENE_LOAD_STAGE, // a row of a stage's files
    SCENE_LOAD_FILE,
    SCENE_LOAD_CAMERA_PATHS, // a file of camera paths and scripts
    SCENE_LOAD_SOUND_BANK,
    SCENE_LOAD_END, // the end of a list
    SCENE_LOAD_ITEM_KEY // SCENE_LOAD_ITEM, for an item the player gets too
};

#define SCENE_LISTS 140 // the scenes that have a list and a place

struct SceneListEntry {
    unsigned short kind; // a SceneLoadKind
    unsigned short value; // the file, the unit's kind, or the stage
    unsigned char number; // the row, or ROW_CHOSEN
    char pad_5;
};

// exclusive upper bound for scene indices
extern int scene_count;
#define SCENES_IN_PLAY 139 // scene_count from the start of play on
extern struct SceneListEntry *scene_lists[SCENE_LISTS];
// sound bank files available to SCENE_COMMAND_SOUND_BANK in each scene
extern unsigned short *scene_sound_bank_files[SCENE_LISTS];

// add the files named by entry to load_list. for unit types, unit_kind_remap
// selects the files for entry->value
//
// @hack link: plain inline leaves calls to scene_list_entry_add in
// load_list_fill_from_scene_loads and load_list_add_scene_files. the original
// inlines both calls
//
// @hack redundant: for ROW_CHOSEN, load_list_add_stage_row has the same effect
// as load_list_add_stage_row_at with entry->number
__forceinline void scene_list_entry_add(const SceneListEntry *entry)
{
    switch (entry->kind) {
    case SCENE_LOAD_CHARACTER:
        file_list_add_kind_row(&load_list, UNIT_CHARACTER,
                               unit_kind_remap(UNIT_CHARACTER, entry->value),
                               entry->number);
        break;
    case SCENE_LOAD_OBJECT:
        file_list_add_kind_row(&load_list, UNIT_OBJECT,
                               unit_kind_remap(UNIT_OBJECT, entry->value),
                               entry->number);
        break;
    case SCENE_LOAD_ITEM:
    case SCENE_LOAD_ITEM_KEY:
        file_list_add_kind_row(&load_list, UNIT_ITEM,
                               unit_kind_remap(UNIT_ITEM, entry->value),
                               entry->number);
        break;
    case SCENE_LOAD_STAGE: {
        int trail = stage_row_trail(entry->value);
        if (entry->number == ROW_CHOSEN) {
            load_list_add_stage_row(entry->value, trail);
        } else {
            load_list_add_stage_row_at(entry->value, trail, entry->number);
        }
        break;
    }
    case SCENE_LOAD_SCRIPT:
    case SCENE_LOAD_FILE:
    case SCENE_LOAD_CAMERA_PATHS:
    case SCENE_LOAD_SOUND_BANK:
        load_list_add(entry->value);
        break;
    }
}

// start with an empty load_list. SCENE_LOAD_ITEM_KEY entries set pending items
// for player slots 0, 1 and 2. reload the pending items in slots 0, 1, 2 and 7,
// skipping empty slots. each reload clears load_list, leaving only the files
// for the last occupied slot.
//
// then append the scene files except for the script, camera paths and sound
// bank. load_list_add_scene_files handles those separately
void load_list_add_scene_units(int scene);
// add to load_list the files of scene's script, camera paths and sound bank
void load_list_add_scene_files(int scene);
// write the map, stage and loading options for the scene. for scenes on the
// player's current stage, set *map to MAP_NONE and *stage to STAGE_ID_NONE.
//
// *with_characters, *with_objects and *with_items select which families to load
// (1 to include, 0 to omit). *reserve is a byte count or STAGE_FILE_RESERVE
// (scene/loads.h). callers ignore *unused
void scene_place_get(int scene, unsigned short *map, unsigned short *stage,
                     unsigned char *with_characters,
                     unsigned char *with_objects, unsigned char *with_items,
                     unsigned char *unused, int *reserve);
// the file of scene's SCENE_LOAD_SCRIPT entry, or FILE_KEY_NONE without one
unsigned short scene_script_file(int scene);
// return the scene's sound bank, or null if the file is missing from the kept
// blocks. call only during a scene with a sound bank. without a bank the file
// key is undefined, and without a scene the lookup can read past scene_lists
struct SoundBank *scene_sound_bank(void);

#endif
