#include <d3d8types.h>
#include <math.h>
#include "camera/view.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/file.h"
#include "math/float.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/state_cache.h"
#include "scene/scene.h"

void fog_change_begin(void);
void fog_change_step(void);
void fog_change_cut_across_modes(void);
void fog_flash_update(void);
int fog_flash_step(void);
void fog_flash_fogs_set(void);
// update density and end distance only for exponential fog
void fog_set_density(float density);

// the share of the light an exponential fog lets through at its end
#define FOG_END_LIGHT 0.01F
// the end of an exponential fog of density 0
#define FOG_END_CLEAR 65535.0F
#define ALPHA_OPAQUE 255.0F

// distance at which the fraction of light passing through exponential fog falls
// to FOG_END_LIGHT
inline float fog_reach(int mode, float density)
{
    if (density == 0.0F) {
        return FOG_END_CLEAR;
    }
    // @hack type: thickness takes double where float also fits
    double thickness = -log(FOG_END_LIGHT);
    if (mode == D3DFOG_EXP) {
        return (float)thickness / density;
    }
    return (float)sqrt(thickness) / density;
}

inline void fog_reach_set(Fog *fog)
{
    fog->start = 0.0F;
    fog->end = fog_reach(fog->mode, fog->density);
}

static inline FogFile *scene_fog_file(void)
{
    FogFile *file = 0;
    if (scene_is_playing()) {
        file = (FogFile *)scene_block(SCENE_BLOCK_FOG);
    }
    return file;
}

static inline FogFile *fog_file(void)
{
    if (scene_current != SCENE_NONE && scene_fog_loaded) {
        return scene_fog_file();
    }
    return (FogFile *)map_sections[MAP_SECTION_FOG];
}

// fog at the start of the flash, restored as the flash fades
Fog fog_before_flash;

// fog_state as the last flash began, which comes back whole as it ends
FogState fog_state_before_flash;

// 1 from fog_flash_ask until the flash starts
unsigned char fog_flash_asked;

// 1 from the step a flash starts until the step it ends
unsigned char fog_flash_running;

int fog_change_asked_steps;

Fog fog_flash_fog;

FogFile fog_flash_file;

// the fog in force as the last change that fog_change_ask asked for began
Fog fog_change_from;

int fog_clear_asked;

// 1 from fog_change_ask until the change starts
int fog_change_asked;

struct FogState fog_state_saved;

int fog_change_asked_number;

int fog_clear_wanted;

unsigned char scene_fog_loaded;

FogFile *fog_change_asked_file;

// the flash asked for or running
FogFlash fog_flash;

unsigned char scene_lighting_loaded;

// 1 to clear the screen to the fog's colour, 0 to black
int fog_clears_screen;

Fog fog_device;

float fog_visibility(const Vector *point)
{
    Fog fog = fog_current();
    float distance = vector_distance_inline(&camera.position, point);
    if (fog.start >= distance) {
        return 1.0F;
    }
    if (distance >= fog.end) {
        return 0.0F;
    }
    return (distance - fog.start) / (fog.start - fog.end) + 1.0F;
}

void fog_reset(void)
{
    FogFile *file = fog_file();
    if (file && file->fogs) {
        fog_state.current = *file->fogs;
        fog_state.change_file = file;
        fog_state.file_in_use = file;
    } else {
        fog_state.current.mode = D3DFOG_LINEAR;
        fog_state.current.start = 0.0F;
        fog_state.current.end = 100.0F;
        fog_state.current.color[0] = 0.0F;
        fog_state.current.color[1] = 0.0F;
        fog_state.current.color[2] = 0.0F;
        fog_state.current.density = 0.0F;
        fog_state.change_file = 0;
        fog_state.file_in_use = 0;
    }
    fog_state.change_number = FOG_NO_CHANGE;
    fog_state.reached = 0;
    fog_state.steps = 0;
    fog_state.left = 0;
    fog_state.from_kept = 0;
    fog_set(&fog_state.current);
    fog_apply();
    fog_change_asked = 0;
    fog_flash_running = 0;
    fog_flash_asked = 0;
    scene_fog_loaded = 0;
    fog_clear_asked = 0;
    fog_flash_file.fogs = &fog_flash_fog;
    fog_flash_file.fogs_second_half = &fog_before_flash;
}

void fog_step(void)
{
    FogFile *file = fog_file();
    if (file) {
        fog_flash_update();
        fog_change_begin();
        fog_change_step();
        if (fog_state.change_number == FOG_NO_CHANGE) {
            fog_state.file_in_use = file;
        }
    }
    if (scene_current != SCENE_NONE && scene_fog_loaded) {
        fog_clears_screen = 1;
    } else {
        fog_clears_screen = fog_clear_asked ? fog_clear_wanted : 0;
        fog_clear_asked = 0;
    }
    fog_set(&fog_state.current);
    fog_apply();
}

