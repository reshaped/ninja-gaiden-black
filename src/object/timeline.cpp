// TIMELINE_MOVE plays eight overlapping effects. the move's step counter times
// the intro, waver, cut, spin, counterspin, flash, late nodes and glow. the
// intro runs through SHOW_INTRO_LAST. the rest begin by SHOW_PEAK and most fade
// out between SHOW_FALL and SHOW_END
//
// fade starts at 1 and drops as the effect appears. level drops as it
// disappears. alpha is (1 - fade) * level, multiplied by any flicker or wave.
// the intro has no level, and only its nodes and the third mesh at each depth
// flicker. the late nodes use level alone. the glow uses glow_in and glow_out

#include <math.h>
#include "camera/view.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "system/compiler.h"
#include "system/main.h"
#include "unit/unit.h"
#include "object/timeline/values.inc"

#define TIMELINE_MOVE 2
// the show's moments, in steps of the move
#define SHOW_INTRO_LAST 240
#define SHOW_INTRO_END (SHOW_INTRO_LAST + 1)
#define SHOW_PEAK 631
#define SHOW_FALL 861
#define SHOW_END 1031

// where in the world most pieces stand
#define SHOW_X (-58.0F)
#define SHOW_Y (-12.2F)
#define SHOW_Z 48.75F
#define SHOW_TILT 0.003F // about x, in radians

// first index of each run of meshes. the counterspin's two are apart
#define INTRO_MESHES_0 8 // three at INTRO_Z_0
#define INTRO_MESHES_1 3 // three at INTRO_Z_1
#define WAVER_MESHES 11 // two
#define SPIN_MESH 15
#define COUNTERSPIN_MESH_0 16
#define COUNTERSPIN_MESH_1 13
#define FLASH_MESH 14

// one slot per node. each piece occupies consecutive slots
#define TIMELINE_SLOTS 9
#define LATE_SLOT 0
#define FLASH_SLOT 2
#define CUT_SLOT 5
#define INTRO_SLOT 7

struct TimelineSlot {
    Matrix matrix;
    ModelNode *node; // null where the take could not add it
    char pad_44[0xc];
};

extern const int timeline_slot_meshes[TIMELINE_SLOTS] = {
#include "object/timeline/timeline_slot_meshes.inc"
};

// nothing reads these two, which match the intro's places, a quarter turn in
// radians and four of the intro's factors
extern const Vector unread_intro_places[2] = {
#include "object/timeline/unread_intro_places.inc"
};
extern const float unread_intro_factors[5] = {
#include "object/timeline/unread_intro_factors.inc"
};

// nothing reads these two, which match the waver's places, a quarter turn in
// radians, SHOW_TILT and six of the waver's factors
extern const Vector unread_waver_places[2] = {
#include "object/timeline/unread_waver_places.inc"
};
extern const float unread_waver_factors[8] = {
#include "object/timeline/unread_waver_factors.inc"
};

// where in the world the intro's two nodes stand
Vector intro_slot_8_place = {
#include "object/timeline/intro_slot_8_place.inc"
};
Vector intro_slot_7_place = {
#include "object/timeline/intro_slot_7_place.inc"
};

short unread_4461f0 = TIMELINE_UNREAD_INITIAL;

float waver_wave_0; // nothing reads it
float waver_level;
float timeline_flicker; // a new share from 0 to 1 on every other frame
float glow_width; // the glow's scale along x and y
float intro_flicker;
float flash_level;
float cut_fade;
float glow_out; // from 1 to 0 as the glow goes out
float spin_angle; // about y, in radians
float late_level;
float glow_flicker_0;
float counterspin_angle; // about y, in radians
float waver_fade;
float glow_in; // from 0 to 1 as the glow comes in
float intro_fade_9;
float spin_fade;
float intro_fade_10;
float intro_fade_8;
float counterspin_fade;
float waver_size; // its scale along x and z
float waver_wave_1;
TimelineSlot timeline_slots[TIMELINE_SLOTS];
float waver_flicker;
float flash_narrowing; // the flash's scale along x and z is 1 less this
float counterspin_level;
float cut_level;
float flash_fade;
float spin_level;
float glow_flicker_1;

void timeline_draw(int index);
void timeline_flicker_step(int index);
void timeline_intro_step(int index);
void timeline_intro_queue(int index);
void timeline_waver_step(int index);
void timeline_waver_queue(int index);
void timeline_cut_step(int index);
void timeline_cut_queue(int index);
void timeline_spin_step(int index);
void timeline_spin_queue(int index);
void timeline_counterspin_step(int index);
void timeline_counterspin_queue(int index);
void timeline_flash_step(int index);
void timeline_flash_queue(int index);
void timeline_late_step(int index);
void timeline_late_queue(int index);
void timeline_glow_step(int index);
void timeline_glow_queue(int index);

static inline void timeline_node_queue(Model *model, ModelNode *node)
{
    PassStates **list = &node->states;
    TextureAnimationsOwner *animations = node->animations;
    texture_animations_queue(list, animations);
    ModelNode *queued = node;
    int group = DRAW_GROUP_FRAME;
    node_mesh_queue(model, queued, group);
}

