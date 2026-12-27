// fog transitions blend presets from the active fog file. effects can briefly
// override them
#ifndef LIGHTING_FOG_H
#define LIGHTING_FOG_H

#ifdef __cplusplus
#include <d3d8types.h>

#include "render/color.h"
#include "render/state_cache.h"
#endif

struct PassStates;
struct Vector;

struct Fog {
    float color[4]; // red, green, blue and alpha, from 0 to 255
    int mode; // a D3DFOGMODE
    // camera distances for the start and end of linear fog. fog_set derives
    // both from density for exponential fog
    float start;
    float end;
    float density;
};

// a fog's number is its index in FogFile's fogs. at FOG_SECOND_HALF or more,
// its FOG_INDEX bits index fogs_second_half instead
#define FOG_SECOND_HALF 0x1000
#define FOG_INDEX 0xfff

// use MAP_SECTION_FOG by default. a current scene with scene_fog_loaded set
// supplies its own file while playing and null otherwise
struct FogFile {
    struct Fog *fogs;
    struct Fog *fogs_second_half;
};

#define FOG_NO_CHANGE (-1)

// the fog in force and the change under way
struct FogState {
    struct Fog current; // the fog in force
    // the fog in force when a change or a flash last broke off a change
    struct Fog kept;
    short change_number; // the fog changed to, or FOG_NO_CHANGE
    // the fog the last change ended at, which a saved game keeps
    short reached;
    short steps; // the change's length
    short left; // the steps left of the change
    // 1 starts from kept. 0 reuses the last fog change's starting value
    short from_kept;
    char pad_4a[2];
    struct FogFile *file_in_use; // nothing reads it
    struct FogFile *change_file; // the file that change_number indexes
};

// keep the active fog mode. blend in over in steps, hold for hold - 1, then
// blend back over out steps
//
// the way back doesn't start from the flash's fog, so its first step drops the
// flash. hold 1 turns back just short of the target. hold 0 snaps back after
// out steps. out 0 blocks further changes and flashes until fog_reset
struct FogFlash {
    unsigned char color[3]; // red, green and blue
    // a pending flash with yields set gives way to any flash with yields clear
    unsigned char yields;
    float start;
    float end;
    float density_exp; // density in D3DFOG_EXP mode
    float density_exp2; // density in all other modes
    unsigned short in;
    unsigned short hold;
    unsigned short out;
    // equal yields requires a higher priority to replace a pending flash
    unsigned char priority;
    char pad_1b;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct FogState fog_state;
#ifdef __cplusplus
}
#endif
// fog_state as the last fog_load found it, which a scene puts back
extern struct FogState fog_state_saved;
// 1 from fog_load until fog_reset or a scene putting fog_state_saved back
extern unsigned char scene_fog_loaded;

// set fog_clear_asked and fog_clear_wanted every step to clear the screen to
// the fog colour. fog_step resets fog_clear_asked. scenes with scene_fog_loaded
// set always use the fog colour
extern int fog_clear_asked;
extern int fog_clear_wanted;

#ifdef __cplusplus
inline Fog fog_current(void)
{
    return fog_state.current;
}

// apply the device fog settings without changing whether fog is enabled
//
// @hack link: __forceinline in place of inline expands this call in all four
// stage piece fog setters
__forceinline void fog_states_set(const Fog *fog)
{
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE, fog->mode);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, color_pack(fog->color));
    // @hack spelling: each float's bits are read through a cast pointer instead
    // of float_bits
    render_state_set_cached_inline(D3DRS_FOGSTART,
                                   *(unsigned int *)&fog->start);
    render_state_set_cached_inline(D3DRS_FOGEND, *(unsigned int *)&fog->end);
    render_state_set_cached_inline(D3DRS_FOGDENSITY,
                                   *(unsigned int *)&fog->density);
}
#endif

// return how much of point shows through the fog in force. it is 1 up to the
// fog's start, and falls in a line to 0 at its end. the fog's mode makes no
// difference
float fog_visibility(const struct Vector *point);
// make the first fog of the file in use the fog in force, and give it to the
// device. a change or a flash asked for or under way is dropped. without a
// file, or with no fogs in it, the fog is black, and linear from 0 to 100
void fog_reset(void);
// advance the flash and transition if a fog file is active. apply the current
// fog and screen clear colour
void fog_step(void);
// the next fog_step outside a flash starts at the current fog, interrupting any
// active change. a mode change takes one step. ignored without a fog file
void fog_change_ask(int number, int steps);
// save fog_state in fog_state_saved, then make the first fog of a scene's file
// the fog in force. a null file leaves the fog as it is, though
// scene_fog_loaded still becomes 1
void fog_load(struct FogFile *file);
// queue a copy for the next fog_step. yields and priority decide whether it can
// replace a pending flash. ignore requests during a flash
//
// either transition can jump back to the last change's starting fog. during a
// change only the return can jump, after a hold of at least two steps
void fog_flash_ask(const struct FogFlash *flash);
// give the device a black linear fog from 10 to 100, and make the screen's
// clear colour black. fog_state is unchanged, and the next fog_step gives the
// device its fog again
void fog_set_defaults(void);
// give the device the fog that fog_set or fog_set_defaults left, and the
// screen's clear colour. a fog of D3DFOG_NONE only turns fog off
void fog_apply(void);
// take a copy of *fog for fog_apply to give the device. in *fog and in the
// copy, an exponential fog's start becomes 0. its end becomes the distance at
// which 1% of the light comes through
void fog_set(struct Fog *fog);

// queue three commands to select the map fog, enable it and restore the
// previous settings after drawing. fog stays enabled even without a fog file
//
// a full pool skips the request, but one or two remaining command slots allow a
// write past the end
void stage_fog_queue(struct PassStates **list, int index);

#endif