void fog_change_ask(int number, int steps)
{
    FogFile *file = fog_file();
    if (file) {
        fog_change_asked = 1;
        fog_change_asked_number = number;
        fog_change_asked_steps = steps;
        fog_change_asked_file = file;
    }
}

void fog_change_begin(void)
{
    if (fog_change_asked && !fog_flash_running) {
        // a change that breaks off another blends from where that one stands
        if (fog_state.change_number >= 0) {
            fog_state.kept = fog_state.current;
            fog_state.from_kept = 1;
        }
        fog_state.change_number = fog_change_asked_number;
        fog_state.left = fog_change_asked_steps;
        fog_state.steps = fog_change_asked_steps;
        fog_state.change_file = fog_change_asked_file;
        fog_change_cut_across_modes();
        fog_change_from = fog_state.current;
        fog_change_asked = 0;
    }
}

void fog_change_step(void)
{
    Fog *from = &fog_change_from;
    FogState *state = &fog_state;
    Fog *current = &state->current;
    if (state->change_number == FOG_NO_CHANGE) {
        return;
    }
    int index = state->change_number & FOG_INDEX;
    short left = state->left;
    float from_share;
    float to_share;
    if (state->steps) {
        from_share = (float)left / (float)state->steps;
        to_share = 1.0F - from_share;
    } else {
        from_share = 0.0F;
        to_share = 1.0F;
    }
    Fog *to;
    if (state->change_number >= FOG_SECOND_HALF) {
        to = &state->change_file->fogs_second_half[index];
    } else {
        to = &state->change_file->fogs[index];
    }
    if (state->from_kept == 1) {
        from = &state->kept;
    }
    current->color[0] = from->color[0] * from_share + to_share * to->color[0];
    current->color[1] = from->color[1] * from_share + to_share * to->color[1];
    current->color[2] = from->color[2] * from_share + to_share * to->color[2];
    current->start = from->start * from_share + to_share * to->start;
    current->end = from->end * from_share + to_share * to->end;
    current->density = from->density * from_share + to_share * to->density;
    if (world_paused) {
        return;
    }
    if (left == 0) {
        state->reached = state->change_number;
        current->mode = to->mode;
        state->from_kept = 0;
        state->change_number = FOG_NO_CHANGE;
    } else {
        state->left--;
    }
}

// a mode change replaces the fog on the first step. pausing defers only the new
// mode until play resumes
void fog_change_cut_across_modes(void)
{
    Fog *to;
    int index = fog_state.change_number & FOG_INDEX;
    if (fog_state.change_number >= FOG_SECOND_HALF) {
        to = &fog_state.change_file->fogs_second_half[index];
    } else {
        to = &fog_state.change_file->fogs[index];
    }
    if (fog_state.current.mode != to->mode) {
        fog_state.steps = fog_state.left = 0;
    }
}

void fog_load(FogFile *file)
{
    fog_state_saved = fog_state;
    scene_fog_loaded = 1;
    if (file) {
        fog_state.current = *file->fogs;
        fog_state.change_number = FOG_NO_CHANGE;
        fog_state.reached = 0;
        fog_state.steps = 0;
        fog_state.left = 0;
        fog_state.from_kept = 0;
        fog_state.change_file = file;
        fog_state.file_in_use = file;
    }
}

void fog_flash_update(void)
{
    unsigned char asked = fog_flash_asked;
    if (asked) {
        fog_flash_running = 1;
        fog_flash_fogs_set();
    } else if (!fog_flash_running) {
        return;
    }
    if (fog_flash_step()) {
        fog_flash_running = 0;
    }
    if (asked) {
        fog_flash_asked = 0;
    }
}

// the numbers of fog_flash_file's two fogs
#define FOG_FLASH_FOG_NUMBER 0
#define FOG_BEFORE_FLASH_NUMBER FOG_SECOND_HALF

