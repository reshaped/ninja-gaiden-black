// the handlers of the STG_TLNA_ stages and STG_RM_TLA01, and the stages'
// swings, clocks, wires, spinners and layers

#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include <winbase.h>
#include "camera/view.h"
#include "game/frame.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "screen/filter.h"
#include "screen/shade.h"
#include "shadow/light.h"
#include "shadow/projector.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/set/hori.h"
#include "stage/set/place.h"
#include "stage/set/screen.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/tailon_a/values.inc"

void rm_tailon_a_01_screen_draw(void);
void tailon_a_swings_start(unsigned short id, Model *model);
void tailon_a_swings_draw(Stage *stage, unsigned short id);
void tailon_a_clocks_start(unsigned short id, Model *model);
void tailon_a_clocks_draw(Stage *stage, unsigned short id);
void tailon_a_wires_start(Stage *stage, short id);
void tailon_a_wires_draw(Stage *stage, short id);
void tailon_a_spinners_start(Stage *stage);
void tailon_a_spinners_draw(Stage *stage);
void tailon_a_layers_start(Stage *stage);
void tailon_a_layers_draw(Stage *stage);

static inline void wire_tilt(float radians)
{
    float c = cos(radians);
    float s = sin(radians);
    matrix_rows_rotate(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z, s, c);
}
static inline void wire_turn(float radians)
{
    float c = cosf(radians);
    float s = sinf(radians);
    matrix_rows_rotate_by_address(&matrix_current, MATRIX_ROW_Z,
                                  &matrix_current.m[MATRIX_ROW_X], s, c);
}
// @hack link: a local copy of hori_swing_degrees in place of a call to it.
// tailon_a_swings_draw needs this copy
static inline float swing_degrees(unsigned int phase)
{
    float degrees =
        sin((phase % HORI_SWING_PERIOD) * (TURN_RADIANS / HORI_SWING_PERIOD) -
            HALF_TURN_RADIANS) *
        HORI_SWING_DEGREES;
    return degrees;
}
static inline void swing_face_tilt(float radians)
{
    float c = cosf(radians);
    float s = (float)sin((double)radians);
    matrix_rows_rotate_by_element(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z,
                                  s, c);
}
static inline void swing_rows_rotate(Matrix *matrix, int row, int other,
                                     float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + (x * c);
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = ((-s) * x) + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}
static inline void swing_sin_cos(float radians, float *sine, float *cosine)
{
    *cosine = cosf(radians);
    *sine = (sinf(radians));
}
static inline void swing_turn(float radians)
{
    float s, c;
    swing_sin_cos(radians, &s, &c);
    swing_rows_rotate(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, s, c);
}
static inline void swing_place(const TurnedPlace &place)
{
    matrix_translate_xyz(place.position.x, place.position.y, place.position.z);
    swing_turn(DEGREES_RADIANS(place.degrees));
}
static inline void glint_rows_rotate(Matrix *matrix, int row, int other,
                                     float s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    float other_x_sin = (matrix->m[other] * s);
    matrix->m[row] = other_x_sin + (x * c);
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = ((-s) * x) + (matrix->m[other] * c);
    matrix->m[other + 1] = ((-s) * y) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = ((-s) * z) + (matrix->m[other + 2] * c);
}
static inline void glint_turn(float radians)
{
    float s, c;
    swing_sin_cos(radians, &s, &c);
    glint_rows_rotate(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, s, c);
}
static inline void swing_body_rows_rotate(Matrix *matrix, int row, int other,
                                          float s, float c)
{
    float x = matrix->m[row + 0];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    float x_cos = x * c;
    matrix->m[row + 0] = matrix->m[other + 0] * s + x_cos;
    float other_y_sin = matrix->m[other + 1] * s;
    matrix->m[row + 1] = other_y_sin + y * c;
    float other_z_sin = matrix->m[other + 2] * s;
    matrix->m[row + 2] = other_z_sin + z * c;
    float negative = -s;
    float x_negative_sin = negative * x;
    matrix->m[other + 0] = x_negative_sin + matrix->m[other + 0] * c;
    float other_y_cos = matrix->m[other + 1] * c;
    matrix->m[other + 1] = negative * y + other_y_cos;
    float z_negative_sin = negative * z;
    matrix->m[other + 2] = z_negative_sin + matrix->m[other + 2] * c;
}
static inline void swing_body_turn(float radians)
{
    float s, c;
    swing_sin_cos(radians, &s, &c);
    swing_body_rows_rotate(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, s, c);
}
static inline void swing_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float b0 = m[4] * y;
    m[12] = (b0 + m[8] * z) + m[0] * x + m[12];
    float b1 = m[5] * y;
    m[13] = (b1 + m[1] * x) + m[9] * z + m[13];
    float b2 = m[6] * y;
    m[14] = (b2 + m[2] * x) + m[10] * z + m[14];
}
static inline void swing_backing_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float b0 = m[4] * y;
    m[12] = (m[8] * z + m[0] * x) + b0 + m[12];
    m++;
    float b1 = m[4] * y;
    m[12] = b1 + m[0] * x + m[8] * z + m[12];
    m++;
    float b2 = m[4] * y;
    m[12] = b2 + m[0] * x + m[8] * z + m[12];
}
static inline void swing_99_translate_xyz(float x, float y, float z)
{
    float *m = matrix_current.m;
    float a0 = m[0] * x;
    float b0 = m[4] * y;
    float c0 = m[8] * z;
    m[12] = a0 + b0 + c0 + m[12];
    m++;
    float b1 = m[4] * y;
    m[12] = m[0] * x + b1 + m[8] * z + m[12];
    m++;
    float b2 = m[4] * y;
    m[12] = m[0] * x + b2 + m[8] * z + m[12];
}
static inline void swing_99_translate(const Vector &place)
{
    swing_99_translate_xyz(place.x, place.y, place.z);
}
static inline void wire_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    m[12] = m[0] * x + m[4] * y + m[8] * z + m[12];
    m++;
    m[12] = (m[4] * y + m[8] * z) + m[0] * x + m[12];
    m++;
    m[12] = (m[4] * y + m[8] * z) + m[0] * x + m[12];
}

// the receiver rules of STG_TLNA_03 and _13, for both buffers
unsigned short tailon_a_03_rules[11] = {
#include "stage/set/tailon_a/tailon_a_03_rules.inc"
};

// STG_TLNA_04's and _14's, for both buffers
unsigned short tailon_a_04_rules[3] = {
#include "stage/set/tailon_a/tailon_a_04_rules.inc"
};

// in BURST_SCENE and the next two scenes, STG_TLNA_08 uses these rules for
// both shadow buffers before TLNA_08_LATE_RULES_CLOCK, then for focus only
unsigned short tailon_a_08_scene_rules[5] = {
#include "stage/set/tailon_a/tailon_a_08_scene_rules.inc"
};

// caster rules for those scenes from TLNA_08_LATE_RULES_CLOCK onward
unsigned short tailon_a_08_scene_late_rules[11] = {
#include "stage/set/tailon_a/tailon_a_08_scene_late_rules.inc"
};

// STG_TLNA_18's, and STG_TLNA_08's outside those scenes, for both buffers
unsigned short tailon_a_08_rules[29] = {
#include "stage/set/tailon_a/tailon_a_08_rules.inc"
};

// STG_TLNA_06's and _16's, for both buffers
unsigned short tailon_a_06_rules[5] = {
#include "stage/set/tailon_a/tailon_a_06_rules.inc"
};