// @bug memory: this and the queues read through a node that can be null
static inline void timeline_slot_tick(int slot)
{
    if (timeline_slots[slot].node->animations) {
        texture_animations_tick(timeline_slots[slot].node->animations);
    }
}

// @hack spelling: the loop steps slot beside i instead of indexing
// timeline_slots[i], and writes out model_node_add
int *timeline_feature_take(int index, int *feature)
{
    Model *model = units[index].model;
    TimelineSlot *slot = timeline_slots;
    for (unsigned int i = 0; i < TIMELINE_SLOTS; i++, slot++) {
        ModelNode *node =
            node_add(model->file, &model->nodes, timeline_slot_meshes[i]);
        if (node) {
            node->states = 0;
            node->matrix = &slot->matrix;
            node->alpha = 1.0F;
        }
        slot->node = node;
    }
    return feature + FEATURE_WORDS;
}

int *timeline_feature_release(int index, int *feature)
{
    Model *model = units[index].model;
    TimelineSlot *slot = timeline_slots;
    for (int i = 0; i < TIMELINE_SLOTS; i++, slot++) {
        if (slot->node) {
            model_node_remove(model, slot->node);
            slot->node = 0;
        }
    }
    return feature + FEATURE_WORDS;
}

int *timeline_feature_queue(int index, int *feature)
{
    if (units[index].move == TIMELINE_MOVE) {
        if (!world_paused) {
            timeline_flicker_step(index);
            timeline_intro_step(index);
            timeline_waver_step(index);
            timeline_cut_step(index);
            timeline_spin_step(index);
            timeline_counterspin_step(index);
            timeline_flash_step(index);
            timeline_late_step(index);
            timeline_glow_step(index);
        }
        timeline_intro_queue(index);
        DrawItem item;
        item.argument = index;
        item.function = DRAW_CALLBACK(timeline_draw);
        item.key.order = 0;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FIRST);
    }
    return feature + FEATURE_WORDS;
}

void timeline_draw(int index)
{
    timeline_waver_queue(index);
    timeline_cut_queue(index);
    timeline_spin_queue(index);
    timeline_counterspin_queue(index);
    timeline_flash_queue(index);
    timeline_late_queue(index);
    timeline_glow_queue(index);
}

void timeline_flicker_step(int index)
{
    if (object_states[units[index].record].move_steps == 0) {
        timeline_flicker = 1.0F;
    }
    if (system_state.frame_count & 1) {
        timeline_flicker = random_fraction();
    }
}

// the steps from which the intro's fades fall, each named for the mesh it fades
// at INTRO_Z_0, and the share of each kept a step
#define INTRO_IN_8 60
#define INTRO_IN_9 80
#define INTRO_IN_10 120
#define INTRO_KEEP_8 0.995F
#define INTRO_KEEP_9 0.995F
#define INTRO_KEEP_10 0.997F

void timeline_intro_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    // @hack redundant: the three tests below also set every fade to 1 on step 0
    if (steps == 0) {
        intro_fade_9 = 1.0F;
        intro_fade_10 = 1.0F;
        intro_fade_8 = 1.0F;
    } else if (steps > SHOW_INTRO_LAST) {
        return;
    }
    if (steps < INTRO_IN_8) {
        intro_fade_8 = 1.0F;
    } else {
        intro_fade_8 *= INTRO_KEEP_8;
    }
    if (steps < INTRO_IN_9) {
        intro_fade_9 = 1.0F;
    } else {
        intro_fade_9 *= INTRO_KEEP_9;
    }
    if (steps < INTRO_IN_10) {
        intro_fade_10 = 1.0F;
    } else {
        intro_fade_10 *= INTRO_KEEP_10;
    }
    float half = timeline_flicker * 0.5F;
    intro_flicker = 1.0F - half * half;
    timeline_slot_tick(INTRO_SLOT);
    timeline_slot_tick(INTRO_SLOT + 1);
}

// where in the world the intro's meshes stand
#define INTRO_X (-74.9F)
#define INTRO_Y (-8.65F)
#define INTRO_Z_0 49.36F
#define INTRO_Z_1 48.16F

