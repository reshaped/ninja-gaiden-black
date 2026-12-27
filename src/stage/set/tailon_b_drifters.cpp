// shadow of CHAR_GARRA in STG_TLNB_04, drifters in STG_RM_TLB01, and falling
// spinners in STG_TLNB_05 with their sparks

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/billboard.h"
#include "render/color.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/falling_piece.h"
#include "stage/set/tailon_b.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define DRIFTERS 16
#define FALLING_PIECES 32
#define FANS 6
#define SPINNERS 10

// the drifters of both stages turn by these angles a frame
#define DRIFTER_TURN_X_SPEED 0x600
#define DRIFTER_TURN_Y_SPEED 0x500

// a drifter or a spinner. STG_RM_TLB01's drifters are in the world, and all of
// STG_TLNB_05's are in the spinners' space
struct Tumbler {
    Vector position;
    Vector velocity; // per frame
    int turn_x; // angles, kept below ANGLE_TURN
    int turn_y;
    int turn_x_speed; // per frame
    int turn_y_speed;
    float scale; // the resets set it. nothing reads it
    short bounces; // the frames a spinner has been below SPINNER_FLOOR
    char pad_36[0xa];
};

void rm_tailon_b_01_drifters_reset(void);
void rm_tailon_b_01_falling_pieces_start(void);

// where each drifter starts, in the world
Vector rm_tailon_b_01_drifter_places[DRIFTERS] = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_drifter_places.inc"
};

// the world position that the nodes of meshes 0x19 through 0x1c share
Vector rm_tailon_b_01_mesh_19_place = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_mesh_19_place.inc"
};

// second flash position outside the break
Vector rm_tailon_b_01_second_flash_place = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_second_flash_place.inc"
};

// second flash position from SECOND_FLASH_BREAK_FROM until
// SECOND_FLASH_BREAK_UNTIL
Vector rm_tailon_b_01_second_flash_break_place = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_second_flash_break_place.inc"
};

Vector rm_tailon_b_01_fan_place = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_fan_place.inc"
};

// the world position that the nodes of meshes 0x1d, 0x1e, 0x20 and 0x21 share
Vector rm_tailon_b_01_swell_place = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_swell_place.inc"
};

// each fan's angles. it turns about y by the first, about z, and then about y
// by the second
unsigned short rm_tailon_b_01_fan_turns_first[FANS] = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_fan_turns_first.inc"
};

unsigned short rm_tailon_b_01_fan_turns_second[FANS] = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_fan_turns_second.inc"
};

unsigned short rm_tailon_b_01_fan_turns_z[FANS] = {
#include "stage/set/tailon_b_drifters/rm_tailon_b_01_fan_turns_z.inc"
};

Vector unread_441020 = {
#include "stage/set/tailon_b_drifters/unread_441020.inc"
};

// where each spinner and its drifter start, in the spinners' space. w is the
// spinner's first turn about x, in degrees
Vector tailon_b_05_spinner_places[SPINNERS] = {
#include "stage/set/tailon_b_drifters/tailon_b_05_spinner_places.inc"
};

float tailon_b_05_spark_color[4] = {
#include "stage/set/tailon_b_drifters/tailon_b_05_spark_color.inc"
};

Tumbler rm_tailon_b_01_drifters[DRIFTERS];

ModelNode *rm_tailon_b_01_flash_node;

ModelNode *rm_tailon_b_01_mesh_19_node;

ModelNode *rm_tailon_b_01_mesh_1e_node;

Tumbler tailon_b_05_spinners[SPINNERS];

ModelNode *rm_tailon_b_01_mesh_18_node;

// the whole node, drawn until BREAK_AT
ModelNode *rm_tailon_b_01_mesh_0_node;

ModelNode *rm_tailon_b_01_mesh_17_node;

ModelNode *rm_tailon_b_01_mesh_1a_node;

ModelNode *rm_tailon_b_01_mesh_16_node;

ModelNode *rm_tailon_b_01_mesh_21_node;

// the drifters that fly out from the spinners. nothing draws them
Tumbler tailon_b_05_drifters[SPINNERS];

ModelNode *rm_tailon_b_01_fan_nodes[FANS];

// nothing draws them
ModelNode *rm_tailon_b_01_mesh_d_nodes[FALLING_PIECES];

ModelNode *rm_tailon_b_01_mesh_20_node;

ModelNode *rm_tailon_b_01_mesh_1b_node;

ModelNode *rm_tailon_b_01_drifter_nodes[DRIFTERS];

// of mesh 1, drawn from BREAK_AT on
ModelNode *rm_tailon_b_01_broken_node;

ModelNode *rm_tailon_b_01_mesh_1c_node;

ModelNode *rm_tailon_b_01_mesh_1d_node;

// set by rm_tailon_b_01_falling_pieces_start. nothing reads them
FallingPiece rm_tailon_b_01_falling_pieces[FALLING_PIECES];

ModelNode *rm_tailon_b_01_second_flash_node;

// the keys of STG_TLNB_04's signals to take the shadow away and give it back
#define GARRA_SHADOW_OFF_KEY 0
#define GARRA_SHADOW_ON_KEY 1