// each pair of stages STG_TLNA_0N and _1N shares its shadow boxes. the second
// box only ends the list
TurnedBox tailon_a_03_shadow_boxes[2] = {
#include "stage/set/tailon_a/tailon_a_03_shadow_boxes.inc"
};

TurnedBox tailon_a_04_shadow_boxes[2] = {
#include "stage/set/tailon_a/tailon_a_04_shadow_boxes.inc"
};

TurnedBox tailon_a_05_shadow_boxes[2] = {
#include "stage/set/tailon_a/tailon_a_05_shadow_boxes.inc"
};

TurnedBox tailon_a_06_shadow_boxes[2] = {
#include "stage/set/tailon_a/tailon_a_06_shadow_boxes.inc"
};

TurnedBox tailon_a_07_shadow_boxes[2] = {
#include "stage/set/tailon_a/tailon_a_07_shadow_boxes.inc"
};

ShadowProjector tailon_a_masa_shadow = {
    NULL,
    TAILON_A_MASA_SHADOW_IMAGE,
    (ProjectorTest)tailon_a_masa_shadow_want,
    (ProjectorTest)tailon_a_masa_shadow_list,
    (ProjectorTest)tailon_a_masa_shadow_draw,
    NULL};

// STG_TLNA_08's and _18's swings, in the space of the current MapFrame
TurnedPlace tailon_a_swing_places[HORI_SWINGS] = {
#include "stage/set/tailon_a/tailon_a_swing_places.inc"
};

// STG_TLNA_99's, in the same space
Vector tailon_a_99_swing_places[HORI_SWINGS] = {
#include "stage/set/tailon_a/tailon_a_99_swing_places.inc"
};

#define CLOCKS 4

// where each clock's hands turn, in the space of the current MapFrame, and
// its face's turn about y
TurnedPlace tailon_a_clock_places[CLOCKS] = {
#include "stage/set/tailon_a/tailon_a_clock_places.inc"
};

// the local time as the last draw found it, which the next one shows
unsigned char tailon_a_clock_hour = TAILON_A_CLOCK_HOUR_INITIAL;

unsigned char tailon_a_clock_minute = TAILON_A_CLOCK_MINUTE_INITIAL;

// the wires of STG_TLNA_03 and _13, between the stage and a SOBJ_TLA_GT06
#define WIRES 2
#define LONG_WIRE_POINTS 4
// the segments come in pairs, one of each wire: the short wires, then the long
// wires' first segments, their second and their third
#define WIRE_SEGMENTS 8
#define WIRE_UNDRAWN_NODES 4
// each short wire's ends: the first in the space of the current MapFrame, the
// second in the SOBJ_TLA_GT06's
Vector tailon_a_short_wire_anchors[WIRES][2] = {
#include "stage/set/tailon_a/tailon_a_short_wire_anchors.inc"
};

// long wire anchors use three coordinate systems. point 0 is in the current
// MapFrame, point 1 in SOBJ_TLA_GT06 space, and points 2 and 3 local to part 1
Vector tailon_a_long_wire_anchors[WIRES][LONG_WIRE_POINTS] = {
#include "stage/set/tailon_a/tailon_a_long_wire_anchors.inc"
};

// rotated wire node positions in the current MapFrame
TurnedPlace tailon_a_wire_places[WIRES] = {
#include "stage/set/tailon_a/tailon_a_wire_places.inc"
};

#define SPINNERS 3

// in the space of the current MapFrame
Vector tailon_a_spinner_places[SPINNERS] = {
#include "stage/set/tailon_a/tailon_a_spinner_places.inc"
};

// the screen filter's tint and constant_0 in STG_RM_TLA01: the late pair after
// RM_TLA01_LATE_CLOCK, and the other up to it
Vector rm_tailon_a_01_late_tint = {
#include "stage/set/tailon_a/rm_tailon_a_01_late_tint.inc"
};

Vector rm_tailon_a_01_late_constant = {
#include "stage/set/tailon_a/rm_tailon_a_01_late_constant.inc"
};

Vector rm_tailon_a_01_tint = {
#include "stage/set/tailon_a/rm_tailon_a_01_tint.inc"
};

Vector rm_tailon_a_01_constant = {
#include "stage/set/tailon_a/rm_tailon_a_01_constant.inc"
};

// the shade's colours in STG_TLNA_01, _06 and _08. the high pair is for a
// camera above TLNA_08_HIGH outside BURST_SCENE
Vector tailon_a_01_shade_tint = {
#include "stage/set/tailon_a/tailon_a_01_shade_tint.inc"
};

Vector tailon_a_01_shade_constant = {
#include "stage/set/tailon_a/tailon_a_01_shade_constant.inc"
};

Vector tailon_a_06_shade_tint = {
#include "stage/set/tailon_a/tailon_a_06_shade_tint.inc"
};

Vector tailon_a_06_shade_constant = {
#include "stage/set/tailon_a/tailon_a_06_shade_constant.inc"
};

Vector tailon_a_08_shade_tint = {
#include "stage/set/tailon_a/tailon_a_08_shade_tint.inc"
};

Vector tailon_a_08_shade_constant = {
#include "stage/set/tailon_a/tailon_a_08_shade_constant.inc"
};

Vector tailon_a_08_high_shade_tint = {
#include "stage/set/tailon_a/tailon_a_08_high_shade_tint.inc"
};

Vector tailon_a_08_high_shade_constant = {
#include "stage/set/tailon_a/tailon_a_08_high_shade_constant.inc"
};

int tailon_a_swing_phases[HORI_SWINGS];

ModelNode *tailon_a_swing_faces[HORI_SWINGS];

// how the long wires' points are drawn together. middle_joined puts points 1
// and 2 halfway from 0 to 3. first_joined then puts 1 halfway from 0 to 2
unsigned char tailon_a_wires_first_joined;

unsigned char tailon_a_wires_middle_joined;

// about y, from 0 to below ANGLE_TURN
int tailon_a_spinner_angles[SPINNERS];

ModelNode *tailon_a_spinner_nodes[SPINNERS];

ModelNode *tailon_a_swing_bodies[HORI_SWINGS];

DrawItem rm_tailon_a_01_screen_item;

// taken with the wires and never drawn
ModelNode *tailon_a_wire_undrawn_nodes[WIRE_UNDRAWN_NODES];

ModelNode *tailon_a_clock_minute_hands[CLOCKS];

// STG_TLNA_06's layers. only the second's alpha flickers. STG_TLNA_16 takes the
// nodes too but doesn't draw them
#define LAYERS 2
float tailon_a_second_layer_alpha;

// how squarely the camera looks along each swing's up axis, from 0 to 1
float tailon_a_swing_face_alphas[HORI_SWINGS];

float tailon_a_first_layer_alpha;

ModelNode *tailon_a_wire_turned_nodes[WIRES];

ModelNode *tailon_a_swing_glints[HORI_SWINGS];

ModelNode *tailon_a_wire_segment_nodes[WIRE_SEGMENTS];

ModelNode *tailon_a_layer_nodes[LAYERS];

ModelNode *tailon_a_swing_backings[HORI_SWINGS];

// the wires' points in the world, as their last draw placed them
Vector tailon_a_short_wire_points[WIRES][2];

Vector tailon_a_long_wire_points[WIRES][LONG_WIRE_POINTS];