void timeline_intro_queue(int index)
{
    Model *model = units[index].model;
    if (object_states[units[index].record].move_steps > SHOW_INTRO_LAST) {
        return;
    }
    __declspec(align(16)) Matrix matrix;
    matrix_base_get(&matrix);
    matrix_translate_xyz_in(INTRO_X, INTRO_Y, INTRO_Z_0, &matrix);
    matrix_rotate_y_angle_in(&matrix, ANGLE_QUARTER_TURN);
    mesh_queue(model, 0, INTRO_MESHES_0, &matrix, 1.0F - intro_fade_8,
               DRAW_GROUP_FRAME);
    mesh_queue(model, 0, INTRO_MESHES_0 + 1, &matrix, 1.0F - intro_fade_9,
               DRAW_GROUP_FRAME);
    mesh_queue(model, 0, INTRO_MESHES_0 + 2, &matrix,
               (1.0F - intro_fade_10) * intro_flicker, DRAW_GROUP_FRAME);
    matrix_base_get(&matrix);
    matrix_translate_xyz_in(INTRO_X, INTRO_Y, INTRO_Z_1, &matrix);
    matrix_rotate_y_angle_in(&matrix, ANGLE_QUARTER_TURN);
    mesh_queue(model, 0, INTRO_MESHES_1, &matrix, 1.0F - intro_fade_8,
               DRAW_GROUP_FRAME);
    mesh_queue(model, 0, INTRO_MESHES_1 + 1, &matrix, 1.0F - intro_fade_9,
               DRAW_GROUP_FRAME);
    mesh_queue(model, 0, INTRO_MESHES_1 + 2, &matrix,
               (1.0F - intro_fade_10) * intro_flicker, DRAW_GROUP_FRAME);
    float alpha = (1.0F - intro_fade_8) * intro_flicker;
    TimelineSlot *slot = &timeline_slots[INTRO_SLOT + 1];
    ModelNode *node = slot->node;
    node->alpha = alpha;
    matrix_base_get(node->matrix);
    matrix_translate_xyz_in_grouped(intro_slot_8_place.x, intro_slot_8_place.y,
                                    intro_slot_8_place.z, node->matrix);
    matrix_rotate_y_angle_in(node->matrix, ANGLE_QUARTER_TURN);
    timeline_node_queue(model, node);
    TimelineSlot *other_slot = &timeline_slots[INTRO_SLOT];
    ModelNode *other = other_slot->node;
    other->alpha = alpha;
    matrix_base_get(other->matrix);
    matrix_translate_xyz_in_grouped(intro_slot_7_place.x, intro_slot_7_place.y,
                                    intro_slot_7_place.z, other->matrix);
    matrix_rotate_y_angle_in(other->matrix, ANGLE_QUARTER_TURN);
    PassStates **list = &other->states;
    TextureAnimationsOwner *animations = other->animations;
    texture_animations_queue(list, animations);
    ModelNode *queued = other;
    int group = DRAW_GROUP_FRAME;
    node_mesh_queue(model, queued, group);
}

#define WAVER_IN 120
#define WAVER_KEEP 0.997F // the share of its fade kept each step

// a wave from 0.5 to 1, of a sine at the rate fast and half a sine at the rate
// slow, in radians a step
#define WAVER_WAVE_MIDDLE 0.75F
#define WAVER_WAVE_SCALE (1.0F / 6.0F)
#define WAVER_WAVE(time, slow, fast)                                           \
    ((sin((time) * (slow)) * 0.5F + sin((time) * (fast))) * WAVER_WAVE_SCALE + \
     WAVER_WAVE_MIDDLE)
#define WAVER_WAVE_0_SLOW 0.2F
// the game keeps these three among its read-only tables
extern const float waver_wave_0_fast = 0.26F;
extern const float waver_wave_1_slow = 0.22F;
extern const float waver_wave_1_fast = 0.28F;

// the waver comes in from WAVER_IN, and flickers until the intro's end. it then
// waves, and doubles its size at the peak
void timeline_waver_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    // @hack redundant: the test of 0, which WAVER_IN's covers
    bool early = steps == 0 || steps < WAVER_IN;
    if (early) {
        waver_fade = 1.0F;
        float quarter = timeline_flicker * 0.25F;
        waver_flicker = 1.0F - quarter * quarter;
        waver_wave_0 = 1.0F;
        waver_wave_1 = 1.0F;
        waver_level = 1.0F;
        waver_size = 0.5F;
    } else if (steps < SHOW_INTRO_END) {
        waver_fade *= WAVER_KEEP;
        float quarter = timeline_flicker * 0.25F;
        waver_flicker = 1.0F - quarter * quarter;
        waver_wave_0 = 1.0F;
        waver_wave_1 = 1.0F;
        waver_level = 1.0F;
        waver_size = 0.5F;
    } else if (steps < (float)SHOW_PEAK) {
        waver_fade *= WAVER_KEEP;
        waver_flicker = 1.0F;
        float time = steps;
        waver_wave_0 = WAVER_WAVE(time, WAVER_WAVE_0_SLOW, waver_wave_0_fast);
        waver_wave_1 = WAVER_WAVE(time, waver_wave_1_slow, waver_wave_1_fast);
        waver_level = 1.0F;
        waver_size = 0.5F;
    } else if (steps < SHOW_FALL) {
        waver_fade *= WAVER_KEEP;
        waver_flicker = 1.0F;
        float time = steps;
        waver_wave_0 = WAVER_WAVE(time, WAVER_WAVE_0_SLOW, waver_wave_0_fast);
        waver_wave_1 = WAVER_WAVE(time, waver_wave_1_slow, waver_wave_1_fast);
        waver_level = 1.0F;
        waver_size = 1.0F;
    } else if (steps < SHOW_END) {
        waver_fade *= WAVER_KEEP;
        waver_flicker = 1.0F;
        float time = steps;
        waver_wave_0 = WAVER_WAVE(time, WAVER_WAVE_0_SLOW, waver_wave_0_fast);
        waver_wave_1 = WAVER_WAVE(time, waver_wave_1_slow, waver_wave_1_fast);
        float left =
            FLOAT_QUOTIENT((SHOW_END - (float)steps), (SHOW_END - SHOW_FALL));
        waver_level = left * left;
        waver_size = 1.0F;
    } else {
        waver_fade = 0.0F;
        waver_flicker = 0.0F;
        waver_wave_0 = 0.0F;
        waver_wave_1 = 0.0F;
        waver_level = 0.0F;
    }
}

