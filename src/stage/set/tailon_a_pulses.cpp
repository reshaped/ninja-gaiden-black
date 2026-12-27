// STG_TLNA_03 through _06 animate each pulse at its own rate

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "stage/piece/store.h"
#include "stage/set/tailon_a.h"
#include "stage/stage.h"

#define PULSE_PERIOD_LEAST 12 // in frames
#define PULSE_PERIOD_SPREAD 10
// how far from its place toward the camera a pulse is drawn
#define PULSE_TOWARD_CAMERA 0.4F
// the middle of the scale across x and z, which goes down to 1
#define PULSE_SCALE 1.05F
// a pulse fades out as the camera comes from PULSE_FAR to PULSE_NEAR of it
#define PULSE_NEAR 1.0F
#define PULSE_FAR 1.5F
// just below 1, so that the parts are drawn far first (render/mesh_queue.h)
#define PULSE_ALPHA 0.9999999F

#define TLNA_03_PULSES 16
#define TLNA_04_PULSES 13
#define TLNA_05_PULSES 26
#define TLNA_06_PULSES 34

// the matrix operations of tailon_a_05_pulses_draw

static inline void pulse_scale_xz(float x, float z)
{
    float *m = matrix_current.m + MATRIX_ROW_Z;
    for (int i = 0; i < 3; ++i, ++m) {
        m[-8] *= x;
        m[0] *= z;
    }
}

static inline void pulse_rotate_y(Matrix *matrix, int angle)
{
    float radians = ANGLE_RADIANS(angle);
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix->m[8];
    float y = matrix->m[9];
    float z = matrix->m[10];
    matrix->m[8] = (matrix->m[0] * s) + (x * c);
    matrix->m[9] = ((matrix->m[1] * s) + y * c);
    matrix->m[10] = matrix->m[2] * s + z * c;
    float negative = -s;
    matrix->m[0] = (negative * x + matrix->m[0] * c);
    matrix->m[1] = (negative * y + matrix->m[1] * c);
    matrix->m[2] = (negative * z + matrix->m[2] * c);
}

static inline void pulse_translate(const Vector *v)
{
    float x = v->x, y = v->y, z = v->z;
    float *m = matrix_current.m;
    m[12] = (m[8] * z + m[0] * x) + m[4] * y + m[12];
    ++m;
    m[12] = (m[0] * x + m[4] * y) + m[8] * z + m[12];
    ++m;
    m[12] = (m[0] * x + m[4] * y) + m[8] * z + m[12];
}

static inline void pulse_translate_xyz(float x, float y, float z)
{
    float *m = matrix_current.m + 12;
    float a, b, c;
    a = m[-12] * x;
    b = m[-8] * y;
    c = m[-4] * z;
    m[0] = (c + b) + a + m[0];
    ++m;
    a = m[-12] * x;
    b = m[-8] * y;
    c = m[-4] * z;
    m[0] = (a + b) + c + m[0];
    ++m;
    a = m[-12] * x;
    b = m[-8] * y;
    c = m[-4] * z;
    m[0] = (a + b) + c + m[0];
}

static inline void pulse_translate_with_x(const Vector *v, float x)
{
    pulse_translate_xyz(x, v->y, v->z);
}

// @hack spelling: a zero turn goes through sin_cos_single and rows_rotate_bare,
// though matrix_rotate_x covers it
static inline void pulse_rotate_x_by_0()
{
    float s, c;
    sin_cos_single(ANGLE_RADIANS(0), &s, &c);
    rows_rotate_bare(&matrix_current.m[MATRIX_ROW_Y],
                     &matrix_current.m[MATRIX_ROW_Z], s, c);
}

// the pulses' places in the map frame. w is a period, which the start picks
Vector tailon_a_03_pulses[TLNA_03_PULSES] = {
#include "stage/set/tailon_a_pulses/tailon_a_03_pulses.inc"
};