ModelNode *tailon_a_clock_hour_hands[CLOCKS];

#define TLNA_01_SHADE_CLOCK 840
#define TLNA_06_SHADE_AFTER 120
#define TLNA_06_SHADE_LAST 300
// a height above the current MapFrame's origin
#define TLNA_08_HIGH 15.4F

// the textures of a SOBJ_GL_HBLR1: one that SCREEN_FILTER_SHADE ignores, and
// the first of three that the blur uses
#define HBLR1_FILTER_TEXTURE 0
#define HBLR1_BLUR_TEXTURE 1

int tailon_a_step(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_TLNA_08: {
        unsigned int i;
        Unit *unit = units;
        for (i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_HBLR1) {
                Vector high = {0.0F, TLNA_08_HIGH, 0.0F};
                point_transform(&high.x, &high.x,
                                &map_frames[map_frame_current].to_world);
                int first = HBLR1_BLUR_TEXTURE;
                int second = HBLR1_BLUR_TEXTURE + 1;
                int third = HBLR1_BLUR_TEXTURE + 2;
                if (!(camera.position.y > high.y)) {
                    if (scene_current != BURST_SCENE) {
                        break;
                    }
                } else if (scene_current != BURST_SCENE) {
                    ModelFile *file = unit->model->file;
                    screen_shade_set(&tailon_a_08_high_shade_tint,
                                     &tailon_a_08_high_shade_constant,
                                     model_file_texture(file, first),
                                     model_file_texture(file, second),
                                     model_file_texture(file, third));
                    break;
                }
                ModelFile *file = unit->model->file;
                screen_shade_set(&tailon_a_08_shade_tint,
                                 &tailon_a_08_shade_constant,
                                 model_file_texture(file, first),
                                 model_file_texture(file, second),
                                 model_file_texture(file, third));
                break;
            }
        }
        if (i == UNITS) {
            screen_filter_reset();
        }
        return 0;
    }
    case STG_TLNA_06: {
        Unit *unit = units;
        if (scene_current == BURST_SCENE) {
            break;
        }
        unsigned int index;
        Stage *at = stages;
        for (index = 0; index < STAGES; index++, at++) {
            if (at->id == STG_TLNA_08 && at->used) {
                break;
            }
        }
        if (index != STAGES) {
            break;
        }
        unsigned int i;
        for (i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_HBLR1 &&
                scene_current == SCENE_TLNA_06_SHADE &&
                scene_clock > TLNA_06_SHADE_AFTER &&
                scene_clock <= TLNA_06_SHADE_LAST) {
                ModelFile *file = unit->model->file;
                screen_shade_set(
                    &tailon_a_06_shade_tint, &tailon_a_06_shade_constant,
                    model_file_texture(file, HBLR1_BLUR_TEXTURE),
                    model_file_texture(file, HBLR1_BLUR_TEXTURE + 1),
                    model_file_texture(file, HBLR1_BLUR_TEXTURE + 2));
                break;
            }
        }
        if (i == UNITS) {
            screen_filter_reset();
        }
        return 0;
    }
    case STG_TLNA_01: {
        Unit *unit = units;
        if (scene_current != WP01_SCENE) {
            break;
        }
        int i;
        for (i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_HBLR2 &&
                scene_clock > TLNA_01_SHADE_CLOCK) {
                ModelFile *file = unit->model->file;
                screen_shade_set(
                    &tailon_a_01_shade_tint, &tailon_a_01_shade_constant,
                    model_file_texture(file, HBLR2_BLUR_TEXTURE),
                    model_file_texture(file, HBLR2_BLUR_TEXTURE + 1),
                    model_file_texture(file, HBLR2_BLUR_TEXTURE + 2));
                break;
            }
        }
        if (i == UNITS) {
            screen_filter_reset();
        }
        tailon_a_01_scene_62_emit();
        return 0;
    }
    case STG_RM_TLA01: {
        unsigned int i;
        Unit *unit = units;
        for (i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_GL_HBLR1) {
                // @hack spelling: reverse reads and two stores through
                // references replace four direct stores in order
                D3DTexture *third = model_file_texture(unit->model->file,
                                                       HBLR1_BLUR_TEXTURE + 2);
                D3DTexture *second = model_file_texture(unit->model->file,
                                                        HBLR1_BLUR_TEXTURE + 1);
                D3DTexture *first =
                    model_file_texture(unit->model->file, HBLR1_BLUR_TEXTURE);
                D3DTexture *target =
                    model_file_texture(unit->model->file, HBLR1_FILTER_TEXTURE);
                D3DTexture *&work_b = screen_filter_work_b;
                D3DTexture *&work_c = screen_filter_work_c;
                screen_filter_texture = target;
                screen_filter_work_a = first;
                work_b = second;
                work_c = third;
                screen_filter_mode = SCREEN_FILTER_SHADE;
                rm_tailon_a_01_screen_item.argument = message->id;
                rm_tailon_a_01_screen_item.function =
                    DRAW_CALLBACK(rm_tailon_a_01_screen_draw);
                draw_queue_roots[DRAW_GROUP_FRAME][DRAW_LAST] =
                    draw_queue_node_add(
                        draw_queue_roots[DRAW_GROUP_FRAME][DRAW_LAST],
                        &rm_tailon_a_01_screen_item, DRAW_LAST);
                break;
            }
        }
        if (i == UNITS) {
            screen_filter_reset();
        }
        return 0;
    }
    case STG_TLNA_17:
        tailon_a_17_scene_3e_emit();
        break;
    }
    return 0;
}

// request 30 fps at RM_TLA01_SLOW_CLOCK. switch to the late colors and
// restore the frame rate on the first step past RM_TLA01_LATE_CLOCK
#define RM_TLA01_LATE_CLOCK 0x226
#define RM_TLA01_SLOW_CLOCK 0xf1

// only the last step of a frame draws the filter or changes the rate
void rm_tailon_a_01_screen_draw(void)
{
    if (steps_left().count) {
        return;
    }
    if (scene_clock <= RM_TLA01_LATE_CLOCK) {
        vector_copy3(&screen_filter_tint, &rm_tailon_a_01_tint);
        vector_copy3(&screen_filter_constant_0, &rm_tailon_a_01_constant);
    } else {
        vector_copy3(&screen_filter_tint, &rm_tailon_a_01_late_tint);
        vector_copy3(&screen_filter_constant_0, &rm_tailon_a_01_late_constant);
    }
    screen_filter_draw();
    if (world_paused) {
        return;
    }
    if (scene_clock == RM_TLA01_SLOW_CLOCK) {
        frame_rate_request_30();
    } else if (scene_clock == RM_TLA01_LATE_CLOCK + 1) {
        if (display_mode != DISPLAY_MODE_60_OR_IMMEDIATE) {
            display_mode_next = DISPLAY_MODE_60_OR_IMMEDIATE;
        }
        frame_steps = 1;
    }
}