void tailon_b_04_garra_shadow_set(void)
{
    Unit *unit = units;
    StageSignal *off = stage_signal_find(STG_TLNB_04, GARRA_SHADOW_OFF_KEY);
    StageSignal *on = stage_signal_find(STG_TLNB_04, GARRA_SHADOW_ON_KEY);
    unsigned int i;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_GARRA) {
            break;
        }
    }
    if (i == UNITS) {
        return;
    }
    // @bug logic: the on signal does nothing, as the shadow is cast anyway
    if (off) {
        unit->casts_shadow = 0;
    } else if (on) {
        unit->casts_shadow = 1;
    } else {
        unit->casts_shadow = 1;
    }
}

void rm_tailon_b_01_drifters_start(Stage *stage)
{
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_0_node, 0);
    node_slot_take(stage->model, &rm_tailon_b_01_broken_node, 1);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[0], 2);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[1], 3);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[2], 4);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[3], 5);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[4], 6);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[5], 7);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[6], 8);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[7], 9);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[8], 0xa);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[9], 0xb);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[10], 0xc);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[11], 0xe);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[12], 0xf);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[13], 0x10);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[14], 0x11);
    node_slot_take(stage->model, &rm_tailon_b_01_drifter_nodes[15], 0x12);
    for (unsigned int i = 0; i < FALLING_PIECES; i++) {
        node_slot_take(stage->model, &rm_tailon_b_01_mesh_d_nodes[i], 0xd);
    }
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_16_node, 0x16);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_17_node, 0x17);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_18_node, 0x18);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_19_node, 0x19);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_1a_node, 0x1a);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_1b_node, 0x1b);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_1c_node, 0x1c);
    node_slot_take(stage->model, &rm_tailon_b_01_second_flash_node, 0x1f);
    node_slot_take(stage->model, &rm_tailon_b_01_flash_node, 0x1f);
    for (unsigned int i = 0; i < FANS; i++) {
        node_slot_take(stage->model, &rm_tailon_b_01_fan_nodes[i], 0x22);
    }
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_1d_node, 0x1d);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_1e_node, 0x1e);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_20_node, 0x20);
    node_slot_take(stage->model, &rm_tailon_b_01_mesh_21_node, 0x21);
    rm_tailon_b_01_drifters_reset();
    rm_tailon_b_01_falling_pieces_start();
}

#define SWELL_TRANSLATE(x, y, z)                                               \
    do {                                                                       \
        float *m = matrix_current.m;                                           \
        float pair;                                                            \
        float rest0 = (y) * m[4];                                              \
        pair = (x) * m[0];                                                     \
        pair += m[8] * (z);                                                    \
        m[12] = pair + rest0 + m[12];                                          \
        ++m;                                                                   \
        float rest1 = m[8] * (z);                                              \
        pair = (x) * m[0];                                                     \
        pair += (y) * m[4];                                                    \
        m[12] = pair + rest1 + m[12];                                          \
        ++m;                                                                   \
        float rest2 = m[8] * (z);                                              \
        pair = (x) * m[0];                                                     \
        pair += (y) * m[4];                                                    \
        m[12] = pair + rest2 + m[12];                                          \
    } while (0)

// scale x and z by grow squared
static inline void swell_second_scale(float *m, float grow)
{
    for (int i = 0; i < 3; i++, ++m) {
        m[MATRIX_ROW_X - MATRIX_ROW_Z] =
            m[MATRIX_ROW_X - MATRIX_ROW_Z] * grow * grow;
        m[0] = m[0] * grow * grow;
    }
}

// scale x by scale and z by grow squared
static inline void swell_first_scale(float *m, float scale, float grow)
{
    float *x = m;
    float *z = x + MATRIX_ROW_Z;
    for (int i = 0; i < 3; ++i, ++x, ++z) {
        *x *= scale;
        *z = *z * grow * grow;
    }
}

// @hack spelling: open-code the turn with sin_cos_single and save -s after the
// first component, though matrix_rotate_y_inline covers it
static inline void fan_rotate_y(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    Matrix *matrix = &matrix_current;
    int row = MATRIX_ROW_Z;
    float *other = matrix_current.m;
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = other[0] * s + x * c;
    matrix->m[row + 1] = other[1] * s + y * c;
    matrix->m[row + 2] = other[2] * s + z * c;
    other[0] = ((-s) * x) + other[0] * c;
    other[1] = turned_back(y, other[1], s, c);
    other[2] = turned_back(z, other[2], s, c);
}

// @hack spelling: hand-expanded turn with no final cast on radians and a
// repeated -s, rather than a call to matrix_rotate_y_inline
static inline void swell_second_face(int angle)
{
    float a = (((float)angle) * ANGLE_TO_RADIANS);
    float c = cos(a);
    float s = sinf(a);
    Matrix *matrix = &matrix_current;
    int row = MATRIX_ROW_Z;
    float *other = matrix_current.m;
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = other[0] * s + x * c;
    matrix->m[row + 1] = other[1] * s + y * c;
    matrix->m[row + 2] = other[2] * s + z * c;
    other[0] = ((-s) * x) + other[0] * c;
    other[1] = (-s) * y + (other[1] * c);
    other[2] = (-s) * z + (other[2] * c);
}