// move matrix by x, y and z along its own axes, and turn it by angle
// about its own y
//
// @hack spelling: inline could replace __forceinline. the turn writes out
// matrix_rotate_y_angle_in, with each product in parentheses
static __forceinline void timeline_waver_place(float x, float y, float z,
                                               Matrix *matrix, int angle)
{
    matrix_translate_xyz_in(x, y, z, matrix);
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    float z0 = matrix->m[8];
    float z1 = matrix->m[9];
    float z2 = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (z0 * c);
    matrix->m[9] = (matrix->m[1] * s) + (z1 * c);
    matrix->m[10] = (matrix->m[2] * s) + (z2 * c);
    matrix->m[0] = ((-s) * z0) + (matrix->m[0] * c);
    matrix->m[1] = ((-s) * z1) + (matrix->m[1] * c);
    matrix->m[2] = ((-s) * z2) + (matrix->m[2] * c);
}

#define WAVER_INTRO_X (-55.0F) // where it stands through the intro

void timeline_waver_queue(int index)
{
    Model *model = units[index].model;
    unsigned int steps = object_states[units[index].record].move_steps;
    __declspec(align(16)) Matrix matrix;
    const float intro_x = WAVER_INTRO_X;
    const float x = SHOW_X;
    const float y = SHOW_Y;
    const float z = SHOW_Z;
    const int turn = ANGLE_QUARTER_TURN;
    const float tilt = SHOW_TILT;
    if (steps < SHOW_INTRO_END) {
        float alpha =
            (1.0F - waver_fade) * waver_flicker * waver_wave_1 * waver_level;
        matrix_base_get(&matrix);
        matrix_translate_xyz_in(intro_x, y, z, &matrix);
        matrix_rotate_y_angle_in(&matrix, turn);
        matrix_rotate_x_radians_in(&matrix, tilt);
        matrix_scale_xz_in(&matrix, waver_size, waver_size);
        mesh_queue(model, 0, WAVER_MESHES, &matrix,
                   (1.0F - waver_fade) * waver_flicker * waver_wave_1 *
                       waver_level,
                   DRAW_GROUP_FRAME);
        mesh_queue(model, 0, WAVER_MESHES + 1, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    } else if (steps < SHOW_END) {
        float first =
            (1.0F - waver_fade) * waver_flicker * waver_wave_1 * waver_level;
        float alpha =
            (1.0F - waver_fade) * waver_flicker * waver_wave_1 * waver_level;
        matrix_base_get(&matrix);
        timeline_waver_place(x, y, z, &matrix, turn);
        matrix_rotate_x_radians_in(&matrix, tilt);
        matrix_scale_xz_in(&matrix, waver_size, waver_size);
        mesh_queue(model, 0, WAVER_MESHES, &matrix, first, DRAW_GROUP_FRAME);
        mesh_queue(model, 0, WAVER_MESHES + 1, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
}

#define CUT_SPLIT 301
#define CUT_FALL 921
#define CUT_END 1076

// the cut shows at once at the peak, and falls away from CUT_FALL to CUT_END
void timeline_cut_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    // @hack redundant: a test of CUT_SPLIT, both of whose arms do the same
    if (steps < CUT_SPLIT) {
        cut_fade = 1.0F;
        cut_level = 1.0F;
    } else if (steps < SHOW_PEAK) {
        cut_fade = 1.0F;
        cut_level = 1.0F;
    } else if (steps < CUT_FALL) {
        cut_fade = 0.0F;
        cut_level = 1.0F;
    } else if (steps < CUT_END) {
        cut_fade = 0.0F;
        float left = (CUT_END - (float)steps) * (1.0F / (CUT_END - CUT_FALL));
        cut_level = left * left;
    } else {
        cut_fade = 0.0F;
        cut_level = 0.0F;
    }
    timeline_slot_tick(CUT_SLOT);
    timeline_slot_tick(CUT_SLOT + 1);
}

#define MATRIX_ROTATE_Y_QUARTER_IN(matrix)                                     \
    do {                                                                       \
        float c = cosf(QUARTER_TURN_RADIANS);                                  \
        float s = sinf(QUARTER_TURN_RADIANS);                                  \
        float x = (matrix)->m[8];                                              \
        float y = (matrix)->m[9];                                              \
        float z = (matrix)->m[10];                                             \
        (matrix)->m[8] = ((matrix)->m[0] * s) + (x * c);                       \
        (matrix)->m[9] = ((matrix)->m[1] * s) + (y * c);                       \
        (matrix)->m[10] = ((matrix)->m[2] * s) + (z * c);                      \
        float negative = -s;                                                   \
        (matrix)->m[0] = (negative * x) + (matrix)->m[0] * c;                  \
        (matrix)->m[1] = (negative * y) + (matrix)->m[1] * c;                  \
        (matrix)->m[2] = (negative * z) + (matrix)->m[2] * c;                  \
    } while (0)

void timeline_cut_queue(int index)
{
    Model *model = units[index].model;
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < SHOW_INTRO_END || steps >= CUT_END) {
        return;
    }
    ModelNode *node = timeline_slots[CUT_SLOT].node;
    float alpha = (1.0F - cut_fade) * cut_level;
    node->alpha = alpha;
    Matrix *matrix = node->matrix;
    matrix_base_get(matrix);
    matrix_translate_xyz_in(SHOW_X, SHOW_Y, SHOW_Z, matrix);
    MATRIX_ROTATE_Y_QUARTER_IN(matrix);
    timeline_node_queue(model, node);
    node = timeline_slots[CUT_SLOT + 1].node;
    node->alpha = alpha;
    matrix = node->matrix;
    matrix_base_get(matrix);
    matrix_translate_xyz_in(SHOW_X, SHOW_Y, SHOW_Z, matrix);
    MATRIX_ROTATE_Y_QUARTER_IN(matrix);
    timeline_node_queue(model, node);
}

// the game keeps these two among its read-only tables
// the share of its fade kept each step
extern const float spin_keep = 0.997F;
// a step, in radians
extern const float spin_turn = 0.015F;

// the spin comes in from the intro's end, whole at the peak, and turns for as
// long as the move lasts
void timeline_spin_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < SHOW_INTRO_END) {
        spin_fade = 1.0F;
        spin_angle = 0.0F;
        spin_level = 1.0F;
    } else if (steps < SHOW_PEAK) {
        spin_fade *= spin_keep;
        spin_angle += spin_turn;
        spin_level = 1.0F;
    } else if (steps < SHOW_FALL) {
        spin_fade = 0.0F;
        spin_angle += spin_turn;
        spin_level = 1.0F;
    } else if (steps < SHOW_END) {
        spin_fade = 0.0F;
        spin_angle += spin_turn;
        float left =
            FLOAT_QUOTIENT((SHOW_END - (float)steps), (SHOW_END - SHOW_FALL));
        spin_level = left * left;
    } else {
        spin_fade = 0.0F;
        spin_angle += spin_turn;
        spin_level = 0.0F;
    }
}