int tailon_a_start(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_TLNA_01:
        tailon_a_01_scene_node_start(stage);
        break;
    case STG_TLNA_02:
    case STG_TLNA_12:
        tailon_a_clocks_start(message->id, stage->model);
        if (message->id == STG_TLNA_02) {
            tailon_a_02_room_nodes_start(stage);
        } else {
            tailon_a_12_room_nodes_start(stage);
        }
        break;
    case STG_TLNA_03:
    case STG_TLNA_13:
        tailon_a_wires_start(stage, message->id);
        stage_shadow_boxes_set(stage, tailon_a_03_shadow_boxes);
        tailon_a_03_pulses_start(stage);
        tailon_a_03_water_start(stage, message);
        if (message->id == STG_TLNA_03) {
            tailon_a_03_room_nodes_start(stage);
        } else {
            tailon_a_13_room_nodes_start(stage);
        }
        break;
    case STG_TLNA_04:
    case STG_TLNA_14:
        tailon_a_clocks_start(message->id, stage->model);
        stage_shadow_boxes_set(stage, tailon_a_04_shadow_boxes);
        tailon_a_04_pulses_start(stage);
        shadow_mode = SHADOW_MODE_IDLE;
        if (message->id == STG_TLNA_04) {
            tailon_a_04_room_nodes_start(stage);
        } else {
            tailon_a_14_room_nodes_start(stage);
        }
        break;
    case STG_TLNA_05:
    case STG_TLNA_15:
        stage_shadow_boxes_set(stage, tailon_a_05_shadow_boxes);
        tailon_a_05_pulses_start(stage);
        tailon_a_05_water_start(stage, message);
        if (message->id == STG_TLNA_05) {
            tailon_a_05_room_nodes_start(stage);
        } else {
            tailon_a_15_room_nodes_start(stage);
        }
        break;
    case STG_TLNA_06:
    case STG_TLNA_16:
        tailon_a_spinners_start(stage);
        tailon_a_layers_start(stage);
        tailon_a_06_scene_nodes_start(stage->model);
        stage_shadow_boxes_set(stage, tailon_a_06_shadow_boxes);
        tailon_a_06_pulses_start(stage);
        // @hack redundant: the second STG_TLNA_06 test repeats the first
        if (message->id == STG_TLNA_06) {
            tailon_a_06_box_node_start(stage);
        }
        if (message->id == STG_TLNA_06) {
            tailon_a_06_room_nodes_start(stage);
        } else {
            tailon_a_16_room_nodes_start(stage);
        }
        break;
    case STG_TLNA_07:
    case STG_TLNA_17:
        stage_shadow_boxes_set(stage, tailon_a_07_shadow_boxes);
        if (message->id == STG_TLNA_07) {
            tailon_a_07_room_node_start(stage);
        } else {
            // STG_TLNA_17 takes the node but only STG_TLNA_07 draws it
            tailon_a_17_room_node_start(stage);
        }
        break;
    case STG_TLNA_08:
        tailon_a_swings_start(message->id, stage->model);
        tailon_a_08_burst_start(stage);
        shadow_mode = SHADOW_MODE_IDLE;
        break;
    case STG_TLNA_18:
        tailon_a_swings_start(message->id, stage->model);
        break;
    case STG_TLNA_99:
        tailon_a_swings_start(message->id, stage->model);
        shadow_mode = SHADOW_MODE_IDLE;
        break;
    case STG_TLNA_98:
        tailon_a_98_proximity_nodes_start(stage->model);
        tailon_a_98_orbiters_start(stage);
        tailon_a_98_plane_start(stage);
        shadow_mode = SHADOW_MODE_IDLE;
        break;
    case STG_RM_TLA01:
        rm_tailon_a_01_mesh_e_start(stage);
        rm_tailon_a_01_drops_start(stage);
        break;
    }
    return 0;
}

int tailon_a_end(Stage *stage, StageMessage *message)
{
    node_slots_release(stage->model);
    switch (message->id) {
    case STG_TLNA_03:
    case STG_TLNA_13:
        tailon_a_03_water_end(stage);
        break;
    case STG_TLNA_05:
    case STG_TLNA_15:
        tailon_a_05_water_end(stage);
        break;
    case STG_TLNA_08:
        tailon_a_08_shadow_end();
        // falls through: STG_TLNA_08's end resets the filter too
    case STG_TLNA_06:
        screen_filter_reset();
        break;
    case STG_RM_TLA01:
        screen_filter_reset();
        frame_rate_request_60();
        break;
    case STG_TLNA_04:
        shadow_projector_end(&tailon_a_masa_shadow, 0);
        break;
    }
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    // @bug logic: the shadow boxes stay set. the next stage in this slot keeps
    // them unless it sets its own
    return 0;
}

#define TLNA_08_LATE_RULES_CLOCK 0x1644

int tailon_a_draw(Stage *stage, StageMessage *message)
{
    if (message->id == STG_TLNA_08 || message->id == STG_TLNA_18 ||
        message->id == STG_TLNA_99) {
        tailon_a_swings_draw(stage, message->id);
    }
    if (message->id == STG_TLNA_08 || message->id == STG_TLNA_18) {
        stage_shadow_rules_set(stage, tailon_a_08_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tailon_a_08_rules, SHADOW_BUFFER_CASTER);
    }
    if (message->id == STG_TLNA_02 || message->id == STG_TLNA_04 ||
        message->id == STG_TLNA_12 || message->id == STG_TLNA_14) {
        tailon_a_clocks_draw(stage, message->id);
    }
    if (message->id == STG_TLNA_02 || message->id == STG_TLNA_12) {
        tailon_a_02_room_nodes_draw(stage);
    }
    if (message->id == STG_TLNA_07) {
        tailon_a_07_room_node_draw(stage);
    }
    if (message->id == STG_TLNA_04 || message->id == STG_TLNA_14) {
        tailon_a_04_room_nodes_draw(stage);
    }
    if (message->id == STG_TLNA_05 || message->id == STG_TLNA_15) {
        tailon_a_05_room_nodes_draw(stage);
    }
    if (message->id == STG_TLNA_06 || message->id == STG_TLNA_16) {
        tailon_a_06_room_nodes_draw(stage);
    }
    if (message->id == STG_TLNA_03 || message->id == STG_TLNA_13) {
        tailon_a_wires_draw(stage, message->id);
        tailon_a_03_room_nodes_draw(stage);
        tailon_a_03_rooms_3_9_45_nodes_draw(stage);
        if (message->id == STG_TLNA_03) {
            tailon_a_03_pulses_draw(stage);
        }
        stage_shadow_rules_set(stage, tailon_a_03_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tailon_a_03_rules, SHADOW_BUFFER_CASTER);
    }
    if (message->id == STG_TLNA_04 || message->id == STG_TLNA_14) {
        stage_shadow_rules_set(stage, tailon_a_04_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tailon_a_04_rules, SHADOW_BUFFER_CASTER);
    }
    if (message->id == STG_TLNA_04) {
        tailon_a_04_pulses_draw(stage);
    }
    if (message->id == STG_TLNA_05) {
        tailon_a_05_pulses_draw(stage);
    }
    if (message->id == STG_TLNA_06 || message->id == STG_TLNA_16) {
        tailon_a_spinners_draw(stage);
        if (message->id == STG_TLNA_06) {
            tailon_a_layers_draw(stage);
            tailon_a_06_pulses_draw(stage);
        }
    }
    if (message->id == STG_TLNA_08 &&
        (scene_current == BURST_SCENE || scene_current == BURST_SCENE + 1 ||
         scene_current == BURST_SCENE + 2)) {
        stage_shadow_rules_set(stage, tailon_a_08_scene_rules,
                               SHADOW_BUFFER_FOCUS);
        if (scene_clock < TLNA_08_LATE_RULES_CLOCK) {
            stage_shadow_rules_set(stage, tailon_a_08_scene_rules,
                                   SHADOW_BUFFER_CASTER);
        } else {
            stage_shadow_rules_set(stage, tailon_a_08_scene_late_rules,
                                   SHADOW_BUFFER_CASTER);
        }
        shadow_rule_slot_stages[SHADOW_BUFFER_CASTER] = stage - stages;
        shadow_rule_slot_keys[SHADOW_BUFFER_CASTER] = 0;
        tailon_a_08_shadows_step();
        tailon_a_08_burst_draw(stage);
    }
    if (message->id == STG_TLNA_06 || message->id == STG_TLNA_16) {
        tailon_a_06_scene_nodes_draw(stage);
        stage_shadow_rules_set(stage, tailon_a_06_rules, SHADOW_BUFFER_FOCUS);
        stage_shadow_rules_set(stage, tailon_a_06_rules, SHADOW_BUFFER_CASTER);
    }
    if (message->id == STG_RM_TLA01) {
        rm_tailon_a_01_drops_draw(stage);
    }
    if (message->id == STG_TLNA_01) {
        tailon_a_01_scene_node_draw(stage);
    }
    if (message->id == STG_TLNA_98) {
        tailon_a_98_proximity_nodes_draw(stage);
        tailon_a_98_orbiters_draw(stage);
        tailon_a_98_plane_draw();
        tailon_a_proximity_fog_apply();
        tailon_a_proximity_lighting_apply();
    }
    if (message->id == STG_TLNA_06) {
        tailon_a_06_box_node_draw(stage);
    }
    if (message->id == STG_TLNA_04 &&
        (scene_current == SCENE_MASA_SHADOW ||
         scene_current == SCENE_MASA_SHADOW_OTHER)) {
        shadow_projector_step(&tailon_a_masa_shadow, 0);
    }
    return 0;
}