// set for a pulse that is drawn only while player_outside_boxes
unsigned char tailon_a_03_pulses_outside_only[TLNA_03_PULSES] = {
#include "stage/set/tailon_a_pulses/tailon_a_03_pulses_outside_only.inc"
};

Vector tailon_a_04_pulses[TLNA_04_PULSES] = {
#include "stage/set/tailon_a_pulses/tailon_a_04_pulses.inc"
};

Vector tailon_a_05_pulses[TLNA_05_PULSES] = {
#include "stage/set/tailon_a_pulses/tailon_a_05_pulses.inc"
};

// the first TLNA_05_FACING_PULSES face the camera. the rest turn toward it
// by at most HEADING_TURN_MOST degrees from their original heading
#define TLNA_05_FACING_PULSES 21
float tailon_a_05_pulse_headings[TLNA_05_PULSES - TLNA_05_FACING_PULSES] = {
#include "stage/set/tailon_a_pulses/tailon_a_05_pulse_headings.inc"
};

Vector tailon_a_06_pulses[TLNA_06_PULSES] = {
#include "stage/set/tailon_a_pulses/tailon_a_06_pulses.inc"
};

Vector unread_440580 = {
#include "stage/set/tailon_a_pulses/unread_440580.inc"
};

ModelNode *tailon_a_03_pulse_nodes[TLNA_03_PULSES];

// each pulse's frame in its period, which a pause holds
unsigned char tailon_a_05_pulse_counts[TLNA_05_PULSES];

unsigned char tailon_a_04_pulse_counts[TLNA_04_PULSES];

ModelNode *tailon_a_04_pulse_nodes[TLNA_04_PULSES];

unsigned char tailon_a_03_pulse_counts[TLNA_03_PULSES];

ModelNode *tailon_a_06_pulse_nodes[TLNA_06_PULSES];

unsigned char tailon_a_06_pulse_counts[TLNA_06_PULSES];

ModelNode *tailon_a_05_pulse_nodes[TLNA_05_PULSES];

void tailon_a_03_pulses_start(Stage *stage)
{
    for (int i = 0; i < TLNA_03_PULSES; i++) {
        // @hack type: all starts store period as float and read it back with
        // float_to_int, rather than declare it int
        float period = rand() % PULSE_PERIOD_SPREAD + PULSE_PERIOD_LEAST;
        tailon_a_03_pulses[i].w = period;
        tailon_a_03_pulse_counts[i] = rand() % float_to_int(period);
        node_slot_take(stage->model, &tailon_a_03_pulse_nodes[i], 0x18);
    }
}

