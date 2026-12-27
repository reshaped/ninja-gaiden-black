// STG_MAKAI_11's draw at its CHAR_MARUB: a row of nodes toward the player, and
// more at the player's feet

#include <math.h>
#include "camera/view.h"
#include "game/requests.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "screen/spin.h"
#include "sound/play.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/makai.h"
#include "stage/set/screen.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define MARUB_SIGNAL_KEY 0
#define MESH_75_NODES 10
#define ROW_NODES 5 // of mesh 0x76

ModelNode *makai_11_marub_mesh_72_node;

ModelNode *makai_11_marub_mesh_7d_node;

ModelNode *makai_11_marub_mesh_7a_node;

ModelNode *makai_11_marub_mesh_74_node;

ModelNode *makai_11_marub_mesh_76_nodes[ROW_NODES];

ModelNode *makai_11_marub_mesh_78_node;

ModelNode *makai_11_marub_mesh_7b_node;

ModelNode *makai_11_marub_mesh_7c_node;

ModelNode *makai_11_marub_mesh_73_node;

ModelNode *makai_11_marub_mesh_71_node;

ModelNode *makai_11_marub_mesh_75_nodes[MESH_75_NODES];

ModelNode *makai_11_marub_mesh_79_node;

ModelNode *makai_11_marub_mesh_77_node;

static inline void node_animate(ModelNode *node)
{
    if (node->shown && node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
}

static inline void marub_point_translate(const Vector &v)
{
    float z = v.z, y = v.y, x = v.x;
    float *m = matrix_current.m;
    float x0 = m[0] * x;
    float z0 = m[8] * z;
    m[12] = x0 + z0 + m[4] * y + m[12];
    float x1 = m[1] * x;
    float z1 = m[9] * z;
    m[13] = x1 + z1 + m[5] * y + m[13];
    float z2 = m[10] * z;
    m[14] = (float)(z2 + m[2] * x) + m[6] * y + m[14];
}
static inline void player_translate(const Vector &v)
{
    float x = v.x, y = v.y, z = v.z;
    float *m = matrix_current.m;
    float z0 = m[8] * z;
    float y0 = m[4] * y;
    m[12] = z0 + y0 + m[0] * x + m[12];
    float z1 = m[9] * z;
    float y1 = m[5] * y;
    m[13] = z1 + y1 + m[1] * x + m[13];
    float y2 = y * m[6];
    float z2 = m[10] * z;
    m[14] = y2 + z2 + m[2] * v.x + m[14];
}
// @hack spelling: matrix_translate_xyz_inline could replace this body, which
// walks a pointer along the y row, casts partial sums for _41 and _42 and sums
// z, x, y for _43
static inline void feet_rise_translate(float x, float y, float z)
{
    float *m = matrix_current.m + 4;
    float x0 = m[-4] * x;
    float z0 = m[4] * z;
    m[8] = (float)(x0 + m[0] * y) + z0 + m[8];
    m++;
    float x1 = m[-4] * x;
    float z1 = m[4] * z;
    m[8] = (float)(x1 + m[0] * y) + z1 + m[8];
    m++;
    float z2 = m[4] * z;
    float x2 = m[-4] * x;
    m[8] = z2 + x2 + m[0] * y + m[8];
}
// @hack spelling: matrix_translate_xyz_inline could replace this body, which
// saves the x and z products and casts the x + y sum
static inline void row_start_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    float x0 = m[0] * x;
    float z0 = m[8] * z;
    m[12] = (float)(x0 + m[4] * y) + z0 + m[12];
    float x1 = m[1] * x;
    float z1 = m[9] * z;
    m[13] = (float)(x1 + m[5] * y) + z1 + m[13];
    float x2 = x * m[2];
    float z2 = m[10] * z;
    m[14] = (float)(x2 + y * m[6]) + z2 + m[14];
}
static inline void row_along_translate(const Vector &v)
{
    float z = v.z, y = v.y, x = v.x;
    float *m = matrix_current.m;
    float y0 = y * m[4];
    float z0 = m[8] * z;
    m[12] = y0 + z0 + m[0] * x + m[12];
    float y1 = y * m[5];
    float z1 = m[9] * z;
    m[13] = y1 + z1 + m[1] * x + m[13];
    float x2 = x * m[2];
    float z2 = m[10] * z;
    m[14] = x2 + z2 + y * m[6] + m[14];
}
static inline void row_scale(float distance, float size, float z)
{
    float *m = &matrix_current.m[4];
    for (int j = 0; j < 3; j++, m++) {
        m[-4] = (m[-4] * distance) * size;
        m[0] = (distance * m[0]) * size;
        m[4] *= z;
    }
}