#define SWING_PHASES_APART 100 // in draws

// STG_TLNA_08 draws a backing, face and glint with each swing body.
// STG_TLNA_99 shares its swings with the hori stages
void tailon_a_swings_start(unsigned short id, Model *model)
{
    if (id == STG_TLNA_08) {
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            node_slot_take(model, &tailon_a_swing_bodies[i], 2);
            tailon_a_swing_phases[i] = i * SWING_PHASES_APART;
        }
        node_slot_take(model, &tailon_a_swing_backings[0], 0x17);
        node_slot_take(model, &tailon_a_swing_backings[1], 0x18);
        node_slot_take(model, &tailon_a_swing_backings[2], 0x19);
        node_slot_take(model, &tailon_a_swing_faces[0], 0x1a);
        node_slot_take(model, &tailon_a_swing_faces[1], 0x1b);
        node_slot_take(model, &tailon_a_swing_faces[2], 0x1c);
        node_slot_take(model, &tailon_a_swing_glints[0], 0x1d);
        node_slot_take(model, &tailon_a_swing_glints[1], 0x1e);
        node_slot_take(model, &tailon_a_swing_glints[2], 0x1f);
        tailon_a_swing_face_alphas[0] = tailon_a_swing_face_alphas[1] =
            tailon_a_swing_face_alphas[2] = 1.0F;
    } else if (id == STG_TLNA_18) {
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            node_slot_take(model, &tailon_a_swing_bodies[i], 2);
            tailon_a_swing_phases[i] = i * SWING_PHASES_APART;
        }
    } else {
        hori_swings_take(model, 0);
    }
}

// the swing angles are the last draw's, and the MapFrame's turn is left out
void tailon_a_swing_face_alphas_update(void)
{
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    Vector view;
    Vector turned;
    vector_subtract(&view, &camera.target, &camera.position);
    vector_normalize(&view, &view);
    matrix_stack_push();
    for (unsigned int i = 0; i < HORI_SWINGS; i++) {
        matrix_load_base();
        matrix_rotate_y_radians(
            DEGREES_RADIANS(tailon_a_swing_places[i].degrees));
        matrix_rotate_x_radians(hori_swing_angles[i]);
        matrix_transform_direction(&matrix_current, &turned.x, &up.x);
        tailon_a_swing_face_alphas[i] = vector_dot_inline(&view, &turned);
        if (0.0F > tailon_a_swing_face_alphas[i]) {
            tailon_a_swing_face_alphas[i] *= -1.0F;
        }
    }
    matrix_stack_pop();
}

#define BACKING_AND_GLINT_ALPHA 0.7F
// below 1, so that the swings sort by depth in DRAW_FAR_FIRST
#define TLNA_99_SWING_ALPHA 0.999F

