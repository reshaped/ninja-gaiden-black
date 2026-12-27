// the active lighting can blend between two sets in the loaded file
#ifndef LIGHTING_LIGHTING_H
#define LIGHTING_LIGHTING_H

struct LightGroup;
struct Vector;

// tilt below horizontal and turn from -z toward -x, both in 65536ths of a turn
struct DirectionalLight {
    int on;
    float color[3];
    int tilt;
    int turn;
};

#define LIGHTING_SET_LIGHTS 3

struct LightingSet {
    float ambient[3]; // red, green and blue, from 0 to 1
    struct DirectionalLight lights[LIGHTING_SET_LIGHTS];
};

// a set's number is its index in LightingFile's sets and in its unit_sets.
// at LIGHTING_SET_SECOND_HALF or more, its LIGHTING_SET_INDEX bits index
// sets_second_half and unit_sets_second_half instead
#define LIGHTING_SET_SECOND_HALF 0x10000000
#define LIGHTING_SET_INDEX 0xfffffff

// a loaded lighting file. unit_sets and unit_groups light the characters
// and the items. sets and groups light all else: the stage, its models and
// the objects
struct LightingFile {
    struct LightingSet *sets;
    struct LightingSet *sets_second_half;
    struct LightingSet *unit_sets;
    struct LightingSet *unit_sets_second_half;
    struct LightGroup *groups;
    struct LightGroup *unit_groups;
};

#define LIGHTING_NO_MOVE (-1)

// the sets in force and the move under way. those whose names begin with
// unit_ light the characters and the items
struct LightingState {
    struct LightingSet current;
    struct LightingSet unit_current;
    // lighting sets saved when one transition interrupted another
    struct LightingSet kept;
    struct LightingSet unit_kept;
    struct LightingFile *file; // nothing reads it
    struct LightingFile *move_file; // the file that move_number indexes
    short move_number; // the set moved to, or LIGHTING_NO_MOVE
    // the set the last move ended at, which a saved game keeps
    short reached;
    short move_steps; // the move's length
    short move_left; // the steps left of the move
    short move_from_kept; // 1 while the move starts from the kept sets
    // 1 when blending from the other map frame's lighting
    short move_from_other_map;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct LightingState lighting;
#ifdef __cplusplus
}
#endif
// 1 once lighting_load has taken a scene's file, until a scene puts
// lighting_saved back or lighting_start runs
extern unsigned char scene_lighting_loaded;
// the direction of the light that casts a scene's shadows, a unit vector in
// the world. in play, shadow/light.h's shadow_direction takes its place
extern struct Vector light_view_direction;

// scene lighting takes priority while scene_lighting_loaded is set. return null
// after the scene stops or when the selected map has no lighting
struct LightingFile *lighting_file(void);

// reset fog and shadow darkness. with a file loaded, reset the lighting sets
// and stop their transitions. cancel fades without switching to the sibling.
// release effect lights without notifying their effects and forget unit groups
void lighting_reset(void);
// at frame task startup, reset lighting but preserve shadow_volume_darkness.
// clear the scene file and all unit light rules and restore the default
// light_view_direction
void lighting_start(void);
// step the move, the light fades, the effect lights, the flickers and the
// units' light groups. nothing is stepped while the game is paused
void lighting_step(void);
// blend from the current lighting, interrupting any active move. ignored
// without a file. storing the set number in a short loses
// LIGHTING_SET_SECOND_HALF
//
// if light 0 is off in both sets, ambient colour jumps at the end instead of
// blending
void lighting_move_start(int number, int steps);
// start after switching map frames. use the previous frame's rotation for the
// starting lights
void lighting_move_start_from_other_map(int number, int steps);
// save lighting in lighting_saved, for the scene to put back. then put the
// first sets of the scene's file in force, with no move under way. a null file
// only saves
void lighting_load(struct LightingFile *file);

// convert offsets to pointers once per load. base is the lighting file address
// in a scene or the start of the sections in a map. a second call adds base
// again
void lighting_file_relocate(struct LightingFile *file, int base);
// tilt light_view_direction down from level by tilt, and turn it from -x
// toward +z by turn. both are in 65536ths of a turn, on the current map. it
// lasts until the chapter changes, when lighting_step puts the default back
void light_view_direction_set(int tilt, int turn);

#endif