static inline void swell_third_face(int angle)
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
    Matrix *matrix = &matrix_current;
    int row = MATRIX_ROW_Z;
    float *other = matrix_current.m;
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = other[0] * s + (x * c);
    matrix->m[row + 1] = other[1] * s + (y * c);
    matrix->m[row + 2] = other[2] * s + (z * c);
    other[0] = ((-s) * x) + other[0] * c;
    other[1] = ((-s) * y) + other[1] * c;
    other[2] = ((-s) * z) + other[2] * c;
}

static inline void swell_first_face_rows(Matrix *matrix, int row, int other,
                                         float sine, const float &s, float c)
{
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + (x * c);
    matrix->m[row + 1] = matrix->m[other + 1] * s + (y * c);
    matrix->m[row + 2] = matrix->m[other + 2] * s + (z * c);
    sine = -sine;
    matrix->m[other] = (sine * x) + matrix->m[other] * c;
    const float &other_y = (sine * y) + matrix->m[other + 1] * c;
    const float &other_z = (sine * z) + matrix->m[other + 2] * c;
    matrix->m[other + 1] = other_y;
    matrix->m[other + 2] = other_z;
}

static inline void swell_first_face(float radians)
{
    float cosine = cos(radians);
    float sine = sinf(radians);
    swell_first_face_rows(&matrix_current, MATRIX_ROW_Z, MATRIX_ROW_X, sine,
                          sine, cosine);
}

static inline void swell_first_tilt_rows(Matrix *matrix, int row, int other,
                                         const volatile float &tilt, float c)
{
    float component = matrix->m[row];
    float x = component;
    float y = matrix->m[row + 1];
    float s = tilt;
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + (x * c);
    matrix->m[row + 1] = matrix->m[other + 1] * s + (y * c);
    matrix->m[row + 2] = matrix->m[other + 2] * s + (z * c);
    float last = tilt;
    component = -last;
    matrix->m[other] = (x * component) + (matrix->m[other] * c);
    matrix->m[other + 1] = (y * component) + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = (z * component) + (matrix->m[other + 2] * c);
}

// save the sine in tilt for swell_second_tilt
static inline void swell_first_tilt(float radians, volatile float &tilt)
{
    float c = cosf(radians);
    tilt = sinf(radians);
    swell_first_tilt_rows(&matrix_current, MATRIX_ROW_Y, MATRIX_ROW_Z, tilt, c);
}

// reuse the first tilt's sine
static inline void swell_second_tilt(float radians, const volatile float &tilt)
{
    float s = tilt;
    float c = cosf(radians);
    Matrix *matrix = &matrix_current;
    int row = MATRIX_ROW_Y;
    int other = MATRIX_ROW_Z;
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + x * c;
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + y * c;
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + z * c;
    matrix->m[other] = ((-s) * x) + matrix->m[other] * c;
    matrix->m[other + 1] = (-s) * y + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = (-s) * z + (matrix->m[other + 2] * c);
}

static inline void swell_translate(const Vector *v)
{
    SWELL_TRANSLATE(v->x, v->y, v->z);
}

static inline void swell_first_translate(float x, float y)
{
    SWELL_TRANSLATE(x, y, rm_tailon_b_01_swell_place.z);
}

// queue the node for mesh 0x20 and leave the current matrix ready for mesh 0x21
//
// @hack link: __forceinline in place of inline keeps the call inside
// rm_tailon_b_01_drifters_draw
static __forceinline void swell_20_draw(Stage *stage, float grow, float shown,
                                        unsigned int &j)
{
    TextureAnimationSet *set;
    TextureAnimation *animation;
    float scale = grow * 0.8F + 1.0F;
    matrix_scale(scale, scale, scale);
    if (rm_tailon_b_01_mesh_20_node->animations) {
        set = rm_tailon_b_01_mesh_20_node->animations->set;
        if (set) {
            animation = set->first;
            for (j = 0; j < set->count && animation; j++) {
                texture_animation_tick(animation, set, j);
                animation = animation->next;
            }
        }
    }
    texture_animations_queue(&rm_tailon_b_01_mesh_20_node->states,
                             rm_tailon_b_01_mesh_20_node->animations);
    rm_tailon_b_01_mesh_20_node->matrix = matrix_pool_add(&matrix_current);
    rm_tailon_b_01_mesh_20_node->alpha = shown;
    node_mesh_queue(stage->model, rm_tailon_b_01_mesh_20_node,
                    DRAW_GROUP_FRAME);

    matrix_load(&matrix_base);
    swell_translate(&rm_tailon_b_01_swell_place);
    {
        float s, c;
        sin_cos_single(ANGLE_RADIANS(camera.angle_y), &s, &c);
        Matrix *matrix = &matrix_current;
        float *other = matrix_current.m;
        float x = matrix->m[MATRIX_ROW_Z];
        float y = matrix->m[MATRIX_ROW_Z + 1];
        float z = matrix->m[MATRIX_ROW_Z + 2];
        matrix->m[MATRIX_ROW_Z] = other[0] * s + (x * c);
        matrix->m[MATRIX_ROW_Z + 1] = other[1] * s + (y * c);
        matrix->m[MATRIX_ROW_Z + 2] = other[2] * s + (z * c);
        other[0] = (-s) * x + (other[0] * c);
        other[1] = ((-s) * y) + other[1] * c;
        other[2] = ((-s) * z) + other[2] * c;
    }
    matrix_scale(scale, scale, scale);
}