// STG_TLNA_08 and _18 draw their swings while the stage's first piece of mesh 0
// is in use, and those of _18 stand still. STG_TLNA_99's turn to face the
// camera
void tailon_a_swings_draw(Stage *stage, unsigned short id)
{
    Model *model = stage->model;
    if (id == STG_TLNA_08) {
        StagePiece *piece = stage->pieces;
        unsigned int found;
        for (found = 0; found < STAGE_PIECES; found++, piece++) {
            if (piece->mesh == 0) {
                break;
            }
        }
        if (found == STAGE_PIECES) {
            return;
        }
        if (!piece->used) {
            return;
        }
        tailon_a_swing_face_alphas_update();
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            hori_swing_angles[i] =
                (swing_degrees(tailon_a_swing_phases[i]) * TURN_RADIANS) *
                (1.0F / TURN_DEGREES);
            if (!world_paused) {
                tailon_a_swing_phases[i]++;
            }
        }
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            matrix_push(&map_frames[map_frame_current].to_world);
            swing_place(tailon_a_swing_places[i]);
            matrix_rotate_x_radians(hori_swing_angles[i]);
            // @bug memory: a failed node_add leaves a null node to write
            // through. if matrix_pool runs out, node_mesh_queue reads through
            // a null matrix here and below
            tailon_a_swing_bodies[i]->matrix = matrix_pool_add(&matrix_current);
            tailon_a_swing_bodies[i]->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, tailon_a_swing_bodies[i]);
            }
            node_mesh_queue(model, tailon_a_swing_bodies[i], DRAW_GROUP_FRAME);
            matrix_stack_pop();
        }
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            matrix_push(&map_frames[map_frame_current].to_world);
            const TurnedPlace &place = tailon_a_swing_places[i];
            swing_backing_translate(place.position.x, place.position.y,
                                    place.position.z);
            float radians =
                ((place.degrees * TURN_RADIANS) * (1.0F / TURN_DEGREES));
            swing_turn(radians);
            matrix_rotate_x_radians(hori_swing_angles[i]);
            tailon_a_swing_backings[i]->matrix =
                matrix_pool_add(&matrix_current);
            tailon_a_swing_backings[i]->alpha = BACKING_AND_GLINT_ALPHA;
            node_mesh_queue(model, tailon_a_swing_backings[i],
                            DRAW_GROUP_FRAME);
            matrix_stack_pop();
        }
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            matrix_push(&map_frames[map_frame_current].to_world);
            const TurnedPlace &place = tailon_a_swing_places[i];
            matrix_translate_xyz(place.position.x, place.position.y,
                                 place.position.z);
            swing_turn(
                ((place.degrees * TURN_RADIANS) * (1.0F / TURN_DEGREES)));
            swing_face_tilt(hori_swing_angles[i]);
            tailon_a_swing_faces[i]->matrix = matrix_pool_add(&matrix_current);
            tailon_a_swing_faces[i]->alpha = tailon_a_swing_face_alphas[i];
            node_mesh_queue(model, tailon_a_swing_faces[i], DRAW_GROUP_FRAME);
            matrix_stack_pop();
        }
        // a glint swings with its body, then turns about y by the camera's turn
        // less the body's. the MapFrame moves it but doesn't turn it
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            Vector origin;
            matrix_push_base();
            const TurnedPlace &place = tailon_a_swing_places[i];
            const Matrix *to_world = &map_frames[map_frame_current].to_world;
            matrix_transform_point(to_world, &origin.x, &place.position.x);
            swing_translate(origin.x, origin.y, origin.z);
            glint_turn(
                ((place.degrees * TURN_RADIANS) * (1.0F / TURN_DEGREES)));
            matrix_rotate_x_radians(hori_swing_angles[i]);
            matrix_rotate_y(camera.angle_y -
                            angle_from_degrees_by_reciprocal(place.degrees));
            tailon_a_swing_glints[i]->matrix = matrix_pool_add(&matrix_current);
            tailon_a_swing_glints[i]->alpha = BACKING_AND_GLINT_ALPHA;
            node_mesh_queue(model, tailon_a_swing_glints[i], DRAW_GROUP_FRAME);
            matrix_stack_pop();
        }
    } else if (id == STG_TLNA_18) {
        StagePiece *piece = stage->pieces;
        unsigned int found;
        for (found = 0; found < STAGE_PIECES; found++, piece++) {
            if (piece->mesh == 0) {
                break;
            }
        }
        if (found == STAGE_PIECES) {
            return;
        }
        if (!piece->used) {
            return;
        }

        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            hori_swing_angles[i] =
                (swing_degrees(tailon_a_swing_phases[i]) * TURN_RADIANS) *
                (1.0F / TURN_DEGREES);
        }
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            matrix_push(&map_frames[map_frame_current].to_world);
            const TurnedPlace &place = tailon_a_swing_places[i];
            swing_translate(place.position.x, place.position.y,
                            place.position.z);
            swing_body_turn(
                ((place.degrees * TURN_RADIANS) * (1.0F / TURN_DEGREES)));
            matrix_rotate_x_radians(hori_swing_angles[i]);
            tailon_a_swing_bodies[i]->matrix = matrix_pool_add(&matrix_current);
            tailon_a_swing_bodies[i]->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, tailon_a_swing_bodies[i]);
            }
            node_mesh_queue(model, tailon_a_swing_bodies[i], DRAW_GROUP_FRAME);
            matrix_stack_pop();
        }
    } else {
        if (scene_current == WP01_SCENE || units[0].stage == STG_TLNA_08) {
            return;
        }
        // what each swings about, in degrees about x
        float centres[HORI_SWINGS] = {15.0F, -15.0F, 0.0F};
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            hori_swing_angles[i] =
                ((swing_degrees(hori_swing_phases[i]) + centres[i]) *
                 TURN_RADIANS) *
                (1.0F / TURN_DEGREES);
            if (!world_paused) {
                hori_swing_phases[i]++;
            }
        }
        for (unsigned int i = 0; i < HORI_SWINGS; i++) {
            matrix_push(&map_frames[map_frame_current].to_world);
            swing_99_translate(tailon_a_99_swing_places[i]);
            matrix_rotate_x_radians(hori_swing_angles[i]);
            matrix_rotate_y(camera.angle_y);
            hori_swing_nodes[i]->matrix = matrix_pool_add(&matrix_current);
            hori_swing_nodes[i]->alpha = TLNA_99_SWING_ALPHA;
            node_mesh_queue(model, hori_swing_nodes[i], DRAW_GROUP_FRAME);
            matrix_stack_pop();
        }
    }
}

#define MINUTE_HAND_MESH 0
#define HOUR_HAND_MESH 1

void tailon_a_clocks_start(unsigned short id, Model *model)
{
    if (id == STG_TLNA_02) {
        return;
    }
    // @hack redundant: STG_TLNA_04 has separate takes. one loop after the
    // STG_TLNA_12 test could handle them
    if (id == STG_TLNA_04) {
        for (unsigned int i = 0; i < CLOCKS; i++) {
            node_slot_take(model, &tailon_a_clock_minute_hands[i],
                           MINUTE_HAND_MESH);
            node_slot_take(model, &tailon_a_clock_hour_hands[i],
                           HOUR_HAND_MESH);
        }
    } else if (id != STG_TLNA_12) {
        for (unsigned int i = 0; i < CLOCKS; i++) {
            node_slot_take(model, &tailon_a_clock_minute_hands[i],
                           MINUTE_HAND_MESH);
            node_slot_take(model, &tailon_a_clock_hour_hands[i],
                           HOUR_HAND_MESH);
        }
    }
}

// how far a hand turns in each minute or hour, about z the negative way
#define MINUTE_RADIANS (TURN_RADIANS / 60)
#define HOUR_RADIANS (TURN_RADIANS / 12)

void tailon_a_clocks_draw(Stage *stage, unsigned short id)
{
    Model *model = stage->model;
    // @hack redundant: the STG_TLNA_04 test adds nothing to the
    // STG_TLNA_12 test
    if (id == STG_TLNA_02 || (id != STG_TLNA_04 && id == STG_TLNA_12)) {
        return;
    }
    float minute = tailon_a_clock_minute * -MINUTE_RADIANS;
    float hour = minute * (1.0F / 12) - tailon_a_clock_hour % 12 * HOUR_RADIANS;
    for (unsigned int i = 0; i < CLOCKS; i++) {
        const TurnedPlace *clock = &tailon_a_clock_places[i];
        matrix_stack_push();
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz_in_grouped(clock->position.x, clock->position.y,
                                        clock->position.z, &matrix_current);
        matrix_rotate_y_radians(DEGREES_RADIANS(clock->degrees));
        matrix_rotate_z_radians(hour);
        // @bug memory: a failed node_add leaves a null node to write through.
        // if matrix_pool runs out, node_mesh_queue reads through a null
        // matrix here and below
        tailon_a_clock_hour_hands[i]->matrix = matrix_pool_add(&matrix_current);
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate(&clock->position.x);
        matrix_rotate_y_radians(DEGREES_RADIANS(clock->degrees));
        matrix_rotate_z_radians(minute);
        tailon_a_clock_minute_hands[i]->matrix =
            matrix_pool_add(&matrix_current);
        matrix_stack_pop();
        tailon_a_clock_minute_hands[i]->alpha = 1.0F;
        tailon_a_clock_hour_hands[i]->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, tailon_a_clock_minute_hands[i]);
            stage_node_light(stage, tailon_a_clock_hour_hands[i]);
        }
        node_mesh_queue(model, tailon_a_clock_minute_hands[i],
                        DRAW_GROUP_FRAME);
        node_mesh_queue(model, tailon_a_clock_hour_hands[i], DRAW_GROUP_FRAME);
    }
    SYSTEMTIME time;
    GetLocalTime(&time);
    tailon_a_clock_hour = (unsigned char)time.wHour;
    tailon_a_clock_minute = (unsigned char)time.wMinute;
}

#define WIRE_UNDRAWN_MESH 0x22
#define WIRE_SEGMENT_MESH 0x23
#define WIRE_TURNED_MESH 0x24