// step the flash, which starts here while fog_flash_asked is still 1. return
// 1 on the step it ends
int fog_flash_step(void)
{
    int result = 0;
    if (fog_flash_asked) {
        fog_state_before_flash = fog_state;
        if (fog_state.change_number >= 0) {
            fog_state.kept = fog_state.current;
            fog_state.from_kept = 1;
        }
        // @bug logic: neither transition updates fog_change_from. with
        // from_kept clear the fog jumps to the last change's starting value.
        // this affects flashes outside a change and returns from a fully
        // reached target. with from_kept still set, after a one-step hold, the
        // return starts at the fog it goes back to and the flash cuts off
        fog_state.change_number = FOG_FLASH_FOG_NUMBER;
        fog_state.left = fog_flash.in;
        fog_state.steps = fog_flash.in;
        fog_state.change_file = &fog_flash_file;
    }
    if (!world_paused) {
        if (fog_flash.in > 0) {
            fog_flash.in--;
        } else if (fog_flash.hold > 0) {
            // @bug logic: a zero hold skips the return transition. the previous
            // fog snaps back when out reaches zero
            //
            // @bug logic: hold counts down on arrival. reaching zero starts the
            // return before fog_change_step, shortening the hold by one step. a
            // one-step hold never reaches the target fog
            if (--fog_flash.hold == 0) {
                fog_state.change_number = FOG_BEFORE_FLASH_NUMBER;
                fog_state.left = fog_flash.out;
                fog_state.steps = fog_flash.out;
                fog_state.file_in_use = &fog_flash_file;
                fog_state.change_file = &fog_flash_file;
            }
        } else if (fog_flash.out > 0) {
            // @bug logic: the flash ends only as out runs down to 0, so a
            // flash of out 0 never ends. no change or flash then starts until
            // fog_reset
            if (--fog_flash.out == 0) {
                fog_state = fog_state_before_flash;
                result = 1;
            }
        }
    }
    return result;
}

void fog_flash_fogs_set(void)
{
    fog_flash_fog.color[0] = fog_flash.color[0];
    fog_flash_fog.color[1] = fog_flash.color[1];
    fog_flash_fog.color[2] = fog_flash.color[2];
    fog_flash_fog.color[3] = ALPHA_OPAQUE;
    fog_flash_fog.mode = fog_state.current.mode;
    fog_flash_fog.start = fog_flash.start;
    fog_flash_fog.end = fog_flash.end;
    if (fog_state.current.mode == D3DFOG_EXP) {
        fog_flash_fog.density = fog_flash.density_exp;
    } else {
        fog_flash_fog.density = fog_flash.density_exp2;
    }
    fog_before_flash = fog_state.current;
}

void fog_flash_ask(const FogFlash *flash)
{
    if (fog_flash_running) {
        return;
    }
    if (!fog_flash_asked) {
        fog_flash = *flash;
        fog_flash_asked = 1;
        return;
    }
    if ((fog_flash.yields == 1 && flash->yields == 0) ||
        (fog_flash.yields == flash->yields &&
         fog_flash.priority < flash->priority)) {
        fog_flash = *flash;
    }
}

static inline LightingFile *scene_lighting_file(void)
{
    LightingFile *file = 0;
    if (scene_is_playing()) {
        file = (LightingFile *)scene_block(SCENE_BLOCK_LIGHTING);
    }
    return file;
}

LightingFile *lighting_file(void)
{
    if (scene_current != SCENE_NONE && scene_lighting_loaded) {
        return scene_lighting_file();
    }
    return (LightingFile *)map_sections[MAP_SECTION_LIGHTING];
}

void fog_set_defaults(void)
{
    fog_clears_screen = 0;
    fog_device.mode = D3DFOG_LINEAR;
    fog_device.color[0] = 0.0F;
    fog_device.color[1] = 0.0F;
    fog_device.color[2] = 0.0F;
    fog_device.color[3] = ALPHA_OPAQUE;
    fog_device.start = 10.0F;
    fog_device.end = 100.0F;
    // fog_device is linear here, so the call changes nothing
    fog_set_density(0.0F);
    fog_apply();
}

void fog_apply(void)
{
    // @hack type: black is a Vector instead of a float[4]
    Vector black = {0.0F, 0.0F, 0.0F, ALPHA_OPAQUE};
    if (fog_device.mode == D3DFOG_NONE) {
        render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
        return;
    }
    if (fog_device.mode == D3DFOG_EXP || fog_device.mode == D3DFOG_EXP2) {
        fog_reach_set(&fog_device);
    }
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE, fog_device.mode);
    const float *fog_color = fog_device.color;
    unsigned int color = color_pack(fog_color);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, color);
    render_state_set_cached_inline(D3DRS_FOGSTART,
                                   float_bits(fog_device.start));
    render_state_set_cached_inline(D3DRS_FOGEND, float_bits(fog_device.end));
    render_state_set_cached_inline(D3DRS_FOGDENSITY,
                                   float_bits(fog_device.density));
    const float *clear = &black.x;
    if (fog_clears_screen) {
        clear = fog_color;
    }
    clear_color_set(clear);
}

void fog_set(Fog *fog)
{
    fog_device = *fog;
    if (fog->mode == D3DFOG_EXP || fog->mode == D3DFOG_EXP2) {
        fog_reach_set(&fog_device);
        fog->start = fog_device.start;
        fog->end = fog_device.end;
    }
}

void fog_set_density(float density)
{
    if (fog_device.mode == D3DFOG_EXP || fog_device.mode == D3DFOG_EXP2) {
        fog_device.density = density;
        fog_device.end = fog_reach(fog_device.mode, density);
    }
}
