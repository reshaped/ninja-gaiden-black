// MESH_COMMAND_EXTRA_NODES replaces the original draw with wheels and chain
// links or with copies of a mesh on six parts

#include <math.h>
#include <stdlib.h>
#include "character/ground_fit.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "scene/scene.h"
#include "system/main.h"
#include "unit/unit.h"

#define CHAIN_WHEELS 0x30
#define CHAIN_WHEEL_SPECS 16
#define CHAIN_MOTIONS 3
#define CHAIN_LINK_SETS 3
// the links a set has room for, which chain_links_queue doesn't check
#define CHAIN_LINK_MATRICES 0x5a

// the meshes of a chain's unit that the chain looks for
#define CHAIN_CULLED_AS_MESH 0 // its sphere is the links' too
#define CHAIN_MOTION_MESH 1 // its first node holds the links' motion
#define CHAIN_LINKS_MESH 4 // the links' node draws in its place

// indices into the travel array in ChainMotion. each side's move is how far
// it went in the last step. its run is the total distance modulo the length
// of one link
#define CHAIN_MOVED_LEFT 0
#define CHAIN_MOVED_RIGHT 1
#define CHAIN_RUN_LEFT 2
#define CHAIN_RUN_RIGHT 3

#define CHAIN_SIDES 2
// in a scene, a side that moves farther than this along any axis has the
// unit's ground fit measured again
#define CHAIN_MOVE_STILL 0.0001F
// in this scene, for these steps of scene_clock, both sides move on by
// CHAIN_ADVANCE a step
#define CHAIN_ADVANCE_SCENE 0x10
#define CHAIN_ADVANCE_FROM 0x230
#define CHAIN_ADVANCE_TO 0x276
#define CHAIN_ADVANCE 0.0688074F
// a wheel's turns for each 1.0 its side moves, 1 / (0.7 pi)
#define CHAIN_WHEEL_TURNS 0.45472842F
// the most the ground's height lifts or drops a wheel
#define CHAIN_WHEEL_LIFT_LIMIT 0.35F
#define CHAIN_WHEEL_LIFT 0.025F // added to the ground's height
#define CHAIN_LINK_LENGTH 0.229358F
// how far the links lie in from their wheels, toward the unit's middle
#define CHAIN_LINK_SIDE_X 0.13F
// how far outside a side's first, second and last wheels the links pass, and
// outside its others
#define CHAIN_LINK_CLEARANCE 0.1F
#define CHAIN_LINK_CLEARANCE_INNER 0.05F
// the wheels of a side, which are a run of chain_wheel_specs
#define CHAIN_SIDE_WHEELS 8
// angles about x in ANGLE_TURN units. the first arc runs from 220 degrees minus
// the track angle to 350 degrees. the last ends at 180 degrees
#define CHAIN_FIRST_ARC_FROM 0x9c71
#define CHAIN_FIRST_ARC_TO 0xf8e3
#define CHAIN_LAST_ARC_TO ANGLE_HALF_TURN

#define PART_COPY_MESH 9
#define PART_COPY_NODES 6
#define PART_COPY_FIRST_PART 1
#define PART_COPIES_TURNED_FIRST 3 // rotate these copies 180 degrees about y
#define NODE_PART_COPIES 5

// wrap a side's run to within one link length
//
// @hack spelling: a macro, not an inline function that takes the
// distance's address
#define CHAIN_LINK_WRAP(distance)                                              \
    {                                                                          \
        while ((distance) < 0.0F)                                              \
            (distance) += CHAIN_LINK_LENGTH;                                   \
        while ((distance) >= CHAIN_LINK_LENGTH)                                \
            (distance) -= CHAIN_LINK_LENGTH;                                   \
    }

// null holder marks a free slot. except for motion records, the holder is the
// MESH_COMMAND_EXTRA_NODES node

// how a chain moves with the unit that carries it
struct ChainMotion {
    Matrix matrix; // the placing of the unit's part 0 at the last step
    float travel[4]; // along the part's z, by the indices above
    int frame; // the frame_count of its last step
    // the node of the wheels, or the CHAIN_MOTION_MESH node of the links
    void *holder;
    bool fresh; // it has yet to step, and its matrix isn't the unit's
    char pad_59[7];
};

struct ChainWheelSpec {
    float position[3]; // in the space of the unit's part 0
    char position_w[4];
    short mesh_index;
    signed char probe; // ground height index, or -1
    unsigned char mirrored; // right side, rotated 180 degrees about y
    float radius;
    char pad_18[8];
};