// move matrix by x, y and z along its own axes, and turn it by spin_angle about
// its own y
//
// @hack redundant: a _WriteBarrier on each side of the first two products
static inline void timeline_spin_place(float x, float y, float z,
                                       Matrix *matrix)
{
    _WriteBarrier();
    float p00 = matrix->m[0] * x;
    float p01 = matrix->m[4] * y;
    _WriteBarrier();
    float p02 = matrix->m[8] * z;
    matrix->m[12] = (p00 + p01) + p02 + matrix->m[12];

    float p10 = matrix->m[1] * x;
    float p11 = matrix->m[5] * y;
    float p12 = matrix->m[9] * z;
    matrix->m[13] = (p10 + p11) + p12 + matrix->m[13];

    float p20 = matrix->m[2] * x;
    float p21 = matrix->m[6] * y;
    float p22 = matrix->m[10] * z;
    matrix->m[14] = (p20 + p21) + p22 + matrix->m[14];

    float s, c;
    sin_cos_single(spin_angle, &s, &c);
    float z0 = matrix->m[8];
    float z1 = matrix->m[9];
    float z2 = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (z0 * c);
    matrix->m[9] = (matrix->m[1] * s) + z1 * c;
    matrix->m[10] = (matrix->m[2] * s) + z2 * c;
    matrix->m[0] = ((-s) * z0) + (matrix->m[0] * c);
    matrix->m[1] = ((-s) * z1) + (matrix->m[1] * c);
    matrix->m[2] = ((-s) * z2) + (matrix->m[2] * c);
}

#define SPIN_SIZE 0.5F // its scale along x and z

void timeline_spin_queue(int index)
{
    Model *model = units[index].model;
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < SHOW_INTRO_END || steps >= SHOW_END) {
        return;
    }
    float alpha = (1.0F - spin_fade) * spin_level;
    __declspec(align(16)) Matrix matrix;
    matrix_base_get(&matrix);
    timeline_spin_place(SHOW_X, SHOW_Y, SHOW_Z, &matrix);
    matrix_rotate_x_radians_in(&matrix, SHOW_TILT);
    matrix_scale_xz_in(&matrix, SPIN_SIZE, SPIN_SIZE);
    mesh_queue(model, 0, SPIN_MESH, &matrix, alpha, DRAW_GROUP_FRAME);
}

#define COUNTERSPIN_START 451
// the game keeps these two among its read-only tables
// the share of its fade kept each step
extern const float counterspin_keep = 0.995F;
// a step back, in radians
extern const float counterspin_turn = -0.03F;