// the names below in _AT, _AFTER, _FROM and _UNTIL are values of scene_clock

// the broken node and the drifters take the whole node's place
#define BREAK_AT 1080
// meshes 0x16 to 0x18 show one at a time before the break
#define MESH_16_AFTER 1020
#define MESH_17_FROM 1050
#define MESH_18_FROM 1065
// meshes 0x19 to 0x1c, the second flash and the fans show after this
#define LATE_NODES_AFTER 900
// meshes 0x19 to 0x1b shrink along x and y
#define MESH_19_SHRINK_FROM 1170
#define MESH_19_SHRINK_UNTIL 1290
#define SECOND_FLASH_BREAK_FROM 1020
#define SECOND_FLASH_BREAK_UNTIL 1155
#define SECOND_FLASH_ALPHA 0.75F
#define FLASH_AFTER 1075
#define FLASH_UNTIL 1090
#define FLASH_PLANE_SCALE 0.2F
#define FLASH_PLANE_DISTANCE 0.3F
#define FAN_FADE_FROM 1120
#define FAN_FADE_UNTIL 1160
// grow starts at 1 and gains 1 every GROW_STEPS. meshes 0x1d and 0x1e grow
// quadratically along x and z. meshes 0x20 and 0x21 grow linearly along all
// axes. they fade in until SHOWN_FROM and go on growing after it
#define GROW_STEPS 60
#define SHOWN_FROM 1110
// the turn about x of the nodes of meshes 0x1d and 0x1e
#define SWELL_TILT_DEGREES 337.5F