struct ChainWheel {
    ModelNode *node;
    ModelNode *holder;
    ChainWheelSpec *spec;
    int angle; // about x, ANGLE_TURN to a turn
    ChainMotion *motion;
};

struct ChainLinks {
    int count;
    ModelNode *node; // null until the links are first queued
    // in matrix_pool. they must follow each other there, for the draw walks
    // on from the first
    Matrix *matrices[CHAIN_LINK_MATRICES];
    ModelNode *holder;
    ChainMotion *motion;
};

ChainWheelSpec chain_wheel_specs[CHAIN_WHEEL_SPECS] = {
#include "model/extra_nodes/chain_wheel_specs.inc"
};

ChainWheel chain_wheels[CHAIN_WHEELS];

ChainMotion chain_motions[CHAIN_MOTIONS];

ChainLinks chain_links[CHAIN_LINK_SETS];

// return holder's motion, or null
//
// @hack link: __forceinline, not inline, to keep the search inline in
// unit_chain_moved
__forceinline ChainMotion *chain_motion_find(void *holder)
{
    ChainMotion *found = 0;
    for (unsigned int i = 0; i < CHAIN_MOTIONS; i++) {
        if (holder == chain_motions[i].holder) {
            found = &chain_motions[i];
            break;
        }
    }
    return found;
}

struct NodePartCopies {
    ModelNode *nodes[PART_COPY_NODES]; // each null until first queued
    ModelNode *holder;
};

int chain_wheels_release(ModelNode *holder);
int chain_wheels_step(Unit *unit, ModelNode *holder, MeshCommand *command);
int chain_wheels_queue(Unit *unit, ModelNode *holder);
int chain_links_release(ModelNode *holder);
int chain_links_queue(Unit *unit, ModelNode *holder);
int node_part_copies_release(ModelNode *holder);
int node_part_copies_queue(Unit *unit, ModelNode *holder);

static inline void matrix_translate_yx_first(float x, float y, float z)
{
    matrix_current._41 = (matrix_current._21 * y + matrix_current._11 * x) +
                         matrix_current._31 * z + matrix_current._41;
    matrix_current._42 = (matrix_current._22 * y + matrix_current._12 * x) +
                         matrix_current._32 * z + matrix_current._42;
    matrix_current._43 = (matrix_current._23 * y + matrix_current._13 * x) +
                         matrix_current._33 * z + matrix_current._43;
}
static inline ChainWheel *chain_wheel_unused(void)
{
    for (unsigned int i = 0; i < CHAIN_WHEELS; i++) {
        if (!chain_wheels[i].holder) {
            return &chain_wheels[i];
        }
    }
    return 0;
}
static inline void matrix_translate_xz_first(float x, float y, float z)
{
    matrix_current.m[12] = (matrix_current.m[0] * x + matrix_current.m[8] * z) +
                           matrix_current.m[4] * y + matrix_current.m[12];
    matrix_current.m[13] = (matrix_current.m[1] * x + matrix_current.m[9] * z) +
                           matrix_current.m[5] * y + matrix_current.m[13];
    matrix_current.m[14] =
        (matrix_current.m[2] * x + matrix_current.m[10] * z) +
        matrix_current.m[6] * y + matrix_current.m[14];
}
static inline Mesh *model_mesh_file_reread(Model *model, int index)
{
#ifdef NGB_ARM64
    return model_mesh(model, index);
#else
    Pack *meshes = *(Pack **)((char *)model->file + model->file->pack.offsets);
    return ((Mesh **)((char *)meshes + meshes->offsets))[index];
#endif
}
// return the angle that `length` of links spans round a wheel of `radius`
static inline int chain_arc_angle(float length, float radius)
{
    float degrees =
        (length / ((radius + CHAIN_LINK_CLEARANCE) * TURN_RADIANS)) *
        TURN_DEGREES;
    return angle_from_degrees_by_reciprocal(degrees);
}

NodePartCopies node_part_copies[NODE_PART_COPIES];

int node_extra_release(MeshCommand *command, ModelNode *node)
{
    // @hack spelling: the links' and copies' cases return 0 after their release
    // call, not the call's result
    int result = 0;
    switch (command->variant) {
    case MESH_EXTRA_CHAIN_WHEELS:
        result = chain_wheels_release(node);
        break;
    case MESH_EXTRA_CHAIN_LINKS:
        chain_links_release(node);
        return 0;
    case MESH_EXTRA_PART_COPIES:
        node_part_copies_release(node);
        return 0;
    }
    return result;
}