// the counterspin builds from COUNTERSPIN_START to its peak, rotating against
// the spin. rotation stops as the counterspin starts falling
void timeline_counterspin_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < COUNTERSPIN_START) {
        counterspin_fade = 1.0F;
        counterspin_level = 1.0F;
        counterspin_angle = 0.0F;
    } else if (steps < SHOW_PEAK) {
        counterspin_fade *= counterspin_keep;
        counterspin_level = 1.0F;
        counterspin_angle += counterspin_turn;
    } else if (steps < SHOW_FALL) {
        counterspin_fade = 0.0F;
        counterspin_level = 1.0F;
        counterspin_angle += counterspin_turn;
    } else if (steps < SHOW_END) {
        counterspin_fade = 0.0F;
        float left =
            (SHOW_END - (float)steps) * (1.0F / (SHOW_END - SHOW_FALL));
        counterspin_level = left * left;
    } else {
        counterspin_fade = 0.0F;
        counterspin_level = 0.0F;
    }
}

// the counterspin grows along x and z from half its size as it comes in
void timeline_counterspin_queue(int index)
{
    Model *model = units[index].model;
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < COUNTERSPIN_START || steps >= SHOW_END) {
        return;
    }
    float alpha = (1.0F - counterspin_fade) * counterspin_level;
    float size = (1.0F - counterspin_fade + 1.0F) * 0.5F;
    __declspec(align(16)) Matrix matrix;
    matrix_base_get(&matrix);
    float *m = matrix.m;
    float a, b, c;
    a = m[0] * SHOW_X;
    b = m[4] * SHOW_Y;
    c = m[8] * SHOW_Z;
    m[12] = a + b + c + m[12];
    a = m[1] * SHOW_X;
    b = m[5] * SHOW_Y;
    c = matrix.m[9] * SHOW_Z;
    m[13] = a + b + c + m[13];
    a = m[2] * SHOW_X;
    b = m[6] * SHOW_Y;
    c = m[10] * SHOW_Z;
    m[14] = a + b + c + m[14];
    matrix_rotate_y_radians_in(&matrix, counterspin_angle);
    matrix_rotate_x_radians_in(&matrix, SHOW_TILT);
    matrix_scale_xz_in(&matrix, size, size);
    mesh_queue(model, 0, COUNTERSPIN_MESH_0, &matrix, alpha, DRAW_GROUP_FRAME);
    mesh_queue(model, 0, COUNTERSPIN_MESH_1, &matrix, alpha, DRAW_GROUP_FRAME);
}

#define FLASH_START 511
#define FLASH_KEEP 0.99F // the share of its fade kept each step
#define FLASH_NARROWING 0.8F // at the peak
#define FLASH_NARROWING_KEEP 0.99F // fraction of narrowing retained per step

// the flash comes in from FLASH_START. at the peak it shows whole but narrow,
// and then widens
void timeline_flash_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < FLASH_START) {
        flash_fade = 1.0F;
        flash_level = 1.0F;
        flash_narrowing = 0.0F;
    } else if (steps < SHOW_PEAK) {
        flash_fade *= FLASH_KEEP;
        flash_level = 1.0F;
        flash_narrowing = 0.0F;
    } else if (steps == SHOW_PEAK) {
        flash_fade = 0.0F;
        flash_level = 1.0F;
        flash_narrowing = FLASH_NARROWING;
    } else if (steps < SHOW_FALL) {
        flash_fade = 0.0F;
        flash_level = 1.0F;
        flash_narrowing *= FLASH_NARROWING_KEEP;
    } else if (steps < SHOW_END) {
        flash_fade = 0.0F;
        float left =
            FLOAT_QUOTIENT((SHOW_END - (float)steps), (SHOW_END - SHOW_FALL));
        flash_level = left * left;
        flash_narrowing *= FLASH_NARROWING_KEEP;
    } else {
        flash_fade = 0.0F;
        flash_level = 0.0F;
        flash_narrowing *= FLASH_NARROWING_KEEP;
    }
    timeline_slot_tick(FLASH_SLOT);
    timeline_slot_tick(FLASH_SLOT + 1);
    timeline_slot_tick(FLASH_SLOT + 2);
}

#define FLASH_HEIGHT 0.3F // the most it is scaled along y before the peak