// take the nodes of the first CHAR_MARUB. with none, makai_11_marub is null
void makai_11_marub_start(void)
{
    int i;
    Unit *unit = units;
    for (i = 0; i < UNITS; i++, unit++) {
        if (unit->kind == CHAR_MARUB && unit->family == UNIT_CHARACTER) {
            makai_11_marub = unit;
            break;
        }
    }
    if (i == UNITS) {
        makai_11_marub = 0;
        return;
    }
    Model *model = makai_11_marub->model;
    // @bug memory: when no node is free, node_slot_take leaves a null node. the
    // draw writes through it, and node_slots_release reads through it at the
    // stage's end
    for (i = 0; i < MESH_75_NODES; i++) {
        node_slot_take(model, &makai_11_marub_mesh_75_nodes[i], 0x75);
    }
    for (i = 0; i < ROW_NODES; i++) {
        node_slot_take(model, &makai_11_marub_mesh_76_nodes[i], 0x76);
    }
    node_slot_take(model, &makai_11_marub_mesh_71_node, 0x71);
    node_slot_take(model, &makai_11_marub_mesh_72_node, 0x72);
    node_slot_take(model, &makai_11_marub_mesh_73_node, 0x73);
    node_slot_take(model, &makai_11_marub_mesh_74_node, 0x74);
    node_slot_take(model, &makai_11_marub_mesh_79_node, 0x79);
    node_slot_take(model, &makai_11_marub_mesh_77_node, 0x77);
    node_slot_take(model, &makai_11_marub_mesh_78_node, 0x78);
    node_slot_take(model, &makai_11_marub_mesh_7a_node, 0x7a);
    node_slot_take(model, &makai_11_marub_mesh_7b_node, 0x7b);
    node_slot_take(model, &makai_11_marub_mesh_7c_node, 0x7c);
    node_slot_take(model, &makai_11_marub_mesh_7d_node, 0x7d);
}

#define MARUB_PART 2 // where the row starts
// node i starts at signal step 50 + 10 * i. its scale grows by i every
// ROW_FADE_STEPS, leaving node 0 invisible
#define ROW_SHOWS(n) (50 + (n) * 10)
#define ROW_FADE_STEPS 30
#define ROW_HOLD_STEPS 50
#define ROW_SHOWN(n) (ROW_SHOWS(n) + ROW_FADE_STEPS)
#define ROW_FADES(n) (ROW_SHOWN(n) + ROW_HOLD_STEPS)
#define ROW_GONE(n) (ROW_FADES(n) + ROW_FADE_STEPS)
#define FEET_SHOWS 110 // in the signal's steps, as is SPIN_STEP
#define FEET_FADE_STEPS 50
#define FEET_RISE 0.1F
// the scale along y of meshes 0x71 to 0x74 goes from 0 to 1 and back in each
// period. that of meshes 0x7a to 0x7d is TALL_SCALE times it
#define PULSE_PERIOD 200
#define TALL_SCALE 3.0F
#define SPIN_STEP 174