// @hack link: keep the unused command parameter through chain_wheels_step and
// chain_wheels_take for node_command_release, node_command_step and
// node_command_release_if_any
int node_extra_step(MeshCommand *command, Unit *unit, ModelNode *node)
{
    int result = 0;
    switch (command->variant) {
    case MESH_EXTRA_CHAIN_WHEELS:
        result = chain_wheels_step(unit, node, command);
        break;
    case MESH_EXTRA_CHAIN_LINKS:
        return 0;
    case MESH_EXTRA_PART_COPIES:
        return 0;
    }
    return result;
}

int node_extra_queue(Unit *unit, ModelNode *node, MeshCommand *command)
{
    int result = 0;
    switch (command->variant) {
    case MESH_EXTRA_CHAIN_WHEELS:
        result = chain_wheels_queue(unit, node);
        break;
    case MESH_EXTRA_CHAIN_LINKS:
        result = chain_links_queue(unit, node);
        break;
    case MESH_EXTRA_PART_COPIES:
        result = node_part_copies_queue(unit, node);
        break;
    }
    return result;
}

// return holder's motion or one taken for it, or null when none is free
ChainMotion *chain_motion_find_or_take(void *holder)
{
    ChainMotion *motion = chain_motion_find(holder);
    if (!motion) {
        for (unsigned int i = 0; i < CHAIN_MOTIONS; i++) {
            if (!chain_motions[i].holder) {
                motion = &chain_motions[i];
                // @hack spelling: the fields are set out of order, not in their
                // declared order
                motion->frame = system_state.frame_count - 1;
                matrix_base_get(&motion->matrix);
                motion->fresh = true;
                motion->holder = holder;
                floats4_clear(motion->travel);
                return motion;
            }
        }
    }
    return motion;
}

