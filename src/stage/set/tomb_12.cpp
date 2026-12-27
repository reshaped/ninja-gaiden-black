// STG_TOMB_12's sparks, which burst from the SOBJ_TM_BRDGE, and its two doors,
// which slide and swing open

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/node_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the sparks are the first of tomb_spores, two at each of the SOBJ_TM_BRDGE's
// first points
#define TOMB_12_SPARKS 30
// the meshes a spark takes in turn. it keeps the last
#define SPARK_MESHES 21
int tomb_12_spark_meshes[SPARK_MESHES] = {
#include "stage/set/tomb_12/tomb_12_spark_meshes.inc"
};

ModelNode *tomb_12_spark_nodes[TOMB_12_SPARKS];

// the unpaused frames a SOBJ_TM_BRDGE has been in play since the start
int tomb_12_brdge_frames;

// drawn while the SOBJ_TM_BRDGE is in BRDGE_SHOWN_MOVE
ModelNode *tomb_12_brdge_node;

int tomb_12_sparks_left; // the frames left of a burst, or 0

#define BRDGE_MESH 12
#define SPARK_MESH_SCALE 10.0F

void tomb_12_sparks_start(Model *model)
{
    for (unsigned int i = 0; i < TOMB_12_SPARKS; i++) {
        // @bug memory: a failed take, here or below, leaves a null node.
        // node_slot_change reads through a spark's, and tomb_12_sparks_draw
        // writes through tomb_12_brdge_node
        node_slot_take(model, &tomb_12_spark_nodes[i], 0);
    }
    for (unsigned int i = 0; i < SPARK_MESHES; i++) {
        model_file_mesh_sphere_scale(model->file, tomb_12_spark_meshes[i],
                                     SPARK_MESH_SCALE);
    }
    node_slot_take(model, &tomb_12_brdge_node, BRDGE_MESH);
    tomb_12_sparks_left = 0;
    tomb_12_brdge_frames = 0;
}

// a spark starts SPARK_BELOW under its point, up to 1 from it along x and z
#define SPARK_BELOW 2.0F
#define SPARK_SIZE 10.0F
#define SPARK_FRAMES 63

void tomb_12_sparks_burst(Unit *unit)
{
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    for (unsigned int i = 0; i < TOMB_12_SPARKS; i++) {
        const float *point = &unit->points[i / 2].x;
        Spore *spark = &tomb_spores[i];
        point_transform_inline(&spark->position.x, point, &matrix_current);
        spark->position.x += RANDOM_FRACTION() * 2.0F - 1.0F;
        spark->position.y -= SPARK_BELOW;
        spark->position.z += RANDOM_FRACTION() * 2.0F - 1.0F;
        spark->size = SPARK_SIZE;
        spark->life = spark->frames_left = SPARK_FRAMES;
        spark->mesh_index = 0;
        spark->mesh = tomb_12_spark_meshes[0];
        spark->turn_x = 0;
        spark->turn_y = 0;
        spark->turn_x_speed = 0;
        spark->turn_y_speed = 0;
    }
    matrix_stack_pop();
}

// spark trigger in tomb_12_brdge_frames during TOMB_BRDGE_SCENE
#define BURST_FRAMES 510
#define BRDGE_SHOWN_MOVE 3
#define SPARK_MESH_FRAMES 3 // the frames a spark keeps each mesh
#define SPARK_FADE_FRAMES 30

// turn matrix's row toward other by angle
static inline void spark_turn(int angle, Matrix *matrix, int row, float *other)
{
    float s, c;
    float radians = ANGLE_RADIANS(angle);
    sin_cos_single(radians, &s, &c);
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = other[0] * s + x * c;
    matrix->m[row + 1] = other[1] * s + y * c;
    matrix->m[row + 2] = other[2] * s + z * c;
    float negative = -s;
    float cx = other[0] * c;
    other[0] = cx + negative * x;
    float cy = other[1] * c;
    other[1] = cy + negative * y;
    float cz = other[2] * c;
    other[2] = cz + negative * z;
}

static inline void spark_turn_rows(int angle, Matrix *matrix, int row,
                                   int other)
{
    float s, c;
    float radians = ANGLE_RADIANS(angle);
    sin_cos_single(radians, &s, &c);
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = matrix->m[other] * s + x * c;
    matrix->m[row + 1] = matrix->m[other + 1] * s + y * c;
    matrix->m[row + 2] = matrix->m[other + 2] * s + z * c;
    float negative = -s;
    float cx = matrix->m[other] * c;
    matrix->m[other] = cx + negative * x;
    float cy = matrix->m[other + 1] * c;
    matrix->m[other + 1] = cy + negative * y;
    float cz = matrix->m[other + 2] * c;
    matrix->m[other + 2] = cz + negative * z;
}