void tailon_a_03_pulses_draw(Stage *stage)
{
    int outside = player_outside_boxes();
    matrix_stack_push();
    for (int i = 0; i < TLNA_03_PULSES; i++) {
        if (!outside && tailon_a_03_pulses_outside_only[i]) {
            continue;
        }
        float scale =
            (sin((tailon_a_03_pulse_counts[i] / tailon_a_03_pulses[i].w) *
                 TURN_RADIANS) *
             (PULSE_SCALE - 1.0F)) +
            PULSE_SCALE;
        const Matrix *to_world = &map_frames[map_frame_current].to_world;
        Vector point;
        matrix_transform_point(to_world, &point.x, &tailon_a_03_pulses[i].x);
        matrix_load_base();
        matrix_translate(&point.x);
        Vector apart;
        vector_subtract(&apart, &camera.position, &point);
        float distance = sqrt(vector_dot_inline(&apart, &apart));
        vector_set_length(&apart, &apart, PULSE_TOWARD_CAMERA);
        matrix_translate(&apart.x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(scale, 1.0F, scale);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        tailon_a_03_pulse_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        float alpha;
        if (distance > PULSE_FAR) {
            alpha = PULSE_ALPHA;
        } else if (distance > PULSE_NEAR) {
            alpha = (distance - PULSE_NEAR) / (PULSE_FAR - PULSE_NEAR) *
                    PULSE_ALPHA;
        } else {
            alpha = 0.0F;
        }
        tailon_a_03_pulse_nodes[i]->alpha = alpha;
        tailon_a_03_pulse_nodes[i]->states = 0;
        node_mesh_queue(stage->model, tailon_a_03_pulse_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        for (int i = 0; i < TLNA_03_PULSES; i++) {
            tailon_a_03_pulse_counts[i] = (tailon_a_03_pulse_counts[i] + 1) %
                                          float_to_int(tailon_a_03_pulses[i].w);
        }
    }
}

void tailon_a_04_pulses_start(Stage *stage)
{
    for (int i = 0; i < TLNA_04_PULSES; i++) {
        float period = rand() % PULSE_PERIOD_SPREAD + PULSE_PERIOD_LEAST;
        tailon_a_04_pulses[i].w = period;
        tailon_a_04_pulse_counts[i] = rand() % float_to_int(period);
        node_slot_take(stage->model, &tailon_a_04_pulse_nodes[i], 0xd);
    }
}

void tailon_a_04_pulses_draw(Stage *stage)
{
    matrix_stack_push();
    for (int i = 0; i < TLNA_04_PULSES; i++) {
        float scale =
            (sin((tailon_a_04_pulse_counts[i] / tailon_a_04_pulses[i].w) *
                 TURN_RADIANS) *
             (PULSE_SCALE - 1.0F)) +
            PULSE_SCALE;
        const Matrix *to_world = &map_frames[map_frame_current].to_world;
        Vector point;
        matrix_transform_point(to_world, &point.x, &tailon_a_04_pulses[i].x);
        matrix_load_base();
        matrix_translate(&point.x);
        Vector apart;
        vector_subtract(&apart, &camera.position, &point);
        float distance = sqrt(vector_dot_inline(&apart, &apart));
        vector_set_length(&apart, &apart, PULSE_TOWARD_CAMERA);
        matrix_translate(&apart.x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(scale, 1.0F, scale);
        tailon_a_04_pulse_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        float alpha;
        if (distance > PULSE_FAR) {
            alpha = PULSE_ALPHA;
        } else if (distance > PULSE_NEAR) {
            alpha = (distance - PULSE_NEAR) / (PULSE_FAR - PULSE_NEAR) *
                    PULSE_ALPHA;
        } else {
            alpha = 0.0F;
        }
        tailon_a_04_pulse_nodes[i]->alpha = alpha;
        tailon_a_04_pulse_nodes[i]->states = 0;
        node_mesh_queue(stage->model, tailon_a_04_pulse_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        for (int i = 0; i < TLNA_04_PULSES; i++) {
            tailon_a_04_pulse_counts[i] = (tailon_a_04_pulse_counts[i] + 1) %
                                          float_to_int(tailon_a_04_pulses[i].w);
        }
    }
}

void tailon_a_05_pulses_start(Stage *stage)
{
    for (int i = 0; i < TLNA_05_PULSES; i++) {
        float period = rand() % PULSE_PERIOD_SPREAD + PULSE_PERIOD_LEAST;
        tailon_a_05_pulses[i].w = period;
        tailon_a_05_pulse_counts[i] = rand() % float_to_int(period);
        node_slot_take(stage->model, &tailon_a_05_pulse_nodes[i], 0x1c);
    }
}

// the most degrees a pulse turns from its heading toward the camera
#define HEADING_TURN_MOST 10.0F

void tailon_a_05_pulses_draw(Stage *stage)
{
    // camera heading in degrees, wrapped below to [0, 360)
    float heading = (short)camera.angle_y * (TURN_DEGREES / ANGLE_TURN);
    float tilt = (short)-camera.angle_x * (TURN_DEGREES / ANGLE_TURN);
    // @hack redundant: the short casts put both angles within a half-turn
    // of zero. neither loop that subtracts a full turn can run
    while (heading < 0.0F) {
        heading += TURN_DEGREES;
    }
    while (heading >= TURN_DEGREES) {
        heading -= TURN_DEGREES;
    }
    while (tilt < 0.0F) {
        tilt += TURN_DEGREES;
    }
    while (tilt >= TURN_DEGREES) {
        tilt -= TURN_DEGREES;
    }
    matrix_stack_push();
    int i;
    for (i = 0; i < TLNA_05_FACING_PULSES; i++) {
        float scale = sin(tailon_a_05_pulse_counts[i] /
                          tailon_a_05_pulses[i].w * TURN_RADIANS) *
                          (PULSE_SCALE - 1.0F) +
                      PULSE_SCALE;
        const Matrix *to_world = &map_frames[map_frame_current].to_world;
        Vector point;
        matrix_transform_point(to_world, &point.x, &tailon_a_05_pulses[i].x);
        matrix_load_base();
        matrix_translate(&point.x);
        Vector apart;
        vector_subtract(&apart, &camera.position, &point);
        float distance = sqrt(vector_dot_inline(&apart, &apart));
        vector_set_length(&apart, &apart, PULSE_TOWARD_CAMERA);
        pulse_translate_with_x(&apart, apart.x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        pulse_scale_xz(scale, scale);
        tailon_a_05_pulse_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        float alpha;
        if (distance > PULSE_FAR) {
            alpha = PULSE_ALPHA;
        } else if (distance > PULSE_NEAR) {
            alpha = (distance - PULSE_NEAR) / (PULSE_FAR - PULSE_NEAR) *
                    PULSE_ALPHA;
        } else {
            alpha = 0.0F;
        }
        tailon_a_05_pulse_nodes[i]->alpha = alpha;
        tailon_a_05_pulse_nodes[i]->states = 0;
        node_mesh_queue(stage->model, tailon_a_05_pulse_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    // turn the shorter way round toward the camera's heading
    int j = 0;
    for (; i < TLNA_05_PULSES; i++, j++) {
        float scale = sin(tailon_a_05_pulse_counts[i] /
                          tailon_a_05_pulses[i].w * TURN_RADIANS) *
                          (PULSE_SCALE - 1.0F) +
                      PULSE_SCALE;
        const Matrix *to_world = &map_frames[map_frame_current].to_world;
        Vector point;
        matrix_transform_point(to_world, &point.x, &tailon_a_05_pulses[i].x);
        matrix_load_base();
        matrix_translate(&point.x);
        Vector apart;
        vector_subtract(&apart, &camera.position, &point);
        float distance = sqrt(vector_dot_inline(&apart, &apart));
        vector_set_length(&apart, &apart, PULSE_TOWARD_CAMERA);
        pulse_translate(&apart);
        pulse_rotate_y(&matrix_current, angle_from_degrees_by_reciprocal(
                                            tailon_a_05_pulse_headings[j]));
        float facing = tailon_a_05_pulse_headings[j];
        float opposite = facing < TURN_DEGREES / 2 ? facing + TURN_DEGREES / 2
                                                   : facing - TURN_DEGREES / 2;
        float turn;
        if (facing > opposite) {
            if (heading > opposite && facing > heading) {
                turn = -(facing - heading);
                if (turn < -HEADING_TURN_MOST) {
                    turn = -HEADING_TURN_MOST;
                }
            } else {
                if (opposite > heading) {
                    turn = TURN_DEGREES - facing + heading;
                } else {
                    turn = heading - facing;
                }
                if (turn > HEADING_TURN_MOST) {
                    turn = HEADING_TURN_MOST;
                }
            }
        } else {
            if (heading > facing && opposite > heading) {
                turn = heading - facing;
                if (turn > HEADING_TURN_MOST) {
                    turn = HEADING_TURN_MOST;
                }
            } else {
                if (facing > heading) {
                    turn = -(facing - heading);
                } else {
                    turn = -facing - (TURN_DEGREES - heading);
                }
                if (turn < -HEADING_TURN_MOST) {
                    turn = -HEADING_TURN_MOST;
                }
            }
        }
        float s, c;
        sin_cos_single(ANGLE_RADIANS(angle_from_degrees_by_reciprocal(turn)),
                       &s, &c);
        rows_rotate_parenthesized(&matrix_current.m[MATRIX_ROW_Z],
                                  &matrix_current.m[MATRIX_ROW_X], s, c);
        // @bug logic: the x rotation uses zero in place of tilt. these pulses
        // stay upright when the camera looks up or down
        pulse_rotate_x_by_0();
        matrix_scale(scale, 1.0F, scale);
        tailon_a_05_pulse_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        float alpha;
        if (distance > PULSE_FAR) {
            alpha = PULSE_ALPHA;
        } else if (distance > PULSE_NEAR) {
            alpha = (distance - PULSE_NEAR) / (PULSE_FAR - PULSE_NEAR) *
                    PULSE_ALPHA;
        } else {
            alpha = 0.0F;
        }
        tailon_a_05_pulse_nodes[i]->alpha = alpha;
        tailon_a_05_pulse_nodes[i]->states = 0;
        node_mesh_queue(stage->model, tailon_a_05_pulse_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        for (int k = 0; k < TLNA_05_PULSES; k++) {
            tailon_a_05_pulse_counts[k] = (tailon_a_05_pulse_counts[k] + 1) %
                                          float_to_int(tailon_a_05_pulses[k].w);
        }
    }
}

void tailon_a_06_pulses_start(Stage *stage)
{
    for (int i = 0; i < TLNA_06_PULSES; i++) {
        float period = rand() % PULSE_PERIOD_SPREAD + PULSE_PERIOD_LEAST;
        tailon_a_06_pulses[i].w = period;
        tailon_a_06_pulse_counts[i] = rand() % float_to_int(period);
        node_slot_take(stage->model, &tailon_a_06_pulse_nodes[i], 0x17);
    }
}

void tailon_a_06_pulses_draw(Stage *stage)
{
    matrix_stack_push();
    for (int i = 0; i < TLNA_06_PULSES; i++) {
        float scale =
            (sin((tailon_a_06_pulse_counts[i] / tailon_a_06_pulses[i].w) *
                 TURN_RADIANS) *
             (PULSE_SCALE - 1.0F)) +
            PULSE_SCALE;
        const Matrix *to_world = &map_frames[map_frame_current].to_world;
        Vector point;
        matrix_transform_point(to_world, &point.x, &tailon_a_06_pulses[i].x);
        matrix_load_base();
        matrix_translate(&point.x);
        Vector apart;
        vector_subtract(&apart, &camera.position, &point);
        float distance = sqrt(vector_dot_inline(&apart, &apart));
        vector_set_length(&apart, &apart, PULSE_TOWARD_CAMERA);
        matrix_translate(&apart.x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(scale, 1.0F, scale);
        tailon_a_06_pulse_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        float alpha;
        if (distance > PULSE_FAR) {
            alpha = PULSE_ALPHA;
        } else if (distance > PULSE_NEAR) {
            alpha = (distance - PULSE_NEAR) / (PULSE_FAR - PULSE_NEAR) *
                    PULSE_ALPHA;
        } else {
            alpha = 0.0F;
        }
        tailon_a_06_pulse_nodes[i]->alpha = alpha;
        tailon_a_06_pulse_nodes[i]->states = 0;
        node_mesh_queue(stage->model, tailon_a_06_pulse_nodes[i],
                        DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        for (int i = 0; i < TLNA_06_PULSES; i++) {
            tailon_a_06_pulse_counts[i] = (tailon_a_06_pulse_counts[i] + 1) %
                                          float_to_int(tailon_a_06_pulses[i].w);
        }
    }
}