// before the peak only the last of the flash's three nodes draws, and grows
// taller
void timeline_flash_queue(int index)
{
    Model *model = units[index].model;
    unsigned int steps = object_states[units[index].record].move_steps;
    const float x = SHOW_X, y = SHOW_Y, z = SHOW_Z;
    ModelNode *node;
    Matrix *matrix;
    if (steps < FLASH_START) {
        return;
    }
    if (steps < SHOW_PEAK) {
        node = timeline_slots[FLASH_SLOT + 2].node;
        float alpha = (1.0F - flash_fade) * flash_level;
        const float height_factor = FLASH_HEIGHT;
        float height =
            (1.0F - flash_fade) * (1.0F - flash_fade) * height_factor;
        node->alpha = alpha;
        matrix = node->matrix;
        matrix_base_get(matrix);
        matrix_translate_xyz_in(x, y, z, matrix);
        matrix_rotate_y_radians_in(matrix, QUARTER_TURN_RADIANS);
        float y0 = matrix->m[4];
        float y1 = matrix->m[5];
        float y2 = matrix->m[6];
        matrix->m[4] = (y0 * height);
        matrix->m[5] = y1 * height;
        matrix->m[6] = y2 * height;
        timeline_node_queue(model, node);
    } else if (steps < SHOW_END) {
        float alpha = (1.0F - flash_fade) * flash_level;
        float spread = 1.0F - flash_narrowing;
        __declspec(align(16)) Matrix flash;
        matrix_base_get(&flash);
        float *m = flash.m;
        float a, b, c;
        a = m[0] * x;
        b = m[4] * y;
        c = m[8] * z;
        m[12] = a + b + c + m[12];
        a = m[1] * x;
        b = m[5] * y;
        c = flash.m[9] * z;
        m[13] = a + b + c + m[13];
        a = m[2] * x;
        b = flash.m[6] * y;
        c = m[10] * z;
        m[14] = a + b + c + m[14];
        matrix_rotate_y_radians_in(&flash, QUARTER_TURN_RADIANS);
        matrix_rotate_x_radians_in(&flash, SHOW_TILT);
        matrix_scale_xz_in(&flash, spread, spread);
        mesh_queue(model, 0, FLASH_MESH, &flash, alpha, DRAW_GROUP_FRAME);
        node = timeline_slots[FLASH_SLOT].node;
        node->alpha = alpha;
        matrix = node->matrix;
        matrix_base_get(matrix);
        matrix_translate_xyz_in(x, y, z, matrix);
        matrix_rotate_y_radians_in(matrix, QUARTER_TURN_RADIANS);
        matrix_scale_xz_in(matrix, spread, spread);
        timeline_node_queue(model, node);
        node = timeline_slots[FLASH_SLOT + 1].node;
        node->alpha = alpha;
        matrix = node->matrix;
        matrix_base_get(matrix);
        matrix_translate_xyz_in(x, y, z, matrix);
        matrix_rotate_y_radians_in(matrix, QUARTER_TURN_RADIANS);
        matrix_scale_xz_in(matrix, spread, spread);
        timeline_node_queue(model, node);
        node = timeline_slots[FLASH_SLOT + 2].node;
        node->alpha = alpha;
        matrix = node->matrix;
        matrix_base_get(matrix);
        matrix_translate_xyz_in(x, y, z, matrix);
        matrix_rotate_y_radians_in(matrix, QUARTER_TURN_RADIANS);
        matrix_scale_xz_in(matrix, spread, spread);
        timeline_node_queue(model, node);
    }
}

void timeline_late_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps < SHOW_PEAK) {
        late_level = 0.0F;
    } else if (steps < SHOW_FALL) {
        late_level = 1.0F;
    } else if (steps < SHOW_END) {
        float left =
            (SHOW_END - (float)steps) * (1.0F / (SHOW_END - SHOW_FALL));
        late_level = left * left;
    } else {
        late_level = 0.0F;
    }
    timeline_slot_tick(LATE_SLOT);
    timeline_slot_tick(LATE_SLOT + 1);
}

#define LATE_SCALE 0.8F

static inline void matrix_scale_rows_in(Matrix *matrix, float scale)
{
    for (int i = 0; i < 3; i++) {
        matrix->m[i] *= scale;
        matrix->m[i + 4] *= scale;
        matrix->m[i + 8] *= scale;
    }
}

// move matrix to the show's place, turn it a quarter turn about its own y,
// and scale it
//
// @hack spelling: inline could replace __forceinline. x is a parameter, though
// the body could use SHOW_X. scale passes by reference and could pass by value.
// the turn writes out matrix_rotate_y_radians_in
static __forceinline void timeline_late_place(Matrix *matrix,
                                              const float &scale, float x)
{
    matrix_translate_xyz_in(x, SHOW_Y, SHOW_Z, matrix);
    float s, c;
    sin_cos_single(QUARTER_TURN_RADIANS, &s, &c);
    float z0 = matrix->m[8];
    float z1 = matrix->m[9];
    float z2 = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (z0 * c);
    matrix->m[9] = (matrix->m[1] * s) + (z1 * c);
    matrix->m[10] = (matrix->m[2] * s) + (z2 * c);
    matrix->m[0] = ((-s) * z0) + matrix->m[0] * c;
    matrix->m[1] = ((-s) * z1) + (matrix->m[1] * c);
    matrix->m[2] = ((-s) * z2) + (matrix->m[2] * c);
    matrix_scale_rows_in(matrix, scale);
}