// measure how far each side moved since the last step, at most once a frame
void chain_motion_step(Unit *unit, ChainMotion *motion)
{
    if (system_state.frame_count == motion->frame) {
        return;
    }
    if (motion->fresh) {
        matrix_load_at(unit->matrices, unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_current_get(&motion->matrix);
        motion->fresh = false;
    } else {
        matrix_load(&motion->matrix);
    }
    Vector left;
    Vector right;
    point_set(&left, CHAIN_SIDE_X, 0.0F, 0.0F);
    point_set(&right, -CHAIN_SIDE_X, 0.0F, 0.0F);
    // previous track positions in the unit's current space
    Vector left_moved;
    Vector right_moved;
    matrix_current_transform_point(&left_moved.x, &left.x);
    matrix_current_transform_point(&right_moved.x, &right.x);
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_current_get(&motion->matrix);
    // @hack redundant: matrix_load_inverse takes placing, a second copy of
    // motion->matrix, not &motion->matrix
    __declspec(align(16)) Matrix placing;
    matrix_current_get(&placing);
    matrix_load_inverse(&placing);
    matrix_current_transform_point_in_place(&left_moved.x);
    matrix_current_transform_point_in_place(&right_moved.x);
    motion->travel[CHAIN_MOVED_LEFT] = left_moved.z;
    motion->travel[CHAIN_MOVED_RIGHT] = right_moved.z;
    motion->travel[CHAIN_RUN_LEFT] += left_moved.z;
    CHAIN_LINK_WRAP(motion->travel[CHAIN_RUN_LEFT]);
    motion->travel[CHAIN_RUN_RIGHT] += right_moved.z;
    CHAIN_LINK_WRAP(motion->travel[CHAIN_RUN_RIGHT]);
    vector_subtract(&left_moved, &left_moved, &left);
    vector_subtract(&right_moved, &right_moved, &right);
    if (scene_current != SCENE_NONE) {
        // @bug logic: fresh was cleared above, so its test never holds. a
        // motion's first step finds neither side moved, and a scene starts
        // without the ground being measured
        if (motion->fresh || float_abs(left_moved.x) > CHAIN_MOVE_STILL ||
            float_abs(left_moved.y) > CHAIN_MOVE_STILL ||
            float_abs(left_moved.z) > CHAIN_MOVE_STILL ||
            float_abs(right_moved.x) > CHAIN_MOVE_STILL ||
            float_abs(right_moved.y) > CHAIN_MOVE_STILL ||
            float_abs(right_moved.z) > CHAIN_MOVE_STILL) {
            ground_fit_measure(unit);
        }
        if (scene_current == CHAIN_ADVANCE_SCENE &&
            scene_clock >= CHAIN_ADVANCE_FROM &&
            scene_clock <= CHAIN_ADVANCE_TO) {
            motion->travel[CHAIN_RUN_LEFT] += CHAIN_ADVANCE;
            motion->travel[CHAIN_MOVED_LEFT] += CHAIN_ADVANCE;
            CHAIN_LINK_WRAP(motion->travel[CHAIN_RUN_LEFT]);
            motion->travel[CHAIN_RUN_RIGHT] += CHAIN_ADVANCE;
            motion->travel[CHAIN_MOVED_RIGHT] += CHAIN_ADVANCE;
            CHAIN_LINK_WRAP(motion->travel[CHAIN_RUN_RIGHT]);
        }
    }
    motion->frame = system_state.frame_count;
}

// take a randomly turned wheel for each spec while wheels last. it returns 0
int chain_wheels_take(ModelNode *holder, MeshCommand *command)
{
    ChainWheelSpec *spec = chain_wheel_specs;
    for (int i = 0; i < CHAIN_WHEEL_SPECS; i++, spec++) {
        ChainWheel *wheel = chain_wheel_unused();
        if (wheel) {
            // @bug memory: a failed model_node_add leaves a null wheel node for
            // both queue and release
            wheel->node =
                model_node_add(node_list_model(holder->list), spec->mesh_index);
            wheel->holder = holder;
            wheel->spec = spec;
            // rand()'s 15 bits, doubled to span the angle's whole turn
            wheel->angle = (rand() * 2) & 0xffff;
            // @bug memory: an exhausted motion pool leaves a null pointer for
            // the wheel update
            wheel->motion = chain_motion_find_or_take(holder);
        }
    }
    return 0;
}

// free holder's wheels, with their nodes and motion. it returns 0
int chain_wheels_release(ModelNode *holder)
{
    ChainWheel *wheel = chain_wheels;
    for (int left = CHAIN_WHEELS; left; left--, wheel++) {
        if (wheel->holder == holder) {
            node_remove(wheel->node->list, wheel->node);
            wheel->node = 0;
            wheel->holder = 0;
            if (wheel->motion) {
                wheel->motion->holder = 0;
                wheel->motion = 0;
            }
        }
    }
    return 0;
}

// take wheels for a holder that has none, even while paused. unless paused,
// rotate each side by its travel. returns 0
int chain_wheels_step(Unit *unit, ModelNode *holder, MeshCommand *command)
{
    bool held = false;
    for (unsigned int i = 0; i < CHAIN_WHEELS; i++) {
        if (holder == chain_wheels[i].holder) {
            held = true;
            break;
        }
    }
    if (!held) {
        chain_wheels_take(holder, command);
    }
    if (world_paused) {
        return 0;
    }
    matrix_stack_push();
    // @hack spelling: wheel stepped, as in chain_wheels_release
    ChainWheel *wheel = chain_wheels;
    for (int left = CHAIN_WHEELS; left; left--, wheel++) {
        if (wheel->holder == holder) {
            chain_motion_step(unit, wheel->motion);
            float travel = wheel->spec->mirrored
                               ? wheel->motion->travel[CHAIN_MOVED_RIGHT]
                               : wheel->motion->travel[CHAIN_MOVED_LEFT];
            float degrees = travel * CHAIN_WHEEL_TURNS;
            degrees *= TURN_DEGREES;
            wheel->angle -= angle_from_degrees_by_reciprocal(degrees);
        }
    }
    matrix_stack_pop();
    return 0;
}

// queue holder's wheels, each lifted by the ground under it. it returns 1,
// with nothing queued, for a unit that isn't a CHAR_TANK
int chain_wheels_queue(Unit *unit, ModelNode *holder)
{
    matrix_stack_push();
    float heights[GROUND_FIT_SAMPLES];
    // @bug memory: this return leaves the push above without its pop. after
    // MATRIX_STACK_DEPTH of them, a push writes below the stack
    if (!ground_fit_heights_get(heights, unit)) {
        return 1;
    }
    for (unsigned int i = 0; i < CHAIN_WHEELS; i++) {
        ChainWheel *wheel = &chain_wheels[i];
        if (wheel->holder != holder) {
            continue;
        }
        matrix_load_at(unit->matrices, unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        float z = wheel->spec->position[2];
        float y = wheel->spec->position[1];
        float x = wheel->spec->position[0];
        float a, b, c;
        a = matrix_current._11 * x;
        b = matrix_current._21 * y;
        c = matrix_current._31 * z;
        matrix_current._41 = (c + a) + b + matrix_current._41;
        a = matrix_current._12 * x;
        b = matrix_current._22 * y;
        c = matrix_current._32 * z;
        matrix_current._42 = (c + a) + b + matrix_current._42;
        a = matrix_current._13 * x;
        b = matrix_current._23 * y;
        c = matrix_current._33 * z;
        matrix_current._43 = (c + a) + b + matrix_current._43;
        Vector lift;
        lift.x = 0.0F;
        lift.y = 0.0F;
        lift.z = 0.0F;
        if (wheel->spec->probe >= 0) {
            heights[wheel->spec->probe] =
                heights[wheel->spec->probe] > CHAIN_WHEEL_LIFT_LIMIT
                    ? CHAIN_WHEEL_LIFT_LIMIT
                    : heights[wheel->spec->probe];
            heights[wheel->spec->probe] =
                -CHAIN_WHEEL_LIFT_LIMIT > heights[wheel->spec->probe]
                    ? -CHAIN_WHEEL_LIFT_LIMIT
                    : heights[wheel->spec->probe];
            lift.y = heights[wheel->spec->probe] + CHAIN_WHEEL_LIFT;
        }
        matrix_translate_yx_first(lift.x, lift.y, lift.z);
        if (wheel->spec->mirrored) {
            matrix_rotate_x(wheel->angle);
            matrix_rotate_y(ANGLE_HALF_TURN);
        } else {
            matrix_rotate_x(wheel->angle);
        }
        __declspec(align(16)) Matrix placed;
        matrix_current_get(&placed);
        wheel->node->states = 0;
        wheel->node->matrix = matrix_pool_add(&placed);
        wheel->node->alpha = holder->alpha;
        wheel->node->lighting = holder->lighting;
        node_mesh_queue(unit->model, wheel->node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
    return 0;
}

int unit_chain_moved(Unit *unit, float *left, float *right)
{
    int result = 0;
    if (unit && unit->family == UNIT_CHARACTER && unit->model) {
        // @bug logic: without a CHAIN_MOTION_MESH node, the null pointer
        // matches the holder of a free slot
        ChainMotion *motion =
            chain_motion_find(model_node_first(unit->model, CHAIN_MOTION_MESH));
        if (motion) {
            *left = motion->travel[CHAIN_MOVED_LEFT];
            *right = motion->travel[CHAIN_MOVED_RIGHT];
            result = 1;
        }
    }
    return result;
}

// return holder's links, or take a set for it, with no matrices either way. it
// returns null when none is free
ChainLinks *chain_links_find_or_take(ModelNode *holder)
{
    ChainLinks *links = 0;
    for (unsigned int i = 0; i < CHAIN_LINK_SETS; i++) {
        if (holder == chain_links[i].holder) {
            ChainLinks *kept = &chain_links[i];
            kept->count = 0;
            return kept;
        }
    }
    for (unsigned int i = 0; i < CHAIN_LINK_SETS; i++) {
        if (!chain_links[i].holder) {
            links = &chain_links[i];
            links->count = 0;
            links->node = 0;
            links->holder = holder;
            // @bug memory: an exhausted motion pool leaves a null pointer for
            // the link queue
            //
            // @bug logic: without a CHAIN_MOTION_MESH node, the null holder
            // matches a free slot. the links use it without taking it, so
            // another holder can take it too
            links->motion = chain_motion_find_or_take(model_node_first(
                node_list_model(holder->list), CHAIN_MOTION_MESH));
            break;
        }
    }
    return links;
}

// return the links' node, or make it. its mesh is given CHAIN_CULLED_AS_MESH's
// sphere, and its materials are hidden, for only its states draw. it returns
// null when no node is free
ModelNode *chain_links_node(ChainLinks *links)
{
    if (!links->node) {
        links->node = model_node_add(node_list_model(links->holder->list),
                                     CHAIN_LINKS_MESH);
        ModelNodeList *list = links->holder->list;
        Mesh *from =
            model_mesh_file_reread(node_list_model(list), CHAIN_CULLED_AS_MESH);
        Mesh *to =
            model_mesh_file_reread(node_list_model(list), CHAIN_LINKS_MESH);
        vector_copy(&to->sphere, &from->sphere);
        for (int i = 0; i < to->part_count_signed; i++) {
            vector_copy(&to->parts[i].sphere, &from->sphere);
            to->parts[i].material->shown = 0;
        }
    }
    return links->node;
}

// free holder's links, with their node. it returns 0
int chain_links_release(ModelNode *holder)
{
    for (unsigned int i = 0; i < CHAIN_LINK_SETS; i++) {
        if (holder == chain_links[i].holder) {
            ChainLinks *links = &chain_links[i];
            // @bug memory: node_remove dereferences null if allocation failed
            node_remove(holder->list, links->node);
            links->node = 0;
            links->count = 0;
            links->holder = 0;
            links->motion = 0;
            return 0;
        }
    }
    return 0;
}

// centre the matrix on the segment. align z with toward - from and keep x as
// close as possible to the world x axis
Matrix *matrix_along_segment(Matrix *to, const float *from, const float *toward)
{
    matrix_copy_inline(to, &matrix_base);
    Vector side = {1.0F, 0.0F, 0.0F, 0.0F};
    Vector along;
    Vector middle;
    Vector up;
    along.x = toward[0] - from[0];
    along.y = toward[1] - from[1];
    along.z = toward[2] - from[2];
    middle.x = from[0] + toward[0];
    middle.y = from[1] + toward[1];
    middle.z = from[2] + toward[2];
    vector_scale(&middle, &middle, 0.5F);
    vector_cross_inline(&up, &along, &side);
    vector_cross_inline(&side, &up, &along);
    vector_normalize(&side, &side);
    vector_normalize(&up, &up);
    vector_normalize(&along, &along);
    to->_11 = side.x;
    to->_12 = side.y;
    to->_13 = side.z;
    to->_21 = up.x;
    to->_22 = up.y;
    to->_23 = up.z;
    to->_31 = along.x;
    to->_32 = along.y;
    to->_33 = along.z;
    to->_41 = middle.x;
    to->_42 = middle.y;
    to->_43 = middle.z;
    return to;
}

// draw the material strip once per link
//
// @bug memory: exhausting matrix_pool while queueing links leads to a null or
// out-of-bounds read here
void chain_links_draw(ChainLinks *links, Material *material)
{
    Matrix *matrix = links->matrices[0];
    for (int i = 0; i < links->count; i++, matrix++) {
        world_set_cached(matrix);
        material_strip_draw(material);
    }
}

// queue both tracks as one node. each side starts partway around the first
// wheel, follows the ground beneath the other wheels and wraps up the last
// wheel. each side's run sets its starting offset. return 1 without queuing
// anything for non-tanks or an exhausted link pool
int chain_links_queue(Unit *unit, ModelNode *holder)
{
    float heights[GROUND_FIT_SAMPLES];
    if (!ground_fit_heights_get(heights, unit)) {
        return 1;
    }
    ChainLinks *links = chain_links_find_or_take(holder);
    if (!links) {
        return 1;
    }
    matrix_stack_push();
    for (int side = 0; side < CHAIN_SIDES; side++) {
        float offset = side ? -CHAIN_LINK_SIDE_X : CHAIN_LINK_SIDE_X;
        int first = side ? 0 : CHAIN_SIDE_WHEELS;
        float run = side ? links->motion->travel[CHAIN_RUN_LEFT]
                         : links->motion->travel[CHAIN_RUN_RIGHT];
        int start = CHAIN_FIRST_ARC_FROM -
                    chain_arc_angle(run, chain_wheel_specs[first].radius);
        matrix_load_base();
        matrix_translate_xz_first(chain_wheel_specs[first].position[0],
                                  chain_wheel_specs[first].position[1],
                                  chain_wheel_specs[first].position[2]);
        matrix_rotate_x(start);
        matrix_translate_xyz(
            offset, -chain_wheel_specs[first].radius - CHAIN_LINK_CLEARANCE,
            0.0F);
        Vector point;
        point.x = matrix_current._41;
        point.y = matrix_current._42;
        point.z = matrix_current._43;
        for (int angle =
                 start + chain_arc_angle(CHAIN_LINK_LENGTH,
                                         chain_wheel_specs[first].radius);
             angle <= CHAIN_FIRST_ARC_TO;
             angle += chain_arc_angle(CHAIN_LINK_LENGTH,
                                      chain_wheel_specs[first].radius)) {
            matrix_load_base();
            matrix_translate_xz_first(chain_wheel_specs[first].position[0],
                                      chain_wheel_specs[first].position[1],
                                      chain_wheel_specs[first].position[2]);
            float s, c;
            sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
            rows_rotate(&matrix_current._21, &matrix_current._31, s, c);
            matrix_translate_xyz(
                offset, -chain_wheel_specs[first].radius - CHAIN_LINK_CLEARANCE,
                0.0F);
            Vector next;
            next.x = matrix_current._41;
            next.y = matrix_current._42;
            next.z = matrix_current._43;
            __declspec(align(16)) Matrix link;
            matrix_along_segment(&link, &next.x, &point.x);
            matrix_load_at(unit->matrices, unit->position);
            matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            matrix_product(&matrix_current, &link, &matrix_current);
            matrix_current_get(&link);
            links->matrices[links->count++] = matrix_pool_add(&link);
            vector_copy3(&point, &next);
        }
        for (int i = 1; i < CHAIN_SIDE_WHEELS; i++) {
            Vector target;
            floats3_copy(&target.x, chain_wheel_specs[first + i].position);
            target.x += offset;
            target.y -= chain_wheel_specs[first + i].radius;
            if (i == 1 || i == CHAIN_SIDE_WHEELS - 1) {
                target.y -= CHAIN_LINK_CLEARANCE;
            } else {
                target.y -= CHAIN_LINK_CLEARANCE_INNER;
            }
            if (chain_wheel_specs[first + i].probe >= 0) {
                // @bug logic: only the wheel height is capped at
                // CHAIN_WHEEL_LIFT_LIMIT. on steep ground the links can
                // intersect the wheel or leave a gap
                target.y += heights[chain_wheel_specs[first + i].probe];
            }
            // whole links toward the target, until the next would pass it
            for (;;) {
                Vector step;
                vector_subtract(&step, &target, &point);
                vector_set_length(&step, &step, CHAIN_LINK_LENGTH);
                Vector next;
                vector_add(&next, &point, &step);
                Vector rest;
                vector_subtract(&rest, &target, &next);
                if (vector_dot_inline(&step, &rest) <= 0.0F) {
                    break;
                }
                __declspec(align(16)) Matrix link;
                matrix_along_segment(&link, &next.x, &point.x);
                matrix_load_at(unit->matrices, unit->position);
                matrix_product(&matrix_current,
                               &unit->matrices[UNIT_OWN_MATRICES],
                               &matrix_current);
                matrix_product(&matrix_current, &link, &matrix_current);
                matrix_current_get(&link);
                links->matrices[links->count++] = matrix_pool_add(&link);
                vector_copy3(&point, &next);
            }
        }
        // one more toward the last wheel's bottom, even past it
        Vector next;
        {
            Vector step;
            Vector end;
            floats3_copy(
                &end.x,
                chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].position);
            end.x += offset;
            end.y -= chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].radius;
            end.y -= CHAIN_LINK_CLEARANCE;
            vector_subtract(&step, &end, &point);
            vector_set_length(&step, &step, CHAIN_LINK_LENGTH);
            vector_add(&next, &point, &step);
            __declspec(align(16)) Matrix link;
            matrix_along_segment(&link, &next.x, &point.x);
            matrix_load_at(unit->matrices, unit->position);
            matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            matrix_product(&matrix_current, &link, &matrix_current);
            matrix_current_get(&link);
            links->matrices[links->count++] = matrix_pool_add(&link);
            vector_copy3(&point, &next);
        }
        // wrap the remaining distance around the last wheel
        Vector from_center;
        from_center.y =
            next.y -
            chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].position[1];
        from_center.z =
            next.z -
            chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].position[2];
        for (int angle =
                 chain_arc_angle(
                     CHAIN_LINK_LENGTH,
                     chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].radius) -
                 (int)(-atan2(-from_center.z, -from_center.y) *
                       RADIANS_TO_ANGLE);
             angle <= CHAIN_LAST_ARC_TO;
             angle += chain_arc_angle(
                 CHAIN_LINK_LENGTH,
                 chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].radius)) {
            matrix_load_base();
            matrix_translate_xz_first(
                chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].position[0],
                chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].position[1],
                chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].position[2]);
            // @hack spelling: the turn by sin_cos_single and rows_rotate, as
            // round the first wheel
            float s, c;
            sin_cos_single(ANGLE_RADIANS(angle), &s, &c);
            rows_rotate(&matrix_current._21, &matrix_current._31, s, c);
            matrix_translate_xyz(
                offset,
                -chain_wheel_specs[first + CHAIN_SIDE_WHEELS - 1].radius -
                    CHAIN_LINK_CLEARANCE,
                0.0F);
            Vector next;
            next.x = matrix_current._41;
            next.y = matrix_current._42;
            next.z = matrix_current._43;
            __declspec(align(16)) Matrix link;
            matrix_along_segment(&link, &next.x, &point.x);
            matrix_load_at(unit->matrices, unit->position);
            matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            matrix_product(&matrix_current, &link, &matrix_current);
            matrix_current_get(&link);
            links->matrices[links->count++] = matrix_pool_add(&link);
            vector_copy3(&point, &next);
        }
    }
    ModelNode *node = chain_links_node(links);
    if (node) {
        PassStates *mesh_states =
            pass_states_find_or_add(&node->states, PASS_STATES_MESH);
        if (mesh_states) {
            StateCommand *command = &state_commands[state_command_count++];
            if (state_command_count < STATE_COMMANDS) {
                // @hack spelling: next is set twice and the fields are set out
                // of order, not each once in order
                command->next = 0;
                command->second = (StateWord)links;
                command->kind = STATE_CALL_WITH_MATERIAL;
                command->stage = STATE_STAGE_MATERIAL;
                command->first =
                    (StateWord)STATE_MATERIAL_CALLBACK(chain_links_draw);
                command->next = mesh_states->draw;
                mesh_states->draw = command;
                matrix_load_at(unit->matrices, unit->position);
                matrix_product(&matrix_current,
                               &unit->matrices[UNIT_OWN_MATRICES],
                               &matrix_current);
                __declspec(align(16)) Matrix placed;
                matrix_current_get(&placed);
                node->states = mesh_states;
                node->matrix = matrix_pool_add(&placed);
                node->alpha = holder->alpha;
                node->lighting = holder->lighting;
                node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
            }
        }
    }
    matrix_stack_pop();
    return 0;
}