void rm_tailon_b_01_drifters_draw(Stage *stage)
{
    // @hack redundant: a volatile holds the sine for the tilts, and each
    // use reads it back. the alternative is a matrix_rotate_x_radians call
    // for each tilt
    volatile float tilt;
    unsigned int i;
    unsigned int j;
    if (!world_paused && scene_clock >= BREAK_AT) {
        Tumbler *drifter = rm_tailon_b_01_drifters;
        for (i = 0; i < DRIFTERS; i++, drifter++) {
            vector_add(&drifter->position, &drifter->position,
                       &drifter->velocity);
            drifter->turn_x += drifter->turn_x_speed;
            drifter->turn_y += drifter->turn_y_speed;
            drifter->turn_x &= ANGLE_TURN - 1;
            drifter->turn_y &= ANGLE_TURN - 1;
        }
    }
    matrix_stack_push();
    matrix_load(&matrix_base);
    if (scene_clock < BREAK_AT) {
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        rm_tailon_b_01_mesh_0_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_0_node->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, rm_tailon_b_01_mesh_0_node);
        }
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_0_node,
                        DRAW_GROUP_FRAME);
    } else {
        rm_tailon_b_01_broken_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_broken_node->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, rm_tailon_b_01_broken_node);
        }
        node_mesh_queue(stage->model, rm_tailon_b_01_broken_node,
                        DRAW_GROUP_FRAME);
        for (unsigned int k = 0; k < DRIFTERS; ++k) {
            Tumbler *drifter = &rm_tailon_b_01_drifters[k];
            matrix_load(&matrix_base);
            matrix_translate(&drifter->position.x);
            matrix_rotate_y(drifter->turn_y);
            matrix_rotate_x(drifter->turn_x);
            rm_tailon_b_01_drifter_nodes[k]->matrix =
                matrix_pool_add(&matrix_current);
            rm_tailon_b_01_drifter_nodes[k]->alpha = 1.0F;
            if (!world_paused) {
                stage_node_light(stage, rm_tailon_b_01_drifter_nodes[k]);
            }
            node_mesh_queue(stage->model, rm_tailon_b_01_drifter_nodes[k],
                            DRAW_GROUP_FRAME);
        }
    }
    if (scene_clock < BREAK_AT && scene_clock > MESH_16_AFTER) {
        ModelNode *node;
        if (scene_clock < MESH_17_FROM) {
            node = rm_tailon_b_01_mesh_16_node;
        } else if (scene_clock < MESH_18_FROM) {
            node = rm_tailon_b_01_mesh_17_node;
        } else {
            node = rm_tailon_b_01_mesh_18_node;
        }
        matrix_load(&matrix_base);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        if (!world_paused) {
            stage_node_light(stage, node);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
    }
    TextureAnimationSet *set;
    TextureAnimation *animation;
    if (scene_clock > LATE_NODES_AFTER) {
        matrix_load(&matrix_base);
        matrix_translate(&rm_tailon_b_01_mesh_19_place.x);
        matrix_rotate_x(3 * ANGLE_TURN / 4);
        float size;
        if (scene_clock < MESH_19_SHRINK_FROM) {
            size = 1.0F;
        } else if (scene_clock < MESH_19_SHRINK_UNTIL) {
            size = (scene_clock - MESH_19_SHRINK_FROM) *
                   (1.0F / (MESH_19_SHRINK_UNTIL - MESH_19_SHRINK_FROM));
            size = 1.0F - size;
        } else {
            size = 0.0F;
        }
        if (!world_paused) {
            if (rm_tailon_b_01_mesh_19_node->animations) {
                texture_animations_tick(
                    rm_tailon_b_01_mesh_19_node->animations);
            }
            texture_animations_queue(&rm_tailon_b_01_mesh_19_node->states,
                                     rm_tailon_b_01_mesh_19_node->animations);
            if (rm_tailon_b_01_mesh_1a_node->animations) {
                texture_animations_tick(
                    rm_tailon_b_01_mesh_1a_node->animations);
            }
            texture_animations_queue(&rm_tailon_b_01_mesh_1a_node->states,
                                     rm_tailon_b_01_mesh_1a_node->animations);
            if (rm_tailon_b_01_mesh_1b_node->animations) {
                texture_animations_tick(
                    rm_tailon_b_01_mesh_1b_node->animations);
            }
            texture_animations_queue(&rm_tailon_b_01_mesh_1b_node->states,
                                     rm_tailon_b_01_mesh_1b_node->animations);
            if (rm_tailon_b_01_mesh_1c_node->animations) {
                texture_animations_tick(
                    rm_tailon_b_01_mesh_1c_node->animations);
            }
            texture_animations_queue(&rm_tailon_b_01_mesh_1c_node->states,
                                     rm_tailon_b_01_mesh_1c_node->animations);
        }
        matrix_scale(size * 2.0F, size, 3.0F);
        rm_tailon_b_01_mesh_19_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_19_node->alpha = 1.0F;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_19_node,
                        DRAW_GROUP_FRAME);
        matrix_scale(size * 2.0F, size, 1.0F / 3.0F);
        matrix_rotate_z(camera.angle_y);
        rm_tailon_b_01_mesh_1a_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_1a_node->alpha = 1.0F;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_1a_node,
                        DRAW_GROUP_FRAME);
        rm_tailon_b_01_mesh_1b_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_1b_node->alpha = 1.0F;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_1b_node,
                        DRAW_GROUP_FRAME);

        matrix_load(&matrix_base);
        matrix_translate(&rm_tailon_b_01_mesh_19_place.x);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(1.0F, 2.0F, 1.0F);
        rm_tailon_b_01_mesh_1c_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_1c_node->alpha = 1.0F;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_1c_node,
                        DRAW_GROUP_FRAME);

        matrix_load(&matrix_base);
        if (scene_clock >= SECOND_FLASH_BREAK_FROM &&
            scene_clock < SECOND_FLASH_BREAK_UNTIL) {
            matrix_translate(&rm_tailon_b_01_second_flash_break_place.x);
        } else {
            matrix_translate(&rm_tailon_b_01_second_flash_place.x);
        }
        matrix_rotate_y(camera.angle_y);
        matrix_scale(2.0F, 2.0F, 1.0F);
        rm_tailon_b_01_second_flash_node->matrix =
            matrix_pool_add(&matrix_current);
        rm_tailon_b_01_second_flash_node->alpha = SECOND_FLASH_ALPHA;
        node_mesh_queue(stage->model, rm_tailon_b_01_second_flash_node,
                        DRAW_GROUP_FRAME);

        if (scene_clock > FLASH_AFTER && scene_clock < FLASH_UNTIL) {
            float flash = (scene_clock - FLASH_AFTER) *
                          (1.0F / (FLASH_UNTIL - FLASH_AFTER));
            flash = 1.0F - flash;
            __declspec(align(16)) Matrix plane;
            matrix_camera_plane(&plane, FLASH_PLANE_SCALE, FLASH_PLANE_SCALE,
                                0.0F, 0.0F, FLASH_PLANE_DISTANCE);
            matrix_load(&plane);
            rm_tailon_b_01_flash_node->matrix =
                matrix_pool_add(&matrix_current);
            rm_tailon_b_01_flash_node->alpha = flash;
            node_mesh_queue(stage->model, rm_tailon_b_01_flash_node,
                            DRAW_GROUP_FRAME);
        }
        float fade;
        if (scene_clock < FAN_FADE_FROM) {
            fade = 1.0F;
        } else if (scene_clock < FAN_FADE_UNTIL) {
            fade = (scene_clock - FAN_FADE_FROM) *
                   (1.0F / (FAN_FADE_UNTIL - FAN_FADE_FROM));
            fade = 1.0F - fade;
        } else {
            fade = 0.0F;
        }
        for (i = 0; i < FANS; i++) {
            matrix_load(&matrix_base);
            matrix_translate(&rm_tailon_b_01_fan_place.x);
            matrix_rotate_y(rm_tailon_b_01_fan_turns_first[i]);
            matrix_rotate_z(rm_tailon_b_01_fan_turns_z[i]);
            fan_rotate_y(rm_tailon_b_01_fan_turns_second[i]);
            matrix_scale(0.7F, 1.5F, 1.0F);
            // @bug logic: the fans and meshes 0x1d, 0x1e, 0x20 and 0x21 animate
            // on while the world is paused. only the ticks of meshes 0x19 to
            // 0x1c test world_paused
            if (rm_tailon_b_01_fan_nodes[i]->animations) {
                set = rm_tailon_b_01_fan_nodes[i]->animations->set;
                if (set) {
                    animation = set->first;
                    for (j = 0; j < set->count && animation; j++) {
                        texture_animation_tick(animation, set, j);
                        animation = animation->next;
                    }
                }
            }
            texture_animations_queue(&rm_tailon_b_01_fan_nodes[i]->states,
                                     rm_tailon_b_01_fan_nodes[i]->animations);
            rm_tailon_b_01_fan_nodes[i]->matrix =
                matrix_pool_add(&matrix_current);
            rm_tailon_b_01_fan_nodes[i]->alpha = fade;
            node_mesh_queue(stage->model, rm_tailon_b_01_fan_nodes[i],
                            DRAW_GROUP_FRAME);
        }
    }
    if (scene_clock > BREAK_AT) {
        float gone = scene_clock - BREAK_AT;
        float grow = gone * (1.0F / GROW_STEPS) + 1.0F;
        float shown;
        const Vector &p = rm_tailon_b_01_swell_place;
        if (scene_clock < SHOWN_FROM) {
            shown = gone * (1.0F / (SHOWN_FROM - BREAK_AT));
        } else {
            shown = 1.0F;
        }
        matrix_load(&matrix_base);
        swell_first_translate(p.x, p.y);
        // @hack spelling: extra parentheses surround the cast and the product.
        // the shorter spelling is (float)camera.angle_y * ANGLE_TO_RADIANS
        swell_first_face((((float)camera.angle_y) * ANGLE_TO_RADIANS));
        swell_first_tilt(radians_from_degrees(SWELL_TILT_DEGREES), tilt);
        float scale = grow * grow;
        swell_first_scale(matrix_current.m, scale, grow);
        if (rm_tailon_b_01_mesh_1d_node->animations) {
            texture_animations_tick(rm_tailon_b_01_mesh_1d_node->animations);
        }
        texture_animations_queue(&rm_tailon_b_01_mesh_1d_node->states,
                                 rm_tailon_b_01_mesh_1d_node->animations);
        rm_tailon_b_01_mesh_1d_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_1d_node->alpha = 1.0F;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_1d_node,
                        DRAW_GROUP_FRAME);

        matrix_load(&matrix_base);
        swell_translate(&rm_tailon_b_01_swell_place);
        swell_second_face(camera.angle_y);
        swell_second_tilt(radians_from_degrees(SWELL_TILT_DEGREES), tilt);
        swell_second_scale(matrix_current.m + MATRIX_ROW_Z, grow);
        if (rm_tailon_b_01_mesh_1e_node->animations) {
            set = rm_tailon_b_01_mesh_1e_node->animations->set;
            if (set) {
                animation = set->first;
                for (j = 0; j < set->count && animation; j++) {
                    texture_animation_tick(animation, set, j);
                    animation = animation->next;
                }
            }
        }
        texture_animations_queue(&rm_tailon_b_01_mesh_1e_node->states,
                                 rm_tailon_b_01_mesh_1e_node->animations);
        rm_tailon_b_01_mesh_1e_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_1e_node->alpha = 1.0F;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_1e_node,
                        DRAW_GROUP_FRAME);

        matrix_load(&matrix_base);
        swell_translate(&rm_tailon_b_01_swell_place);
        swell_third_face(camera.angle_y);
        swell_20_draw(stage, grow, shown, j);
        if (rm_tailon_b_01_mesh_21_node->animations) {
            set = rm_tailon_b_01_mesh_21_node->animations->set;
            if (set) {
                animation = set->first;
                for (j = 0; j < set->count && animation; j++) {
                    texture_animation_tick(animation, set, j);
                    animation = animation->next;
                }
            }
        }
        texture_animations_queue(&rm_tailon_b_01_mesh_21_node->states,
                                 rm_tailon_b_01_mesh_21_node->animations);
        rm_tailon_b_01_mesh_21_node->matrix = matrix_pool_add(&matrix_current);
        rm_tailon_b_01_mesh_21_node->alpha = shown;
        node_mesh_queue(stage->model, rm_tailon_b_01_mesh_21_node,
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

#define DRIFTER_SPEED 1.5F // outward, per frame

void rm_tailon_b_01_drifters_reset(void)
{
    // the point the drifters fly away from
    Vector centre = {-18.8F, 41.8F, 62.9F};
    Tumbler *drifter = rm_tailon_b_01_drifters;
    const Vector *place = rm_tailon_b_01_drifter_places;
    for (unsigned int i = 0; i < DRIFTERS; i++, place++, drifter++) {
        vector_copy3(&drifter->position, place);
        vector_subtract(&drifter->velocity, &drifter->position, &centre);
        vector_set_length(&drifter->velocity, &drifter->velocity,
                          DRIFTER_SPEED);
        drifter->scale = 1.0F;
        drifter->turn_x = 0;
        drifter->turn_y = 0;
        drifter->turn_x_speed = DRIFTER_TURN_X_SPEED;
        drifter->turn_y_speed = DRIFTER_TURN_Y_SPEED;
    }
}

void rm_tailon_b_01_falling_pieces_start(void)
{
    for (unsigned int i = 0; i < FALLING_PIECES; i++) {
        FallingPiece *piece = &rm_tailon_b_01_falling_pieces[i];
        piece->position.x = random_around(-16.16F, 5.0F);
        piece->position.y = random_around(46.5F, 2.0F);
        piece->position.z = random_around(64.38F, 5.0F);
        piece->scale = 1.0F;
        piece->velocity.x = -0.042F - (random_fraction() - 0.5F) * 0.03F;
        piece->velocity.y = -0.02F;
        piece->velocity.z = random_around(0.138F, 0.09F);
        piece->turn_x = 0;
        piece->turn_y = 0;
        piece->turn_x_speed = 0;
        piece->turn_y_speed = 0;
    }
}

#define SPINNERS_SCENE 10
#define SPINNERS_OTHER_SCENE 100
// from this scene_clock tailon_b_05_mesh_4_node is no longer drawn, and the
// spinners and drifters move. nothing draws them
#define SPINNERS_FROM 3753
// y velocity that a spinner or drifter loses each frame
#define TUMBLER_FALL 0.00163F
// each frame below its floor bounces a spinner or a drifter again, even on the
// way up
#define SPINNER_FLOOR -1.0F
#define DRIFTER_FLOOR -1.2F
#define BOUNCE_KEEP 0.2F
#define BOUNCE_BACK -0.1F
// spinner origin in the current MapFrame and rotation about y in radians
#define SPINNERS_X -67.0F
#define SPINNERS_Y 9.0F
#define SPINNERS_Z 90.0F
#define SPINNERS_TURN -1.134464F

// after this scene_clock, each frame gives a spinner one chance in SPARK_ODDS
// to emit a spark. from SPARKS_MORE_FROM it is one in SPARK_MORE_ODDS
#define SPARKS_AFTER 3743
#define SPARKS_MORE_FROM 3825
#define SPARK_ODDS 8
#define SPARK_MORE_ODDS 6
#define SPARK_SIZE 10.0F
#define SPARK_LIFE 30
#define SPARK_FALL -0.2F
// a spark's red, green and blue each gain a random amount below this
#define SPARK_TINT_SPREAD 16
// a spark starts this much nearer the camera than its spinner, and up to half
// of SPARK_SPREAD off along x and z
#define SPARK_TOWARD_CAMERA 2.0F
#define SPARK_SPREAD 5.0F

void tailon_b_05_spinners_move(Stage *stage)
{
    Model *model = stage->model;
    if (scene_current != SPINNERS_SCENE &&
        scene_current != SPINNERS_OTHER_SCENE) {
        return;
    }
    unsigned char paused;
    if (scene_clock < SPINNERS_FROM) {
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_translate_xyz(-0.02F, 0.01F, 0.01F);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        tailon_b_05_mesh_4_node->matrix = matrix_pool_add(&matrix_current);
        tailon_b_05_mesh_4_node->alpha = 1.0F;
        paused = world_paused;
        if (!paused) {
            stage_node_light(stage, tailon_b_05_mesh_4_node);
        }
        node_mesh_queue(model, tailon_b_05_mesh_4_node, DRAW_GROUP_FRAME);
        matrix_pop(1);
    } else {
        paused = world_paused;
        if (paused) {
            return;
        }
        Tumbler *spinner = tailon_b_05_spinners;
        for (unsigned int i = 0; i < SPINNERS; i++, spinner++) {
            vector_add(&spinner->position, &spinner->position,
                       &spinner->velocity);
            spinner->turn_x += spinner->turn_x_speed;
            spinner->turn_x &= ANGLE_TURN - 1;
            spinner->velocity.y -= TUMBLER_FALL;
            spinner->turn_y += spinner->turn_y_speed;
            spinner->turn_y &= ANGLE_TURN - 1;
            if (!spinner->turn_x) {
                spinner->turn_x_speed = 0;
            }
            if (!spinner->turn_y) {
                spinner->turn_y_speed = 0;
            }
            if (spinner->position.y < SPINNER_FLOOR) {
                spinner->bounces++;
                spinner->velocity.x *= BOUNCE_KEEP;
                spinner->velocity.z *= BOUNCE_KEEP;
                spinner->velocity.y *= BOUNCE_BACK;
            }
            if (spinner->bounces) {
                spinner->turn_x_speed = 0;
                spinner->turn_y_speed = 0;
            }
        }
        Tumbler *drifter = tailon_b_05_drifters;
        for (unsigned int i = 0; i < SPINNERS; i++, drifter++) {
            vector_add(&drifter->position, &drifter->position,
                       &drifter->velocity);
            drifter->turn_x += drifter->turn_x_speed;
            drifter->turn_x &= ANGLE_TURN - 1;
            drifter->velocity.y -= TUMBLER_FALL;
            drifter->turn_y += drifter->turn_y_speed;
            drifter->turn_y &= ANGLE_TURN - 1;
            if (!drifter->turn_x) {
                drifter->turn_x_speed = 0;
            }
            if (!drifter->turn_y) {
                drifter->turn_y_speed = 0;
            }
            if (drifter->position.y < DRIFTER_FLOOR) {
                drifter->velocity.x *= BOUNCE_KEEP;
                drifter->velocity.z *= BOUNCE_KEEP;
                drifter->velocity.y *= BOUNCE_BACK;
            }
        }
    }
    if (paused || scene_clock <= SPARKS_AFTER) {
        return;
    }
    Vector toward_camera;
    vector_subtract(&toward_camera, &camera.position, &camera.target);
    vector_set_length(&toward_camera, &toward_camera, SPARK_TOWARD_CAMERA);
    matrix_stack_push();
    for (unsigned int i = 0; i < SPINNERS; i++) {
        Vector at = {SPINNERS_X, SPINNERS_Y, SPINNERS_Z};
        if (scene_clock < SPARKS_MORE_FROM) {
            if (i % SPARK_ODDS != rand() % SPARK_ODDS) {
                continue;
            }
        } else if (i % SPARK_MORE_ODDS != rand() % SPARK_MORE_ODDS) {
            continue;
        }
        Particle spark;
        Vector spread;
        particle_reset(&spark);
        spark.size_floats[0] = SPARK_SIZE;
        spark.size_floats[1] = SPARK_SIZE;
        spark.size_floats[2] = 1.0F;
        spark.trail_count = 0;
        spark.life = SPARK_LIFE;
        spark.fall = SPARK_FALL;
        spark.kind = EFFECT_RISING_PUFFS;
        spark.blend = BLEND_MODE_ALPHA;
        spark.color = color_pack(tailon_b_05_spark_color);
        // rand gives green, then blue, then red
        int green = rand();
        int blue = rand();
        spark.color += ((rand() % SPARK_TINT_SPREAD) << 16) |
                       ((green % SPARK_TINT_SPREAD) << 8) |
                       (blue % SPARK_TINT_SPREAD);
        spark.sets_states = 1;
        spark.tinted = 1;
        matrix_load(&map_frames[map_frame_current].to_world);
        matrix_translate(&at.x);
        matrix_rotate_y_radians(SPINNERS_TURN);
        matrix_current_transform_point(spark.motion_floats[0],
                                       &tailon_b_05_spinners[i].position.x);
        vector_add(&spark.position, &spark.position, &toward_camera);
        spark.position.x += (random_fraction() - 0.5F) * SPARK_SPREAD;
        spark.position.z += (random_fraction() - 0.5F) * SPARK_SPREAD;
        ParticleList *list = fade_drag_particles;
        spark.model = list->model;
        spark.meshes = list->meshes;
        spark.mesh = list->meshes->first;
        point_set(&spread, 0.0F, 0.0F, 0.0F);
        // @hack redundant: the velocity cleared, as particle_reset has done
        spark.velocity.x = 0.0F;
        spark.velocity.y = 0.0F;
        spark.velocity.z = 0.0F;
        particle_emit(fade_drag_particles, &spark, &spread.x);
    }
    matrix_stack_pop();
}

// a spinner starts with a velocity along z from 0 up to this
#define SPINNER_DRIFT_MOST 0.08F
// a spinner turns about x and y by up to this a frame, at random either way
#define SPINNER_TURN_SPEED_MOST 512

void tailon_b_05_spinners_reset(void)
{
    Tumbler *spinner = tailon_b_05_spinners;
    const Vector *place = tailon_b_05_spinner_places;
    for (unsigned int i = 0; i < SPINNERS; i++, place++, spinner++) {
        vector_copy3(&spinner->position, place);
        spinner->velocity.x = 0.0F;
        spinner->velocity.y = 0.0F;
        spinner->velocity.z = SPINNER_DRIFT_MOST / 2 -
                              (random_fraction() - 0.5F) * SPINNER_DRIFT_MOST;
        spinner->scale = 1.0F;
        spinner->turn_x = angle_from_degrees_by_reciprocal(place->w);
        spinner->turn_y = 0;
        spinner->turn_x_speed =
            (rand() % (2 * SPINNER_TURN_SPEED_MOST) - SPINNER_TURN_SPEED_MOST) &
            (ANGLE_TURN - 1);
        spinner->turn_y_speed =
            (rand() % (2 * SPINNER_TURN_SPEED_MOST) - SPINNER_TURN_SPEED_MOST) &
            (ANGLE_TURN - 1);
        spinner->bounces = 0;
    }
}

#define SPINNER_DRIFTER_SPEED 0.4F // outward, per frame

void tailon_b_05_drifters_reset(void)
{
    // the point the drifters fly away from
    Vector centre = {0.0F, 3.0F, -1.0F};
    Tumbler *drifter = tailon_b_05_drifters;
    const Vector *place = tailon_b_05_spinner_places;
    for (unsigned int i = 0; i < SPINNERS; i++, place++, drifter++) {
        vector_copy3(&drifter->position, place);
        vector_subtract(&drifter->velocity, &drifter->position, &centre);
        vector_set_length(&drifter->velocity, &drifter->velocity,
                          SPINNER_DRIFTER_SPEED);
        drifter->scale = 0.5F;
        drifter->turn_x = rand() & (ANGLE_TURN - 1);
        drifter->turn_y = rand() & (ANGLE_TURN - 1);
        drifter->turn_x_speed = DRIFTER_TURN_X_SPEED;
        drifter->turn_y_speed = DRIFTER_TURN_Y_SPEED;
    }
}