// @hack spelling: the state is found through states, a copy of object_states,
// though object_states[units[index].record] reaches it directly. each node's
// level is copied and its queue written out, though late_level and
// timeline_node_queue cover those steps
void timeline_late_queue(int index)
{
    ObjectState *states = object_states;
    Matrix *matrix;
    Model *model = units[index].model;
    int record = units[index].record;
    ObjectState *state = &states[record];
    unsigned int steps = state->move_steps;
    if (steps < SHOW_PEAK || steps >= SHOW_END) {
        return;
    }
    {
        ModelNode *node = timeline_slots[LATE_SLOT].node;
        float level = late_level;
        node->alpha = level;
        matrix = node->matrix;
        matrix_base_get(matrix);
        timeline_late_place(matrix, LATE_SCALE, SHOW_X);
        texture_animations_queue(&node->states, node->animations);
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    {
        ModelNode *node = timeline_slots[LATE_SLOT + 1].node;
        float level = late_level;
        node->alpha = level;
        matrix = node->matrix;
        matrix_base_get(matrix);
        timeline_late_place(matrix, LATE_SCALE, SHOW_X);
        texture_animations_queue(&node->states, node->animations);
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
}

#define GLOW_START 421
#define GLOW_WIDEN 541
#define GLOW_END 691
// nominal fade-in duration before the peak. GLOW_START cuts it short
#define GLOW_IN_STEPS 270
#define GLOW_FLICKER 0.4F // the most a flicker takes off

// the glow comes in up to the peak. it widens from GLOW_WIDEN, and jumps to its
// full width at the peak. it then goes out
void timeline_glow_step(int index)
{
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps >= GLOW_START) {
        if (steps < GLOW_WIDEN) {
            float share =
                1.0F - (SHOW_PEAK - (float)steps) * (1.0F / GLOW_IN_STEPS);
            glow_in = share * share;
            if (system_state.frame_count & 1) {
                glow_flicker_0 = 1.0F - random_fraction() * GLOW_FLICKER;
                glow_flicker_1 = 1.0F - random_fraction() * GLOW_FLICKER;
            }
            glow_out = 1.0F;
            glow_width = 0.5F;
            return;
        }
        if (steps < SHOW_PEAK) {
            float time = steps;
            float share = 1.0F - (SHOW_PEAK - time) * (1.0F / GLOW_IN_STEPS);
            glow_in = share * share;
            if (system_state.frame_count & 1) {
                glow_flicker_0 = 1.0F - random_fraction() * GLOW_FLICKER;
                glow_flicker_1 = 1.0F - random_fraction() * GLOW_FLICKER;
            }
            glow_out = 1.0F;
            glow_width =
                ((1.0F - (GLOW_END - time) * (1.0F / (GLOW_END - GLOW_WIDEN))) *
                 0.5F) +
                0.5F;
            return;
        }
        if (steps < GLOW_END) {
            glow_in = 1.0F;
            glow_flicker_0 = 1.0F;
            glow_flicker_1 = 1.0F;
            float left =
                (GLOW_END - (float)steps) * (1.0F / (GLOW_END - SHOW_PEAK));
            glow_out = left * left;
            glow_width = 1.0F;
            return;
        }
    }
    glow_in = 0.0F;
    glow_flicker_0 = 0.0F;
    glow_flicker_1 = 0.0F;
    glow_out = 0.0F;
    glow_width = 0.0F;
}

// camera-space positions of the two glow meshes, at x = -GLOW_X and +GLOW_X
#define GLOW_X 0.15F
#define GLOW_Y (-0.4F)
#define GLOW_Z 0.5F
#define GLOW_ALPHA 0.99F

// move matrix by x, y and z along its own axes
static inline void timeline_glow_place(float x, float y, float z,
                                       Matrix *matrix, float y0, float y1,
                                       float z0, float z1)
{
    float *m = matrix->m;
    float a, b, c;
    a = m[0] * x;
    b = y0 * y;
    c = z0 * z;
    m[12] = (b + c) + a + m[12];
    m++;
    a = m[0] * x;
    b = y1 * y;
    c = z1 * z;
    m[12] = a + b + c + m[12];
    m++;
    a = m[0] * x;
    b = m[4] * y;
    c = m[8] * z;
    m[12] = a + b + c + m[12];
}

// draw the final intro mesh from each depth (INTRO_Z_0 and INTRO_Z_1) in front
// of the camera
//
// @hack redundant: recompute camera_space for the second mesh
void timeline_glow_queue(int index)
{
    Model *model = units[index].model;
    unsigned int steps = object_states[units[index].record].move_steps;
    if (steps >= GLOW_START && steps < GLOW_END) {
        __declspec(align(16)) Matrix matrix;
        __declspec(align(16)) Matrix camera_space;
        float alpha = glow_in * glow_flicker_0 * glow_out * GLOW_ALPHA;
        matrix_base_get(&matrix);
        matrix_inverse_rigid(&camera_space, &camera_matrices.view);
        matrix_product(&matrix, &camera_space, &matrix);
        timeline_glow_place(-GLOW_X, GLOW_Y, GLOW_Z, &matrix, matrix.m[4],
                            matrix.m[5], matrix.m[8], matrix.m[9]);
        matrix_scale_xy_in(&matrix, glow_width, glow_width);
        mesh_queue(model, 0, INTRO_MESHES_0 + 2, &matrix, alpha,
                   DRAW_GROUP_FRAME);
        alpha = glow_flicker_1 * glow_out * glow_in * GLOW_ALPHA;
        matrix_base_get(&matrix);
        matrix_inverse_rigid(&camera_space, &camera_matrices.view);
        matrix_product(&matrix, &camera_space, &matrix);
        timeline_glow_place(GLOW_X, GLOW_Y, GLOW_Z, &matrix, matrix.m[4],
                            matrix.m[5], matrix.m[8], matrix.m[9]);
        matrix_scale_xy_in(&matrix, glow_width, glow_width);
        mesh_queue(model, 0, INTRO_MESHES_1 + 2, &matrix, alpha,
                   DRAW_GROUP_FRAME);
    }
}