void makai_11_marub_draw(void)
{
    StageSignal *signal = stage_signal_find(STG_MAKAI_11, MARUB_SIGNAL_KEY);
    if (!signal) {
        return;
    }
    // @bug logic: a two-step frame can miss either trigger. pausing at
    // SPIN_STEP restarts the spin every draw. pausing at step 1 repeatedly
    // allocates nodes until node_slot_take hangs
    if (signal->steps == 1) {
        makai_11_marub_start();
    }
    Unit *marub = makai_11_marub;
    if (!marub) {
        return;
    }
    Model *model = marub->model;
    Vector way;
    vector_subtract(&way, &units[0].positions[0], &marub->points[MARUB_PART]);
    vector_normalize(&way, &way);
    matrix_stack_push();
    ModelNode *node;
    // mesh 0x75's nodes are placed, but never queued
    for (int i = 0; i < MESH_75_NODES; i++) {
        node = makai_11_marub_mesh_75_nodes[i];
        matrix_load_base();
        marub_point_translate(makai_11_marub->points[MARUB_PART]);
        matrix_translate(&way.x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
    }
    float alpha;
    // @hack type: casts make steps unsigned throughout. int is enough
    if ((unsigned int)signal->steps >= ROW_SHOWS(0)) {
        struct {
            unsigned int value;
        } steps_held;
        unsigned int &steps = steps_held.value;
        // node i stands i units along the row and is i times as large, so node
        // 0 is never seen
        for (int i = 0; i < ROW_NODES; i++) {
            struct HeldFloat {
                float value;
            } distance_held;
            float &distance = distance_held.value;
            distance = (float)i;
            Vector along;
            vector_scale(&along, &way, distance);
            HeldFloat size_held;
            float &size = size_held.value;
            switch (i) {
            case 0:
                steps = signal->steps;
                if (steps < ROW_SHOWN(0)) {
                    alpha = (steps - ROW_SHOWS(0)) * (1.0F / ROW_FADE_STEPS);
                } else if (steps < ROW_FADES(0)) {
                    alpha = 1.0F;
                } else if (steps < ROW_GONE(0)) {
                    alpha =
                        1.0F - (steps - ROW_FADES(0)) * (1.0F / ROW_FADE_STEPS);
                } else {
                    alpha = 0.0F;
                }
                size = (steps - ROW_SHOWS(0)) * (1.0F / ROW_FADE_STEPS);
                break;
            case 1:
                steps = signal->steps;
                if (steps < ROW_SHOWS(1)) {
                    alpha = 0.0F;
                } else if (steps < ROW_SHOWN(1)) {
                    alpha = (steps - ROW_SHOWS(1)) * (1.0F / ROW_FADE_STEPS);
                } else if (steps < ROW_FADES(1)) {
                    alpha = 1.0F;
                } else if (steps < ROW_GONE(1)) {
                    alpha =
                        1.0F - (steps - ROW_FADES(1)) * (1.0F / ROW_FADE_STEPS);
                } else {
                    alpha = 0.0F;
                }
                if (steps < ROW_SHOWS(1)) {
                    size = 0.0F;
                } else {
                    size = (steps - ROW_SHOWS(1)) * (1.0F / ROW_FADE_STEPS);
                }
                break;
            case 2:
                steps = signal->steps;
                if (steps < ROW_SHOWS(2)) {
                    alpha = 0.0F;
                } else if (steps < ROW_SHOWN(2)) {
                    alpha = (steps - ROW_SHOWS(2)) * (1.0F / ROW_FADE_STEPS);
                } else if (steps < ROW_FADES(2)) {
                    alpha = 1.0F;
                } else if (steps < ROW_GONE(2)) {
                    alpha =
                        1.0F - (steps - ROW_FADES(2)) * (1.0F / ROW_FADE_STEPS);
                } else {
                    alpha = 0.0F;
                }
                if (steps < ROW_SHOWS(2)) {
                    size = 0.0F;
                } else {
                    size = (steps - ROW_SHOWS(2)) * (1.0F / ROW_FADE_STEPS);
                }
                break;
            case 3:
                steps = signal->steps;
                if (steps < ROW_SHOWS(3)) {
                    alpha = 0.0F;
                } else if (steps < ROW_SHOWN(3)) {
                    alpha = (steps - ROW_SHOWS(3)) * (1.0F / ROW_FADE_STEPS);
                } else if (steps < ROW_FADES(3)) {
                    alpha = 1.0F;
                } else if (steps < ROW_GONE(3)) {
                    alpha =
                        1.0F - (steps - ROW_FADES(3)) * (1.0F / ROW_FADE_STEPS);
                } else {
                    alpha = 0.0F;
                }
                if (steps < ROW_SHOWS(3)) {
                    size = 0.0F;
                } else {
                    size = (steps - ROW_SHOWS(3)) * (1.0F / ROW_FADE_STEPS);
                }
                break;
            case 4:
                steps = signal->steps;
                if (steps < ROW_SHOWS(4)) {
                    alpha = 0.0F;
                } else if (steps < ROW_SHOWN(4)) {
                    alpha = (steps - ROW_SHOWS(4)) * (1.0F / ROW_FADE_STEPS);
                } else if (steps < ROW_FADES(4)) {
                    alpha = 1.0F;
                } else if (steps < ROW_GONE(4)) {
                    alpha =
                        1.0F - (steps - ROW_FADES(4)) * (1.0F / ROW_FADE_STEPS);
                } else {
                    alpha = 0.0F;
                }
                if (steps < ROW_SHOWS(4)) {
                    size = 0.0F;
                } else {
                    size = (steps - ROW_SHOWS(4)) * (1.0F / ROW_FADE_STEPS);
                }
                break;
            }
            node = makai_11_marub_mesh_76_nodes[i];
            matrix_load_base();
            row_start_translate(makai_11_marub->points[MARUB_PART].x,
                                makai_11_marub->points[MARUB_PART].y,
                                makai_11_marub->points[MARUB_PART].z);
            row_along_translate(along);
            matrix_rotate_y(camera.angle_y);
            matrix_rotate_x(-camera.angle_x);
            row_scale(distance, size, 1.0F);
            node->states = 0;
            // @bug memory: a full matrix pool passes a null matrix to
            // node_mesh_queue here and at the player's feet
            node->matrix = matrix_pool_add(&matrix_current);
            node->alpha = alpha;
            node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        }
    }
    if ((unsigned int)signal->steps >= FEET_SHOWS) {
        unsigned int steps = signal->steps;
        float pulse;
        if (steps < FEET_SHOWS + FEET_FADE_STEPS) {
            unsigned int age = signal->steps;
            alpha = ((unsigned int)signal->steps - FEET_SHOWS) *
                    (1.0F / FEET_FADE_STEPS);
            pulse =
                (sin((age - (float)FEET_SHOWS) * (TURN_RADIANS / PULSE_PERIOD) -
                     QUARTER_TURN_RADIANS) +
                 1.0F) *
                0.5F;
        } else {
            alpha = 1.0F;
            pulse = (sin((steps - (float)FEET_SHOWS) *
                             (TURN_RADIANS / PULSE_PERIOD) -
                         QUARTER_TURN_RADIANS) +
                     1.0F) *
                    0.5F;
        }
        node = makai_11_marub_mesh_79_node;
        node_animate(node);
        matrix_load_base();
        player_translate(units[0].positions[0]);
        feet_rise_translate(0.0F, FEET_RISE, 0.0F);
        // @bug logic: each node here drops the states that node_animate has
        // just queued, so its scrolling textures stand still
        node->states = 0;
        Matrix *slot;
        if (matrix_pool_count >= MATRIX_POOL) {
            slot = 0;
        } else {
            slot = &matrix_pool[matrix_pool_count];
            matrix_pool[matrix_pool_count] = matrix_current;
            ++matrix_pool_count;
        }
        node->matrix = slot;
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_77_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_78_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_71_node;
        node_animate(node);
        // @hack redundant: the current matrix already places the nodes at the
        // player's feet
        matrix_load_base();
        player_translate(units[0].positions[0]);
        feet_rise_translate(0.0F, FEET_RISE, 0.0F);
        matrix_rotate_y(camera.angle_y);
        matrix_scale(1.0F, pulse, 1.0F);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_72_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_73_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_74_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_7a_node;
        node_animate(node);
        matrix_scale(1.0F, TALL_SCALE, 1.0F);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_7b_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_7c_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
        node = makai_11_marub_mesh_7d_node;
        node_animate(node);
        node->states = 0;
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = alpha;
        node_mesh_queue(model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (signal->steps == SPIN_STEP) {
        screen_spin_start();
        // the spin runs past its holds, to its end
        screen_spin_time_released = 1;
        screen_spin_ticks_released = 1;
        bank_sound_start(SPIN_RELEASED_SOUND, SOUND_NO_UNIT);
    }
}