void tomb_12_sparks_draw(Stage *stage)
{
    Unit *unit = units;
    Model *model = stage->model;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_TM_BRDGE) {
            // @bug logic: a pause holds both move_before and
            // tomb_12_brdge_frames. where either test passes, every paused
            // frame bursts the sparks again
            if ((unit->move == TOMB_BRDGE_MOVE_TO &&
                 unit->move_before == TOMB_BRDGE_MOVE_FROM) ||
                (scene_current == TOMB_BRDGE_SCENE &&
                 tomb_12_brdge_frames == BURST_FRAMES)) {
                tomb_12_sparks_left = SPARK_FRAMES;
                tomb_12_sparks_burst(unit);
            }
            if (!world_paused) {
                tomb_12_brdge_frames++;
            }
            break;
        }
    }
    // @bug memory: with no SOBJ_TM_BRDGE, unit is past the end of units
    if (unit->move == BRDGE_SHOWN_MOVE) {
        matrix_stack_push();
        matrix_load_base();
        tomb_12_brdge_node->alpha = 1.0F;
        // @bug memory: a full matrix pool passes null to node_mesh_queue here
        // and for the sparks below
        tomb_12_brdge_node->matrix = matrix_pool_add(&matrix_current);
        if (!world_paused) {
            stage_node_light(stage, tomb_12_brdge_node);
        }
        node_mesh_queue(model, tomb_12_brdge_node, DRAW_GROUP_FRAME);
        matrix_stack_pop();
    }
    if (!tomb_12_sparks_left) {
        return;
    }
    matrix_stack_push();
    Spore *spark = tomb_spores;
    for (unsigned int i = 0; i < TOMB_12_SPARKS; i++, spark++) {
        ModelNode **node_at = &tomb_12_spark_nodes[i];
        if (!world_paused) {
            spark->frames_left--;
            if (spark->frames_left % SPARK_MESH_FRAMES == 0) {
                if (++spark->mesh_index == SPARK_MESHES) {
                    spark->mesh_index = SPARK_MESHES - 1;
                }
                spark->mesh = tomb_12_spark_meshes[spark->mesh_index];
            }
        }
        matrix_load_base();
        const float *position = &spark->position.x;
        matrix_translate(position);
        matrix_scale(spark->size, spark->size, spark->size);
        spark_turn(camera.angle_y & (ANGLE_TURN - 1), &matrix_current,
                   MATRIX_ROW_Z, &matrix_current.m[MATRIX_ROW_X]);
        spark_turn_rows(-camera.angle_x & (ANGLE_TURN - 1), &matrix_current,
                        MATRIX_ROW_Y, MATRIX_ROW_Z);
        node_slot_change(model, node_at, spark->mesh);
        (*node_at)->states = tomb_depth_test_off_queue(NULL);
        if (spark->frames_left < SPARK_FADE_FRAMES) {
            (*node_at)->alpha = spark->frames_left * (1.0F / SPARK_FADE_FRAMES);
        } else {
            (*node_at)->alpha = 1.0F;
        }
        (*node_at)->matrix = matrix_pool_add(&matrix_current);
        node_mesh_queue(model, *node_at, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    if (!world_paused) {
        tomb_12_sparks_left--;
    }
}

// the signals of STG_TOMB_12 that open the doors, and those that have them open
// at once. an opened door with no signal up stands as at its _HELD_STEPS
#define FIRST_DOOR_SIGNAL 3
#define SECOND_DOOR_SIGNAL 4
#define FIRST_DOOR_HELD_SIGNAL 5
#define SECOND_DOOR_HELD_SIGNAL 6
#define FIRST_DOOR_HELD_STEPS (FIRST_DOOR_SETTLED - 1)
#define SECOND_DOOR_HELD_STEPS (SECOND_DOOR_SETTLED - 1)
#define FIRST_DOOR_RUMBLE 0x190
#define SECOND_DOOR_RUMBLE 0x187
// both doors lean, wobble and slide down as they swing open. the first also
// moves toward -z and the second toward +z. a door's full travel along z is its
// full downward travel minus DOOR_DEPTH_LESS
#define DOOR_LEAN_STEPS 20
#define DOOR_SLIDE_FROM 80
#define DOOR_SLIDE_TO 300
#define DOOR_SLIDE_STEPS (DOOR_SLIDE_TO - DOOR_SLIDE_FROM)
#define DOOR_DEPTH_LESS 2.0F
// turns about x, in radians
#define FIRST_DOOR_LEAN (-0.15707964F)
#define FIRST_DOOR_OPEN (-QUARTER_TURN_RADIANS)
#define FIRST_DOOR_SWING 1.4137167F // from the lean to open
#define SECOND_DOOR_LEAN (-0.31415927F)
#define SECOND_DOOR_SWING_RATE 0.004886922F // a step, up to half open
#define SECOND_DOOR_HALF_OPEN (TURN_RADIANS / 8)
#define SECOND_DOOR_OPEN QUARTER_TURN_RADIANS
// signal steps when the door opens fully and stops shaking. the second door
// changes speed halfway through opening
#define FIRST_DOOR_SWUNG 500
#define FIRST_DOOR_SETTLED 560
#define SECOND_DOOR_HALF_SWUNG 305
#define SECOND_DOOR_SWUNG 600
#define SECOND_DOOR_SETTLED 660
// after the lean, a sine that weakens shakes the door in each phase
#define DOOR_WOBBLE_STEPS 15
#define DOOR_WOBBLE_RADIANS 0.41887903F
#define FIRST_DOOR_LEAN_WOBBLE 0.02F
#define FIRST_DOOR_SWING_WOBBLE 0.025F
#define FIRST_DOOR_SETTLE_WOBBLE 0.035F
#define SECOND_DOOR_WOBBLE 0.03F
// where each door stands in the world before it slides
#define DOORS_X 17.6F
#define DOORS_Y (-151.5F)
#define FIRST_DOOR_Z (-41.0F)
#define SECOND_DOOR_Z (-35.0F)

// how far a door slides down
static inline float door_reach(void)
{
    return 4.0F / (float)sqrt(2.0);
}

void tomb_12_doors_draw(Stage *stage)
{
    StageSignal *first = stage_signal_find(STG_TOMB_12, FIRST_DOOR_SIGNAL);
    StageSignal *second = stage_signal_find(STG_TOMB_12, SECOND_DOOR_SIGNAL);
    StageSignal *first_held =
        stage_signal_find(STG_TOMB_12, FIRST_DOOR_HELD_SIGNAL);
    StageSignal *second_held =
        stage_signal_find(STG_TOMB_12, SECOND_DOOR_HELD_SIGNAL);
    StageSignal first_stand_in;
    StageSignal second_stand_in;
    first_stand_in.id = STG_TOMB_12;
    first_stand_in.key = FIRST_DOOR_SIGNAL;
    first_stand_in.steps = FIRST_DOOR_HELD_STEPS;
    first_stand_in.raised = 0;
    second_stand_in.id = STG_TOMB_12;
    second_stand_in.key = SECOND_DOOR_SIGNAL;
    second_stand_in.steps = SECOND_DOOR_HELD_STEPS;
    second_stand_in.raised = 0;
    Model *model = stage->model;
    if (!first && tomb_12_door_first_opened) {
        first = &first_stand_in;
    }
    if (first_held) {
        tomb_12_door_first_opened = 1;
        first = &first_stand_in;
    }
    if (!second && tomb_12_door_second_opened) {
        second = &second_stand_in;
    }
    if (second_held) {
        tomb_12_door_second_opened = 1;
        second = &second_stand_in;
    }
    if (first) {
        int steps = first->steps;
        if (steps == 1) {
            rumble_request_set(player_pads[0], FIRST_DOOR_RUMBLE,
                               RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, NULL);
            tomb_12_door_first_opened = 1;
        }
        tomb_12_door_first_offset.x = 0.0F;
        if (steps < DOOR_SLIDE_FROM) {
            tomb_12_door_first_offset.z = 0.0F;
            tomb_12_door_first_offset.y = 0.0F;
        } else if (steps < DOOR_SLIDE_TO) {
            int slid = steps - DOOR_SLIDE_FROM;
            float height = door_reach();
            // @hack redundant: door_reach runs again here and for the second
            // door. reusing height avoids both calls
            float depth = door_reach() - DOOR_DEPTH_LESS;
            tomb_12_door_first_offset.y =
                slid * height * (-1.0F / DOOR_SLIDE_STEPS);
            tomb_12_door_first_offset.z =
                depth * slid * (-1.0F / DOOR_SLIDE_STEPS);
        } else {
            float reach = door_reach();
            tomb_12_door_first_offset.y = -reach;
            tomb_12_door_first_offset.z = -(reach - DOOR_DEPTH_LESS);
        }
        if (steps < DOOR_LEAN_STEPS) {
            float part = steps * (1.0F / DOOR_LEAN_STEPS);
            tomb_12_door_first_swing = part * part * FIRST_DOOR_LEAN;
        } else if (steps < DOOR_SLIDE_FROM) {
            tomb_12_door_first_swing =
                FIRST_DOOR_LEAN -
                sin((steps - DOOR_LEAN_STEPS) % DOOR_WOBBLE_STEPS *
                    DOOR_WOBBLE_RADIANS) *
                    (1.0F - ((steps - DOOR_LEAN_STEPS) *
                                 (1.0F / (DOOR_SLIDE_FROM - DOOR_LEAN_STEPS)) +
                             0.2F) *
                                0.7F) *
                    FIRST_DOOR_LEAN_WOBBLE;
        } else if (steps < FIRST_DOOR_SWUNG) {
            float part = (steps - DOOR_SLIDE_FROM) *
                         (1.0F / (FIRST_DOOR_SWUNG - DOOR_SLIDE_FROM));
            tomb_12_door_first_swing =
                FIRST_DOOR_LEAN - part * FIRST_DOOR_SWING -
                sin((steps - DOOR_SLIDE_FROM) % DOOR_WOBBLE_STEPS *
                    DOOR_WOBBLE_RADIANS) *
                    (0.2F - part * 0.1F) * FIRST_DOOR_SWING_WOBBLE;
        } else if (steps < FIRST_DOOR_SETTLED) {
            float part = (steps - FIRST_DOOR_SWUNG) *
                         (1.0F / (FIRST_DOOR_SETTLED - FIRST_DOOR_SWUNG));
            tomb_12_door_first_swing =
                FIRST_DOOR_OPEN - sin((steps - FIRST_DOOR_SWUNG) %
                                      DOOR_WOBBLE_STEPS * DOOR_WOBBLE_RADIANS) *
                                      (0.1F - part * 0.1F) *
                                      FIRST_DOOR_SETTLE_WOBBLE;
        }
    }
    if (second) {
        int steps = second->steps;
        if (steps == 1) {
            rumble_request_set(player_pads[0], SECOND_DOOR_RUMBLE,
                               RUMBLE_PRIORITY_HIGHEST, RUMBLE_NO_OWNER, NULL);
            tomb_12_door_second_opened = 1;
        }
        tomb_12_door_second_offset.x = 0.0F;
        if (steps < DOOR_SLIDE_FROM) {
            tomb_12_door_second_offset.z = 0.0F;
            tomb_12_door_second_offset.y = 0.0F;
        } else if (steps < DOOR_SLIDE_TO) {
            float slid = steps - DOOR_SLIDE_FROM;
            float height = door_reach();
            float depth = door_reach() - DOOR_DEPTH_LESS;
            tomb_12_door_second_offset.y =
                height * slid * (-1.0F / DOOR_SLIDE_STEPS);
            tomb_12_door_second_offset.z =
                depth * slid * (1.0F / DOOR_SLIDE_STEPS);
        } else {
            float reach = door_reach();
            tomb_12_door_second_offset.y = -reach;
            tomb_12_door_second_offset.z = reach - DOOR_DEPTH_LESS;
        }
        if (steps < DOOR_LEAN_STEPS) {
            float part = steps * (1.0F / DOOR_LEAN_STEPS);
            tomb_12_door_second_swing = part * part * SECOND_DOOR_LEAN;
        } else if (steps < DOOR_SLIDE_FROM) {
            tomb_12_door_second_swing =
                SECOND_DOOR_LEAN -
                sin((steps - DOOR_LEAN_STEPS) % DOOR_WOBBLE_STEPS *
                    DOOR_WOBBLE_RADIANS) *
                    (1.0F - ((steps - DOOR_LEAN_STEPS) *
                                 (1.0F / (DOOR_SLIDE_FROM - DOOR_LEAN_STEPS)) +
                             0.2F) *
                                0.7F) *
                    SECOND_DOOR_WOBBLE;
        } else if (steps < SECOND_DOOR_HALF_SWUNG) {
            float swung = steps - DOOR_SLIDE_FROM;
            float part =
                swung * (1.0F / (SECOND_DOOR_HALF_SWUNG - DOOR_SLIDE_FROM));
            tomb_12_door_second_swing =
                swung * SECOND_DOOR_SWING_RATE + SECOND_DOOR_LEAN -
                sin((steps - DOOR_SLIDE_FROM) % DOOR_WOBBLE_STEPS *
                    DOOR_WOBBLE_RADIANS) *
                    (0.4F - part * 0.2F) * SECOND_DOOR_WOBBLE;
        } else if (steps < SECOND_DOOR_SWUNG) {
            float part = (steps - SECOND_DOOR_HALF_SWUNG) *
                         (1.0F / (SECOND_DOOR_SWUNG - SECOND_DOOR_HALF_SWUNG));
            tomb_12_door_second_swing =
                (part + 1.0F) * SECOND_DOOR_HALF_OPEN -
                sin((steps - SECOND_DOOR_HALF_SWUNG) % DOOR_WOBBLE_STEPS *
                    DOOR_WOBBLE_RADIANS) *
                    (0.2F - part * 0.1F) * SECOND_DOOR_WOBBLE;
        } else if (steps < SECOND_DOOR_SETTLED) {
            float part = (steps - SECOND_DOOR_SWUNG) *
                         (1.0F / (SECOND_DOOR_SETTLED - SECOND_DOOR_SWUNG));
            tomb_12_door_second_swing =
                SECOND_DOOR_OPEN -
                sin((steps - SECOND_DOOR_SWUNG) % DOOR_WOBBLE_STEPS *
                    DOOR_WOBBLE_RADIANS) *
                    (0.1F - part * 0.1F) * SECOND_DOOR_WOBBLE;
        }
    }
    matrix_stack_push();
    matrix_load_base();
    matrix_translate_xyz(DOORS_X, DOORS_Y, FIRST_DOOR_Z);
    {
        float *m = matrix_current.m;
        float x = m[0] * tomb_12_door_first_offset.x;
        m[12] = (x + m[4] * tomb_12_door_first_offset.y) +
                m[8] * tomb_12_door_first_offset.z + m[12];
        m[13] = (m[5] * tomb_12_door_first_offset.y +
                 m[9] * tomb_12_door_first_offset.z) +
                m[1] * tomb_12_door_first_offset.x + m[13];
        m[14] = (m[6] * tomb_12_door_first_offset.y +
                 m[10] * tomb_12_door_first_offset.z) +
                m[2] * tomb_12_door_first_offset.x + m[14];
    }
    matrix_rotate_x_radians(tomb_12_door_first_swing);
    tomb_12_door_first_node->states = NULL;
    tomb_12_door_first_node->alpha = 1.0F;
    // @bug memory: either door can pass a null matrix to node_mesh_queue when
    // the pool fills
    tomb_12_door_first_node->matrix = matrix_pool_add(&matrix_current);
    if (!world_paused) {
        stage_node_light(stage, tomb_12_door_first_node);
    }
    node_mesh_queue(model, tomb_12_door_first_node, DRAW_GROUP_FRAME);
    matrix_load_base();
    matrix_translate_xyz(DOORS_X, DOORS_Y, SECOND_DOOR_Z);
    {
        float *m = matrix_current.m;
        float x = m[0] * tomb_12_door_second_offset.x;
        m[12] = (x + m[4] * tomb_12_door_second_offset.y) +
                m[8] * tomb_12_door_second_offset.z + m[12];
        m[13] = (m[5] * tomb_12_door_second_offset.y +
                 m[9] * tomb_12_door_second_offset.z) +
                m[1] * tomb_12_door_second_offset.x + m[13];
        m[14] = (m[6] * tomb_12_door_second_offset.y +
                 m[10] * tomb_12_door_second_offset.z) +
                m[2] * tomb_12_door_second_offset.x + m[14];
    }
    matrix_rotate_x_radians(tomb_12_door_second_swing);
    tomb_12_door_second_node->states = NULL;
    tomb_12_door_second_node->alpha = 1.0F;
    tomb_12_door_second_node->matrix = matrix_pool_add(&matrix_current);
    if (!world_paused) {
        stage_node_light(stage, tomb_12_door_second_node);
    }
    node_mesh_queue(model, tomb_12_door_second_node, DRAW_GROUP_FRAME);
    matrix_pop(1);
}
