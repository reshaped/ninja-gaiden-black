// cutscene interpreter shared with scene.c
#ifndef SCENE_SCENE_H
#define SCENE_SCENE_H
#include "scene/blocks.h"
#include "unit/unit.h"

struct D3DTexture;
struct LightingState;

#define SCENE_TASK 2 // scene_task's index in tasks

#define SCENE_NONE 0xffff
// shared script IDs, named for the stage or character they control
#define SCENE_YASIKI_AYANE 3
#define SCENE_TLNA_06_SHADE 9
#define SCENE_TOMB_KASEK 0xc
#define SCENE_SUIRO_YOKU 0x13
// action_scene_files_load temporarily selects player set 0 for this scene.
// during playback, unit_kind_remap skips all replacements
#define PLAYER_SET_0_SCENE 0x19
#define SCENE_TLNB_05_TAIKE 0x27
#define SCENE_BOFF_BURST 0x2b
#define SCENE_MAKAI_21_SPRAYS 0x2c
#define SCENE_MAKAI_22_SPRAYS 0x2d
#define SCENE_MAKAI_22_FALL 0x2e
#define SCENE_MASA_SHADOW 0x3c
#define SCENE_MASA_SHADOW_OTHER 0x3f
#define SCENE_TLNB_FLAKES 0x43
#define SCENE_HELL_SPARKS 0x6b
#define SCENE_HELL_GLOWS 0x6c
#define SCENE_HELL_R_RYU 0x6d
#define SCENE_HELL_AYANE 0x88

// scene_is_playing includes pending starts and waits
#define SCENE_IDLE 0
#define SCENE_RUNNING 1
#define SCENE_WAITING 2
#define SCENE_STARTING (-1) // queued by scene_play

#define SCENE_SKIP_OFF 0
#define SCENE_SKIP_ON 1
// pressing Start during a file wait consumes the skip without jumping
#define SCENE_SKIP_PRESSED 2

#define SCENE_MADE_UNITS 64
#define SCENE_LOADS 30
#define SCENE_LOAD_NO_VALUE 0xffff // the value of a free SceneLoad

// scene_file_relocate converts nonzero block-relative offsets to pointers
struct SceneStagedPrograms {
    // null-terminated array of null-terminated label lists
    union {
        int labels_offset;
        unsigned char ***labels;
    };
    union {
        int points_offset;
        Vector *points; // shared by all programs
    };
};

// scene_start clears this list. only the add and remove routines read it
struct SceneMadeUnit {
    unsigned short family; // UNIT_NO_FAMILY in a free entry
    // item kinds use unit_kind_remap
    unsigned short kind;
    unsigned short number;
};

// load_list_fill_from_scene_loads converts these to SceneListEntry records
struct SceneLoad {
    unsigned char kind; // a SceneLoadKind, or SCENE_LOAD_END in a free entry
    unsigned char number;
    unsigned short value; // remapped kind for a unit
};

extern short scene_state;
// requested scene. starts at 0 and resets to SCENE_NONE on exit
extern unsigned short scene_index;
// SCENE_COMMAND_SOUND_BANK override. FILE_KEY_NONE uses the scene list
extern unsigned short scene_sound_bank_file;
extern unsigned short scene_skip;
extern short scene_wait_mode;
// set after a skip until map_step_end
extern unsigned char scene_skipped;
extern struct SceneMadeUnit scene_made_units[SCENE_MADE_UNITS];
// one item per character slot for SCENE_COMMAND_CHARACTER_MAKE
extern unsigned short scene_slot_items[8];
// SCENE_COMMAND_LOAD fills the first scene_load_count entries
extern struct SceneLoad scene_loads[SCENE_LOADS];
extern int scene_load_count;
// system_state.frame_count when the ripples flatten
extern int ripple_flatten_frame;
// default contact_off mask for units created during the scene
extern unsigned char unit_contact_off;
// system_state.vertical_blanks at the last SCENE_COMMAND_TIME_START
extern int scene_time_start;
// SCENE_COMMAND_MUSIC_HOLD suppresses sound cleanup and music restoration
extern int scene_restores_sound;
// outstanding shade fades. scene_end decrements even at zero
extern int scene_shade_fades;
// base address for text offsets in the command stream
extern unsigned short *scene_commands;
// step the unit onto the ground until the scene changes this setting
#define SCENE_GROUND_EACH_STEP 1
extern unsigned char scene_unit_grounding[UNITS];
// fallback distances for channel sounds, in world units. settings from
// SCENE_COMMAND_SOUND_SPACE persist after the scene ends
extern float sound_min_distance;
extern float sound_max_distance;
#define SOUND_MIN_DISTANCE_DEFAULT 9.0F
#define SOUND_MAX_DISTANCE_DEFAULT 50.0F
// shadow_scene_end restores the texture and both roll angles
extern struct D3DTexture *focus_shadow_texture_before_scene;
extern float focus_view_roll_before_scene;
extern float caster_view_roll_before_scene;
// saved by lighting_load for SCENE_COMMAND_LIGHTING
extern struct LightingState lighting_saved;
// suppress wind_reset until scene_end restores the wind
extern unsigned char wind_saved;
// @hack link: scene/scene.c holds scene_wait_action, scene_wait_kind and
// scene_wait_operand as C commons. moving their definitions to scene/scene.cpp
// changes the code of scene_wait_step
#ifdef __cplusplus
extern "C" {
#endif

// action ID from unit_move_action for SCENE_WAIT_ACTION
extern unsigned short scene_wait_action;
// character kind for SCENE_WAIT_ACTION. for SCENE_WAIT_LOADS,
// SCENE_WAIT_LOAD_QUEUE selects the full queue. other values select scene_loads
extern unsigned short scene_wait_kind;
// character number, file owner or stage ID, depending on SceneWaitMode
extern unsigned short scene_wait_operand;
// active scene, or SCENE_NONE until scene_task starts
extern unsigned short scene_current;
// counted steps, excluding pauses and file waits. clearing the step counter
// takes effect on the next counted step. scene_end sets this to zero
extern unsigned int scene_clock;
#ifdef __cplusplus
}
#endif

// schedule a scene on the next task step. indices >= scene_count are ignored.
// the script must be in a kept file block when the task starts
void scene_play(unsigned short index);
int scene_is_playing(void);
// close the scene, screen effects, text boxes and sprite animations. cancels
// all queued reads even when no scene is active
void scene_close(void);
// requests 60 fps and leaves frame_steps at 1. file waits use menus_out
// to suspend play without stopping the interpreter
void scene_task(void);
// stop camera shake, waves, effects and drops. restore shadows and wind.
// unless SCENE_COMMAND_MUSIC_HOLD ran, stop sounds and restore music and
// reverb. clear both load lists but leave scene-created units in play
void scene_end(void);
// replace load_list with the files in scene_loads
void load_list_fill_from_scene_loads(void);
// map a SceneLoadKind to its UnitFamily, or return UNIT_NO_FAMILY
unsigned char scene_kind_family(unsigned short kind);
// return the requested SceneBlock or null if absent or unloaded. call only
// in SCENE_RUNNING or SCENE_WAITING. otherwise the file pointer can be stale
void *scene_block(unsigned short key);
// apply unit_kind_remap before searching. return UNITS on failure
int scene_unit_find(unsigned short family, unsigned short kind, int number);
// record the new unit if space remains
void scene_made_unit_add(unsigned short family, unsigned short kind,
                         unsigned short number);
// remove by recorded kind
void scene_made_unit_remove(unsigned short family, unsigned short kind,
                            unsigned short number);

#endif