void tailon_a_wires_start(Stage *stage, short id)
{
    // @hack redundant: the takes appear twice. one shared copy serves both
    if (id == STG_TLNA_03) {
        for (unsigned int i = 0; i < WIRE_SEGMENTS; i++) {
            node_slot_take(stage->model, &tailon_a_wire_segment_nodes[i],
                           WIRE_SEGMENT_MESH);
        }
        for (unsigned int i = 0; i < WIRES; i++) {
            node_slot_take(stage->model, &tailon_a_wire_turned_nodes[i],
                           WIRE_TURNED_MESH);
        }
        for (unsigned int i = 0; i < WIRE_UNDRAWN_NODES; i++) {
            node_slot_take(stage->model, &tailon_a_wire_undrawn_nodes[i],
                           WIRE_UNDRAWN_MESH);
        }
    } else {
        for (unsigned int i = 0; i < WIRE_SEGMENTS; i++) {
            node_slot_take(stage->model, &tailon_a_wire_segment_nodes[i],
                           WIRE_SEGMENT_MESH);
        }
        for (unsigned int i = 0; i < WIRES; i++) {
            node_slot_take(stage->model, &tailon_a_wire_turned_nodes[i],
                           WIRE_TURNED_MESH);
        }
        for (unsigned int i = 0; i < WIRE_UNDRAWN_NODES; i++) {
            node_slot_take(stage->model, &tailon_a_wire_undrawn_nodes[i],
                           WIRE_UNDRAWN_MESH);
        }
    }
    tailon_a_wires_middle_joined = 0;
    tailon_a_wires_first_joined = 0;
}

// the SOBJ_TLA_GT06's moves that join the long wires or part them at once
#define WIRES_JOINED_MOVE 3
#define WIRES_APART_MOVE 1
// the stage's signals, by key, that do it point by point. WIRES_JOIN joins the
// first points and then the middles. WIRES_PART parts them in the reverse
// order, and only while WIRES_JOIN is down
#define WIRES_JOIN 0
#define WIRES_PART 1
#define FIRST_JOIN_STEPS 0xe8
#define MIDDLE_JOIN_STEPS 0x17f
#define MIDDLE_PART_STEPS 0x70
#define FIRST_PART_STEPS 0x100
// a segment's z scale for each unit of its length
#define SEGMENT_SCALE 0.1F
// the turned nodes tilt by WIRE_TILT radians for each unit by which the first
// short wire is shorter than WIRE_REST
#define WIRE_REST 3.219781F
#define WIRE_TILT 1.6412276F

// the second wire of each kind is drawn at the first's length
void tailon_a_wires_draw(Stage *stage, short id)
{
    Model *model = stage->model;
    Unit *unit = units;
    Vector *origins[WIRE_SEGMENTS] = {
        &tailon_a_short_wire_points[0][0], &tailon_a_short_wire_points[1][0],
        &tailon_a_long_wire_points[0][0],  &tailon_a_long_wire_points[1][0],
        &tailon_a_long_wire_points[0][1],  &tailon_a_long_wire_points[1][1],
        &tailon_a_long_wire_points[0][2],  &tailon_a_long_wire_points[1][2]};
    Vector forward = {0.0F, 0.0F, 1.0F, 1.0F};
    StageSignal *joining = 0;
    for (int entry = 0; entry < STAGE_SIGNALS; entry++) {
        if (stage_message.signals[entry].id == id &&
            stage_message.signals[entry].key == WIRES_JOIN) {
            joining = &stage_message.signals[entry];
            break;
        }
    }
    StageSignal *parting = 0;
    for (int index = 0; index < STAGE_SIGNALS; index++) {
        if (stage_message.signals[index].id == id &&
            stage_message.signals[index].key == WIRES_PART) {
            parting = &stage_message.signals[index];
            break;
        }
    }
    unsigned int i;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TLA_GT06) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    if (unit->move == WIRES_JOINED_MOVE) {
        tailon_a_wires_middle_joined = 1;
        tailon_a_wires_first_joined = 1;
    } else if (unit->move == WIRES_APART_MOVE) {
        tailon_a_wires_middle_joined = 0;
        tailon_a_wires_first_joined = 0;
    }

    matrix_stack_push();
    matrix_load(&map_frames[map_frame_current].to_world);
    for (i = 0; i < WIRES; i++) {
        matrix_transform_point(&matrix_current,
                               &tailon_a_short_wire_points[i][0].x,
                               &tailon_a_short_wire_anchors[i][0].x);
    }
    for (i = 0; i < WIRES; i++) {
        matrix_transform_point(&matrix_current,
                               &tailon_a_long_wire_points[i][0].x,
                               &tailon_a_long_wire_anchors[i][0].x);
    }
    matrix_load_at(&unit->matrices[0], unit->position);
    for (i = 0; i < WIRES; i++) {
        matrix_transform_point(&matrix_current,
                               &tailon_a_short_wire_points[i][1].x,
                               &tailon_a_short_wire_anchors[i][1].x);
    }
    for (i = 0; i < WIRES; i++) {
        matrix_transform_point(&matrix_current,
                               &tailon_a_long_wire_points[i][1].x,
                               &tailon_a_long_wire_anchors[i][1].x);
    }
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + 1],
                   &matrix_current);
    for (i = 0; i < WIRES; i++) {
        for (unsigned int j = 2; j < LONG_WIRE_POINTS; j++) {
            matrix_transform_point(&matrix_current,
                                   &tailon_a_long_wire_points[i][j].x,
                                   &tailon_a_long_wire_anchors[i][j].x);
        }
    }
    matrix_stack_pop();

    if (joining) {
        if (joining->steps == FIRST_JOIN_STEPS) {
            tailon_a_wires_first_joined = 1;
        } else if (joining->steps == MIDDLE_JOIN_STEPS) {
            tailon_a_wires_middle_joined = 1;
        }
    } else if (parting) {
        if (parting->steps == MIDDLE_PART_STEPS) {
            tailon_a_wires_middle_joined = 0;
        } else if (parting->steps == FIRST_PART_STEPS) {
            tailon_a_wires_first_joined = 0;
        }
    }
    if (tailon_a_wires_middle_joined) {
        for (i = 0; i < WIRES; i++) {
            Vector &point = tailon_a_long_wire_points[i][1];
            const Vector &start = tailon_a_long_wire_points[i][0];
            const Vector &end = tailon_a_long_wire_points[i][3];
            point.x = (start.x + end.x) * 0.5F;
            point.y = (start.y + end.y) * 0.5F;
            point.z = (start.z + end.z) * 0.5F;
            tailon_a_long_wire_points[i][2].x = point.x;
            tailon_a_long_wire_points[i][2].y = point.y;
            tailon_a_long_wire_points[i][2].z = point.z;
        }
    }
    if (tailon_a_wires_first_joined) {
        for (i = 0; i < WIRES; i++) {
            Vector &point = tailon_a_long_wire_points[i][1];
            const Vector &start = tailon_a_long_wire_points[i][0];
            const Vector &end = tailon_a_long_wire_points[i][2];
            point.x = (start.x + end.x) * 0.5F;
            point.y = (start.y + end.y) * 0.5F;
            point.z = (start.z + end.z) * 0.5F;
        }
    }
    float short_length = sqrtf(vector_distance_squared_inline(
        &tailon_a_short_wire_points[0][0], &tailon_a_short_wire_points[0][1]));
    float long_lengths[LONG_WIRE_POINTS - 1];
    long_lengths[0] = sqrtf(vector_distance_squared_inline(
        &tailon_a_long_wire_points[0][0], &tailon_a_long_wire_points[0][1]));
    long_lengths[1] = sqrtf(vector_distance_squared_inline(
        &tailon_a_long_wire_points[0][1], &tailon_a_long_wire_points[0][2]));
    long_lengths[2] = sqrtf(vector_distance_squared_inline(
        &tailon_a_long_wire_points[0][2], &tailon_a_long_wire_points[0][3]));
    float scales[WIRE_SEGMENTS], tilts[WIRE_SEGMENTS], turns[WIRE_SEGMENTS];
    scales[0] = scales[1] = (short_length * SEGMENT_SCALE);
    scales[2] = scales[3] = (long_lengths[0] * SEGMENT_SCALE);
    scales[4] = scales[5] = (long_lengths[1] * SEGMENT_SCALE);
    scales[6] = scales[7] = (long_lengths[2] * SEGMENT_SCALE);
    Vector apart;
    vector_subtract(&apart, &tailon_a_short_wire_points[0][1],
                    &tailon_a_short_wire_points[0][0]);
    vector_turn_and_tilt(&forward, &apart, &tilts[0], &turns[0]);
    vector_subtract(&apart, &tailon_a_short_wire_points[1][1],
                    &tailon_a_short_wire_points[1][0]);
    vector_turn_and_tilt(&forward, &apart, &tilts[1], &turns[1]);
    vector_subtract(&apart, &tailon_a_long_wire_points[0][1],
                    &tailon_a_long_wire_points[0][0]);
    vector_turn_and_tilt(&forward, &apart, &tilts[2], &turns[2]);
    vector_subtract(&apart, &tailon_a_long_wire_points[1][1],
                    &tailon_a_long_wire_points[1][0]);
    vector_turn_and_tilt(&forward, &apart, &tilts[3], &turns[3]);
    vector_subtract(&apart, &tailon_a_long_wire_points[0][2],
                    &tailon_a_long_wire_points[0][1]);
    vector_turn_and_tilt(&forward, &apart, &tilts[4], &turns[4]);
    vector_subtract(&apart, &tailon_a_long_wire_points[1][2],
                    &tailon_a_long_wire_points[1][1]);
    vector_turn_and_tilt(&forward, &apart, &tilts[5], &turns[5]);
    vector_subtract(&apart, &tailon_a_long_wire_points[0][3],
                    &tailon_a_long_wire_points[0][2]);
    vector_turn_and_tilt(&forward, &apart, &tilts[6], &turns[6]);
    vector_subtract(&apart, &tailon_a_long_wire_points[1][3],
                    &tailon_a_long_wire_points[1][2]);
    vector_turn_and_tilt(&forward, &apart, &tilts[7], &turns[7]);

    matrix_stack_push();
    for (i = 0; i < WIRE_SEGMENTS; i++) {
        ModelNode *node = tailon_a_wire_segment_nodes[i];
        const Vector *origin = origins[i];
        matrix_load_base();
        wire_translate(origin->x, origin->y, origin->z);
        wire_turn(turns[i]);
        wire_tilt(tilts[i]);
        matrix_scale(1.0F, 1.0F, scales[i]);
        // @bug memory: a failed node_add leaves a null node to write through.
        // if matrix_pool runs out, node_mesh_queue reads through a null
        // matrix here and below
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, node);
        }
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    float tilt = ((WIRE_REST - short_length) * WIRE_TILT);
    for (i = 0; i < WIRES; i++) {
        ModelNode *node = tailon_a_wire_turned_nodes[i];
        const TurnedPlace &place = tailon_a_wire_places[i];
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(place.position.x, place.position.y,
                             place.position.z);
        // @hack spelling: double parentheses surround a handwritten conversion
        // that DEGREES_RADIANS covers
        wire_turn((((place.degrees * TURN_RADIANS)) * (1.0F / TURN_DEGREES)));
        wire_tilt(tilt);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, node);
        }
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