// return holder's part copies, or take a set for it with no nodes. it returns
// null when none is free
NodePartCopies *node_part_copies_find_or_take(ModelNode *holder)
{
    NodePartCopies *copies = 0;
    for (unsigned int i = 0; i < NODE_PART_COPIES; i++) {
        if (holder == node_part_copies[i].holder) {
            return &node_part_copies[i];
        }
    }
    for (unsigned int i = 0; i < NODE_PART_COPIES; i++) {
        if (!node_part_copies[i].holder) {
            copies = &node_part_copies[i];
            for (int j = 0; j < PART_COPY_NODES; j++) {
                copies->nodes[j] = 0;
            }
            copies->holder = holder;
            break;
        }
    }
    return copies;
}

// free holder's part copies, with their nodes. it returns 0
int node_part_copies_release(ModelNode *holder)
{
    for (unsigned int i = 0; i < NODE_PART_COPIES; i++) {
        if (holder == node_part_copies[i].holder) {
            NodePartCopies *copies = &node_part_copies[i];
            ModelNodeList *list = holder->list;
            for (int j = 0; j < PART_COPY_NODES; j++) {
                if (copies->nodes[j]) {
                    node_remove(list, copies->nodes[j]);
                }
                copies->nodes[j] = 0;
            }
            copies->holder = 0;
            return 0;
        }
    }
    return 0;
}

// queue PART_COPY_MESH at each part. returns 0
int node_part_copies_queue(Unit *unit, ModelNode *holder)
{
    int result = 0;
    NodePartCopies *copies = node_part_copies_find_or_take(holder);
    matrix_stack_push();
    if (copies) {
        for (int i = 0; i < PART_COPY_NODES; i++) {
            if (!copies->nodes[i]) {
                // @bug memory: with no node free, the stores go through null
                copies->nodes[i] = model_node_add(
                    node_list_model(copies->holder->list), PART_COPY_MESH);
            }
            copies->nodes[i]->states = 0;
            copies->nodes[i]->alpha = holder->alpha;
            copies->nodes[i]->lighting = holder->lighting;
            matrix_load_at(unit->matrices, unit->position);
            // @bug logic: when unit->scale returns to 1, a copy keeps its
            // previous scale, and node_mesh_queue still culls it by that scale
            //
            // @hack spelling: 1.0F != unit->scale, not unit->scale != 1.0F
            if (1.0F != unit->scale) {
                matrix_scale(unit->scale, unit->scale, unit->scale);
                copies->nodes[i]->scale = unit->scale;
                node_queue_normalize_normals(copies->nodes[i]);
            }
            matrix_product(
                &matrix_current,
                &unit->matrices[UNIT_OWN_MATRICES + PART_COPY_FIRST_PART + i],
                &matrix_current);
            if (i >= PART_COPIES_TURNED_FIRST) {
                matrix_rotate_y(ANGLE_HALF_TURN);
            }
            __declspec(align(16)) Matrix placed;
            matrix_current_get(&placed);
            copies->nodes[i]->matrix = matrix_pool_add(&placed);
            node_mesh_queue(unit->model, copies->nodes[i], DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
    return result;
}