#define SPINNER_MESH 0x10
#define SPINNERS_APART (ANGLE_TURN / 16)
#define SPINNER_STEP 0x200 // the turn at each draw while the world runs

void tailon_a_spinners_start(Stage *stage)
{
    for (unsigned int i = 0; i < SPINNERS; i++) {
        node_slot_take(stage->model, &tailon_a_spinner_nodes[i], SPINNER_MESH);
        tailon_a_spinner_angles[i] = (i * SPINNERS_APART) & (ANGLE_TURN - 1);
    }
}

// the spinners are drawn while the stage's first piece of mesh 6 is in use
void tailon_a_spinners_draw(Stage *stage)
{
    StagePiece *piece = stage->pieces;
    unsigned int i;
    for (i = 0; i < STAGE_PIECES; i++, piece++) {
        if (piece->mesh == 6) {
            break;
        }
    }
    if (i == STAGE_PIECES) {
        return;
    }
    if (!piece->used) {
        return;
    }
    matrix_stack_push();
    for (unsigned int j = 0; j < SPINNERS; j++) {
        Vector *place = &tailon_a_spinner_places[j];
        ModelNode *node = tailon_a_spinner_nodes[j];
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(place->x, place->y, place->z);
        matrix_rotate_y(tailon_a_spinner_angles[j]);
        // @bug memory: a failed node_add leaves a null node to write through.
        // if matrix_pool runs out, node_mesh_queue reads through a null
        // matrix
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = 0;
        if (!world_paused) {
            stage_node_light(stage, node);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        if (!world_paused) {
            tailon_a_spinner_angles[j] =
                (tailon_a_spinner_angles[j] + SPINNER_STEP) & (ANGLE_TURN - 1);
        }
    }
    matrix_stack_pop();
}

#define FIRST_LAYER_MESH 0x14
#define SECOND_LAYER_MESH 0x15
// each unpaused draw randomizes the next alpha between the layer's minimum
// and minimum plus spread. even the first layer with zero spread takes a roll
#define FIRST_LAYER_LEAST 0.02F
#define FIRST_LAYER_SPREAD 0.0F
#define SECOND_LAYER_LEAST 0.37F
#define SECOND_LAYER_SPREAD 0.08F

void tailon_a_layers_start(Stage *stage)
{
    node_slot_take(stage->model, &tailon_a_layer_nodes[0], FIRST_LAYER_MESH);
    node_slot_take(stage->model, &tailon_a_layer_nodes[1], SECOND_LAYER_MESH);
    tailon_a_second_layer_alpha = SECOND_LAYER_LEAST;
    tailon_a_first_layer_alpha = FIRST_LAYER_LEAST;
}

void tailon_a_layers_draw(Stage *stage)
{
    matrix_stack_push();
    const Matrix *to_world = &map_frames[map_frame_current].to_world;
    for (unsigned int i = 0; i < LAYERS; i++) {
        ModelNode *node = tailon_a_layer_nodes[i];
        matrix_load(to_world);
        // @bug memory: a failed node_add leaves a null node to write through.
        // if matrix_pool runs out, node_mesh_queue reads through a null
        // matrix
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha =
            i != 0 ? tailon_a_second_layer_alpha : tailon_a_first_layer_alpha;
        node->states = 0;
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        tailon_a_second_layer_alpha =
            random_fraction() * SECOND_LAYER_SPREAD + SECOND_LAYER_LEAST;
        tailon_a_first_layer_alpha =
            random_fraction() * FIRST_LAYER_SPREAD + FIRST_LAYER_LEAST;
    }
}
