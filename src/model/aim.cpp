// each active aim variant has its own pool. the node keeps its slot from
// its first update or draw request until destruction

#include <math.h>
#include "camera/view.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_command.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define NODE_AIM_PAIRS 3
#define NODE_AIM_GLARES 3
#define NODE_PITCHES_SLOW 3
#define NODE_PITCHES_HIGH 8
#define NODE_PITCHES_LOW 5
#define NODE_PITCHES_LOW_HELD 6

#define AIM_PAIR_TURNING_MESH 10
#define AIM_PAIR_TILTING_MESH 9
#define AIM_GLARE_TURNING_MESH 0x10
#define AIM_GLARE_TILTING_MESH 0xc
#define AIM_GLARE_FACING_MESH 0xe
#define AIM_GLARE_UNQUEUED_MESH 0xd

// offsets in part 0's space
#define AIM_PAIR_TILTING_PLACE 0.0F, -2.6287F, 3.1103F
#define AIM_PAIR_TURNING_PLACE 0.0F, -2.1014F, 3.0438F
#define AIM_GLARE_TURNING_PLACE 0.0F, -1.5291F, 4.6764F
#define AIM_GLARE_TILTING_PLACE 0.0F, -1.7542F, 4.6733F

#define AIM_PAIR_PART 1

// positive pitch tilts the z axis down. stop tracking the player beyond
// AIM_TURN_BEHIND in either direction
#define AIM_TURN_BEHIND DEGREES_RADIANS(150.0F)
#define AIM_TURN_LIMIT QUARTER_TURN_RADIANS
#define AIM_TILT_UP_LIMIT DEGREES_RADIANS(10.0F)
#define AIM_PAIR_TILT_DOWN_LIMIT DEGREES_RADIANS(80.0F)
#define AIM_GLARE_TILT_DOWN_LIMIT QUARTER_TURN_RADIANS
// rates in radians per frame
#define AIM_PAIR_RATE DEGREES_RADIANS(1.0F)
#define AIM_GLARE_RATE DEGREES_RADIANS(1.2F)

// facing falls from 1 along the node's +z axis to 0 at 60 degrees
#define AIM_FACING_COS 0.5F
#define AIM_FACING_SCALE (1.0F / (1.0F - AIM_FACING_COS))
#define AIM_FACING_DISTANCE 1.0F
#define AIM_GLARE_ALPHA 0.6F
// the flare queues within 41 degrees of the axis, but only becomes visible
// within 29 degrees. alpha also falls to zero at AIM_FLARE_REACH
#define AIM_FLARE_FACING 0.5F
#define AIM_FLARE_REACH 40.0F
#define AIM_FLARE_FACING_ZERO 0.75F
#define AIM_FLARE_FACING_SCALE (1.0F / (1.0F - AIM_FLARE_FACING_ZERO))
#define AIM_FLARE_GAIN 2.0F
#define AIM_FLARE_ALPHA_MOST 0.5F
#define AIM_FLARE_SIZE 0.5F
#define AIM_FLARE_DEPTH 0.15F

// aim above the player's part 0. pitch rates are in radians per step
#define PITCH_TARGET_HEIGHT 0.2F
#define PITCH_SLOW_MOVE_SUBCLASS 1
#define PITCH_SLOW_DOWN_LIMIT DEGREES_RADIANS(5.0F)
#define PITCH_SLOW_UP_LIMIT DEGREES_RADIANS(30.0F)
#define PITCH_SLOW_RATE DEGREES_RADIANS(0.25F)
#define PITCH_SLOW_SLACK DEGREES_RADIANS(2.5F)
#define PITCH_HIGH_DOWN_LIMIT DEGREES_RADIANS(60.0F)
#define PITCH_HIGH_UP_LIMIT DEGREES_RADIANS(10.0F)
#define PITCH_LOW_DOWN_LIMIT DEGREES_RADIANS(30.0F)
#define PITCH_LOW_UP_LIMIT DEGREES_RADIANS(50.0F)
#define PITCH_RATE DEGREES_RADIANS(0.5F)

// angles in radians. a null holder marks a free slot
struct NodePitch {
    float pitch;
    int frame; // the frame_count of its last step, which nothing reads
    ModelNode *holder;
};
struct NodeAimPair {
    float tilt;
    float turn;
    ModelNode *turning;
    ModelNode *tilting; // turns too
    int frame; // the frame_count of its last turn
    ModelNode *holder;
};
struct NodeAimGlare {
    float tilt;
    float turn;
    ModelNode *turning;
    ModelNode *tilting; // turns too
    ModelNode *facing; // faces the camera
    ModelNode *unqueued; // made and freed, but never drawn
    ModelNode *flare; // faces the camera, close to it
    int frame; // the frame_count of its last turn
    ModelNode *holder;
    Unit *unit; // the unit that carries the glare, set on its turns
    unsigned char skip; // skip one turn. never set
    char pad_29[3];
};

int node_aim_pair_free(ModelNode *node);
int node_aim_pair_turn(Unit *unit, ModelNode *node);
int node_aim_glare_free(ModelNode *node);
int node_aim_glare_turn(Unit *unit, ModelNode *node);
int node_pitch_slow_free(ModelNode *node);
int node_pitch_slow_step(ModelNode *node, Unit *unit);
int node_pitch_high_free(ModelNode *node);
int node_pitch_high_step(ModelNode *node);
int node_pitch_low_free(ModelNode *node);
int node_pitch_low_step(ModelNode *node);
int node_pitch_low_held_free(ModelNode *node);
int node_pitch_low_held_step(ModelNode *node, Unit *unit);

static inline void node_lighting_copy(NodeLighting *to,
                                      const NodeLighting *from)
{
    *to = *from;
}

static inline float step_held(float step, float rate)
{
    if (step > rate) {
        step = rate;
    } else if (-rate > step) {
        step = -rate;
    }
    return step;
}

NodeAimPair node_aim_pairs[NODE_AIM_PAIRS];

NodeAimGlare node_aim_glares[NODE_AIM_GLARES];

NodePitch node_pitches_slow[NODE_PITCHES_SLOW];

NodePitch node_pitches_high[NODE_PITCHES_HIGH];

NodePitch node_pitches_low[NODE_PITCHES_LOW];

NodePitch node_pitches_low_held[NODE_PITCHES_LOW_HELD];

int node_aim_command_release(ModelNode *node, MeshCommand *command)
{
    int result = 0;
    switch (command->variant) {
    case MESH_AIM_GLARE:
        result = node_aim_glare_free(node);
        break;
    case MESH_AIM_PAIR:
        result = node_aim_pair_free(node);
        break;
    case MESH_AIM_NONE:
        // @hack redundant: result is already zero
        result = 0;
        break;
    case MESH_AIM_PITCH_SLOW:
        result = node_pitch_slow_free(node);
        break;
    case MESH_AIM_PITCH_HIGH:
        result = node_pitch_high_free(node);
        break;
    case MESH_AIM_PITCH_LOW:
        result = node_pitch_low_free(node);
        break;
    case MESH_AIM_PITCH_LOW_HELD:
        result = node_pitch_low_held_free(node);
        break;
    }
    return result;
}

int node_aim_command_step(Unit *unit, ModelNode *node, MeshCommand *command)
{
    int result = 0;
    switch (command->variant) {
    case MESH_AIM_GLARE:
        result = node_aim_glare_turn(unit, node);
        break;
    case MESH_AIM_PAIR:
        result = node_aim_pair_turn(unit, node);
        break;
    case MESH_AIM_NONE:
        // @hack redundant: result is already zero
        result = 0;
        break;
    case MESH_AIM_PITCH_SLOW:
        result = node_pitch_slow_step(node, unit);
        break;
    case MESH_AIM_PITCH_HIGH:
        result = node_pitch_high_step(node);
        break;
    case MESH_AIM_PITCH_LOW:
        result = node_pitch_low_step(node);
        break;
    case MESH_AIM_PITCH_LOW_HELD:
        result = node_pitch_low_held_step(node, unit);
        break;
    }
    return result;
}

// reuse the node's slot or claim a free one facing straight ahead. return null
// if the pool is full
NodeAimPair *node_aim_pair_find_or_take(ModelNode *node)
{
    NodeAimPair *result = 0;
    for (unsigned int i = 0; i < NODE_AIM_PAIRS; i++) {
        NodeAimPair *pair = &node_aim_pairs[i];
        if (node == pair->holder) {
            result = pair;
            break;
        }
    }
    if (!result) {
        for (unsigned int i = 0; i < NODE_AIM_PAIRS; i++) {
            NodeAimPair *pair = &node_aim_pairs[i];
            if (!pair->holder) {
                pair->holder = node;
                pair->tilt = 0.0F;
                pair->turn = 0.0F;
                // @bug memory: a failed model_node_add leaves a null pointer
                // that both node_aim_pair_queue and node_aim_pair_free
                // dereference
                {
                    Model *model = node_list_model(node->list);
                    pair->turning =
                        model_node_add(model, AIM_PAIR_TURNING_MESH);
                }
                {
                    Model *model = node_list_model(node->list);
                    pair->tilting =
                        model_node_add(model, AIM_PAIR_TILTING_MESH);
                }
                pair->frame = system_state.frame_count - 1;
                result = pair;
                break;
            }
        }
    }
    return result;
}

int node_aim_pair_free(ModelNode *node)
{
    int result = 0;
    for (unsigned int i = 0; i < NODE_AIM_PAIRS; i++) {
        NodeAimPair *pair = &node_aim_pairs[i];
        if (node == pair->holder) {
            ModelNodeList *list = pair->holder->list;
            node_remove(list, pair->turning);
            node_remove(list, pair->tilting);
            pair->turning = 0;
            pair->tilting = 0;
            pair->holder = 0;
            result = 1;
            break;
        }
    }
    return result;
}

// face forward during cutscenes and when the player moves behind the pivot
int node_aim_pair_turn(Unit *unit, ModelNode *node)
{
    NodeAimPair *pair = node_aim_pair_find_or_take(node);
    if (!pair) {
        return 0;
    }
    if (system_state.frame_count == pair->frame) {
        return 0;
    }
    if (world_paused) {
        return 0;
    }
    matrix_stack_push();
    bool straight_ahead = false;
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_translate_xyz(AIM_PAIR_TILTING_PLACE);
    __declspec(align(16)) Matrix pivot;
    matrix_current_get(&pivot);
    matrix_load_inverse(&pivot);
    // @hack redundant: a copy of the inverse that nothing reads
    __declspec(align(16)) Matrix copy;
    matrix_current_get(&copy);
    Vector player; // in the pivot's space
    matrix_current_transform_point(&player.x, units[0].position);
    float turn = atan2(player.x, player.z);
    if (float_abs(turn) > AIM_TURN_BEHIND) {
        turn = 0.0F;
        straight_ahead = true;
    }
    if (scene_current != SCENE_NONE) {
        turn = 0.0F;
        straight_ahead = true;
    } else if (turn > AIM_TURN_LIMIT) {
        turn = AIM_TURN_LIMIT;
    } else if (-AIM_TURN_LIMIT > turn) {
        turn = -AIM_TURN_LIMIT;
    }
    float step = turn - pair->turn;
    step = step_held(step, AIM_PAIR_RATE);
    float tilt = atan2(-player.y, length_xz(player.x, player.z));
    pair->turn += step;
    if (straight_ahead) {
        tilt = 0.0F;
    } else if (tilt > AIM_PAIR_TILT_DOWN_LIMIT) {
        tilt = AIM_PAIR_TILT_DOWN_LIMIT;
    } else if (-AIM_TILT_UP_LIMIT > tilt) {
        tilt = -AIM_TILT_UP_LIMIT;
    }
    step = tilt - pair->tilt;
    step = step_held(step, AIM_PAIR_RATE);
    pair->tilt += step;
    matrix_load_base();
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_translate_xyz(AIM_PAIR_TILTING_PLACE);
    matrix_rotate_y_radians(pair->turn);
    matrix_rotate_x_radians(pair->tilt);
    matrix_current_get(&pivot);
    matrix_copy(&unit->matrices[UNIT_OWN_MATRICES + AIM_PAIR_PART], &pivot);
    matrix_pop(1);
    pair->frame = system_state.frame_count;
    return 1;
}

int node_aim_pair_queue(Unit *unit, ModelNode *node)
{
    NodeAimPair *pair = node_aim_pair_find_or_take(node);
    if (!pair) {
        return 0;
    }
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_translate_xyz(AIM_PAIR_TURNING_PLACE);
    matrix_rotate_y_radians(pair->turn);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    pair->turning->states = 0;
    pair->turning->matrix = matrix_pool_add(&placed);
    pair->turning->alpha = node->alpha;
    pair->turning->lighting = node->lighting;
    node_mesh_queue(unit->model, pair->turning, DRAW_GROUP_FRAME);
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_translate_xyz(AIM_PAIR_TILTING_PLACE);
    matrix_rotate_y_radians(pair->turn);
    matrix_rotate_x_radians(pair->tilt);
    matrix_current_get(&placed);
    pair->tilting->states = 0;
    pair->tilting->matrix = matrix_pool_add(&placed);
    pair->tilting->alpha = node->alpha;
    pair->tilting->lighting = node->lighting;
    node_mesh_queue(unit->model, pair->tilting, DRAW_GROUP_FRAME);
    matrix_pop(1);
    return 0;
}

NodeAimGlare *node_aim_glare_find_or_take(ModelNode *node)
{
    NodeAimGlare *result = 0;
    for (unsigned int i = 0; i < NODE_AIM_GLARES; i++) {
        NodeAimGlare *glare = &node_aim_glares[i];
        if (node == glare->holder) {
            result = glare;
            break;
        }
    }
    if (!result) {
        for (unsigned int i = 0; i < NODE_AIM_GLARES; i++) {
            NodeAimGlare *glare = &node_aim_glares[i];
            if (!glare->holder) {
                glare->holder = node;
                glare->tilt = 0.0F;
                glare->turn = 0.0F;
                // @bug memory: a failed model_node_add leaves a null pointer in
                // the glare, just as it does in a pair
                //
                // @hack spelling: look up the model in a separate block for
                // each node
                {
                    Model *model = node_list_model(node->list);
                    glare->turning =
                        model_node_add(model, AIM_GLARE_TURNING_MESH);
                }
                {
                    Model *model = node_list_model(node->list);
                    glare->tilting =
                        model_node_add(model, AIM_GLARE_TILTING_MESH);
                }
                {
                    Model *model = node_list_model(node->list);
                    glare->facing =
                        model_node_add(model, AIM_GLARE_FACING_MESH);
                }
                {
                    Model *model = node_list_model(node->list);
                    glare->unqueued =
                        model_node_add(model, AIM_GLARE_UNQUEUED_MESH);
                }
                {
                    Model *model = node_list_model(node->list);
                    glare->flare = model_node_add(model, AIM_GLARE_FACING_MESH);
                }
                glare->frame = system_state.frame_count - 1;
                glare->skip = 0;
                glare->unit = 0;
                result = glare;
                break;
            }
        }
    }
    return result;
}

int node_aim_glare_free(ModelNode *node)
{
    int result = 0;
    for (unsigned int i = 0; i < NODE_AIM_GLARES; i++) {
        NodeAimGlare *glare = &node_aim_glares[i];
        if (node == glare->holder) {
            // @hack spelling: a local list, as in node_aim_pair_free
            ModelNodeList *list = glare->holder->list;
            node_remove(list, glare->turning);
            node_remove(list, glare->tilting);
            node_remove(list, glare->facing);
            node_remove(list, glare->unqueued);
            node_remove(list, glare->flare);
            glare->turning = 0;
            glare->tilting = 0;
            glare->facing = 0;
            glare->unqueued = 0;
            glare->holder = 0;
            glare->unit = 0;
            glare->skip = 0;
            result = 1;
            break;
        }
    }
    return result;
}

// the glare keeps tracking the player during cutscenes. unit_glare_aim_at finds
// the glare by the unit saved here
int node_aim_glare_turn(Unit *unit, ModelNode *node)
{
    NodeAimGlare *glare = node_aim_glare_find_or_take(node);
    if (!glare) {
        return 0;
    }
    if (system_state.frame_count == glare->frame) {
        return 0;
    }
    if (world_paused) {
        return 0;
    }
    glare->unit = unit;
    if (!glare->skip) {
        matrix_stack_push();
        bool straight_ahead = false;
        matrix_load_at(unit->matrices, unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        matrix_translate_xyz(AIM_GLARE_TURNING_PLACE);
        __declspec(align(16)) Matrix pivot;
        matrix_current_get(&pivot);
        matrix_load_inverse(&pivot);
        // @hack redundant: a copy of the inverse that nothing reads
        __declspec(align(16)) Matrix copy;
        matrix_current_get(&copy);
        Vector player; // in the pivot's space
        matrix_current_transform_point(&player.x, units[0].position);
        float turn = atan2f(player.x, player.z);
        if (float_abs(turn) > AIM_TURN_BEHIND) {
            turn = 0.0F;
            straight_ahead = true;
        } else if (turn > AIM_TURN_LIMIT) {
            turn = AIM_TURN_LIMIT;
        } else if (-AIM_TURN_LIMIT > turn) {
            turn = -AIM_TURN_LIMIT;
        }
        float step = turn - glare->turn;
        step = step_held(step, AIM_GLARE_RATE);
        glare->turn += step;
        float tilt =
            atan2f(-player.y, sqrtf(player.x * player.x + player.z * player.z));
        if (straight_ahead) {
            tilt = 0.0F;
        } else if (tilt > AIM_GLARE_TILT_DOWN_LIMIT) {
            tilt = AIM_GLARE_TILT_DOWN_LIMIT;
        } else if (-AIM_TILT_UP_LIMIT > tilt) {
            tilt = -AIM_TILT_UP_LIMIT;
        }
        step = tilt - glare->tilt;
        step = step_held(step, AIM_GLARE_RATE);
        glare->tilt += step;
        matrix_pop(1);
    } else {
        glare->skip = 0;
    }
    glare->frame = system_state.frame_count;
    return 1;
}

int node_aim_glare_queue(Unit *unit, ModelNode *node)
{
    NodeAimGlare *glare = node_aim_glare_find_or_take(node);
    if (!glare) {
        return 0;
    }
    matrix_stack_push();
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_translate_xyz(AIM_GLARE_TURNING_PLACE);
    matrix_rotate_y_radians(glare->turn);
    __declspec(align(16)) Matrix placed;
    matrix_current_get(&placed);
    glare->turning->states = 0;
    glare->turning->matrix = matrix_pool_add(&placed);
    glare->turning->alpha = node->alpha;
    node_lighting_copy(&glare->turning->lighting, &node->lighting);
    node_mesh_queue(unit->model, glare->turning, DRAW_GROUP_FRAME);
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_translate_xyz(AIM_GLARE_TILTING_PLACE);
    matrix_rotate_y_radians(glare->turn);
    matrix_rotate_x_radians(glare->tilt);
    // @hack redundant: matrix_current_get copies the same matrix into placed
    // and tilting
    matrix_current_get(&placed);
    __declspec(align(16)) Matrix tilting;
    matrix_current_get(&tilting);
    glare->tilting->states = 0;
    glare->tilting->matrix = matrix_pool_add(&placed);
    glare->tilting->alpha = node->alpha;
    node_lighting_copy(&glare->tilting->lighting, &node->lighting);
    node_mesh_queue(unit->model, glare->tilting, DRAW_GROUP_FRAME);
    // @hack spelling: keep offset, eye and toward in their own scope
    {
        Vector offset;
        Vector eye;
        Vector toward;
        // the camera in the tilting node's space
        matrix_load_inverse(&tilting);
        matrix_current_transform_point(&eye.x, &camera.position.x);
        vector_normalize(&toward, &eye);
        // @hack redundant: both facing thresholds already require positive z
        if (toward.z > 0.0F) {
            float facing = (toward.z - AIM_FACING_COS) * AIM_FACING_SCALE;
            if (facing > 0.0F) {
                // @hack redundant: the position is already in tilting.m[12..14]
                matrix_load(&tilting);
                Vector position;
                floats3_copy(&position.x, &matrix_current.m[12]);
                vector_subtract(&offset, &camera.position, &position);
                vector_set_length(&offset, &offset, AIM_FACING_DISTANCE);
                matrix_load_base();
                matrix_translate(&position.x);
                matrix_translate(&offset.x);
                matrix_rotate_y(camera.angle_y);
                matrix_rotate_x(-camera.angle_x);
                matrix_current_get(&placed);
                glare->facing->states = 0;
                glare->facing->matrix = matrix_pool_add(&placed);
                glare->facing->alpha = node->alpha * facing * AIM_GLARE_ALPHA;
                node_lighting_copy(&glare->facing->lighting, &node->lighting);
                node_mesh_queue(unit->model, glare->facing, DRAW_GROUP_FRAME);
            }
            // size uses the raw strength. only alpha gets clamped
            if (facing > AIM_FLARE_FACING) {
                float distance = vector_length(&eye);
                if (distance < AIM_FLARE_REACH) {
                    float distance_factor =
                        1.0F - distance * (1.0F / AIM_FLARE_REACH);
                    float angle_factor = (facing - AIM_FLARE_FACING_ZERO) *
                                         AIM_FLARE_FACING_SCALE;
                    float strength =
                        distance_factor * angle_factor * AIM_FLARE_GAIN;
                    float size = strength;
                    if (strength > AIM_FLARE_ALPHA_MOST) {
                        strength = AIM_FLARE_ALPHA_MOST;
                    } else if (strength < 0.0F) {
                        strength = 0.0F;
                    }
                    // @hack redundant: reload the same translation for the
                    // flare
                    matrix_load(&tilting);
                    floats3_copy(&offset.x, &matrix_current.m[12]);
                    vector_subtract(&offset, &offset, &camera.position);
                    vector_scale(&offset, &offset, AIM_FLARE_DEPTH / eye.z);
                    matrix_load_base();
                    matrix_translate(&camera.position.x);
                    matrix_translate(&offset.x);
                    matrix_rotate_y(camera.angle_y);
                    matrix_rotate_x(-camera.angle_x);
                    float scale = size * AIM_FLARE_SIZE;
                    matrix_scale(scale, scale, scale);
                    matrix_current_get(&placed);
                    glare->flare->states = 0;
                    glare->flare->matrix = matrix_pool_add(&placed);
                    glare->flare->alpha =
                        node->alpha * strength * AIM_GLARE_ALPHA;
                    node_lighting_copy(&glare->flare->lighting,
                                       &node->lighting);
                    node_mesh_queue(unit->model, glare->flare,
                                    DRAW_GROUP_FRAME);
                }
            }
        }
    }
    matrix_pop(1);
    return 1;
}

int unit_glare_aim_at(Unit *unit, const float *point)
{
    if (unit->family != UNIT_CHARACTER) {
        return 0;
    }
    if (unit->kind != CHAR_HELI) {
        return 0;
    }
    for (unsigned int i = 0; i < NODE_AIM_GLARES; i++) {
        NodeAimGlare *glare = &node_aim_glares[i];
        if (unit == glare->unit) {
            matrix_stack_push();
            matrix_load_at(unit->matrices, unit->position);
            matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                           &matrix_current);
            matrix_translate_xyz(AIM_GLARE_TURNING_PLACE);
            __declspec(align(16)) Matrix pivot;
            matrix_current_get(&pivot);
            matrix_load_inverse(&pivot);
            // @hack redundant: a copy of the inverse that nothing reads
            __declspec(align(16)) Matrix copy;
            matrix_current_get(&copy);
            Vector target;
            matrix_current_transform_point(&target.x, point);
            float turn = atan2(target.x, target.z);
            if (float_abs(turn) > AIM_TURN_BEHIND) {
                turn = 0.0F;
            } else if (turn > AIM_TURN_LIMIT) {
                turn = AIM_TURN_LIMIT;
            } else if (-AIM_TURN_LIMIT > turn) {
                turn = -AIM_TURN_LIMIT;
            }
            glare->turn = turn;
            float tilt = atan2(-target.y, length_xz(target.x, target.z));
            if (tilt > AIM_GLARE_TILT_DOWN_LIMIT) {
                tilt = AIM_GLARE_TILT_DOWN_LIMIT;
            } else if (-AIM_TILT_UP_LIMIT > tilt) {
                tilt = -AIM_TILT_UP_LIMIT;
            }
            glare->tilt = tilt;
            matrix_pop(1);
            return 1;
        }
    }
    return 0;
}

NodePitch *node_pitch_slow_find_or_take(ModelNode *node)
{
    NodePitch *result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_SLOW; i++) {
        NodePitch *pitch = &node_pitches_slow[i];
        if (node == pitch->holder) {
            result = pitch;
            break;
        }
    }
    if (!result) {
        for (unsigned int i = 0; i < NODE_PITCHES_SLOW; i++) {
            NodePitch *pitch = &node_pitches_slow[i];
            if (!pitch->holder) {
                pitch->holder = node;
                pitch->pitch = 0.0F;
                pitch->frame = system_state.frame_count - 1;
                result = pitch;
                break;
            }
        }
    }
    return result;
}

int node_pitch_slow_free(ModelNode *node)
{
    int result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_SLOW; i++) {
        NodePitch *pitch = &node_pitches_slow[i];
        if (node == pitch->holder) {
            pitch->holder = 0;
            result = 1;
            break;
        }
    }
    return result;
}

// pausing holds the angle but still applies it to the current matrix

int node_pitch_slow_step(ModelNode *node, Unit *unit)
{
    NodePitch *pitch = node_pitch_slow_find_or_take(node);
    if (!pitch) {
        return 0;
    }
    // transform the aim point from the player's part 0 into node space
    matrix_stack_push();
    Vector point = {0.0F, PITCH_TARGET_HEIGHT, 0.0F, 0.0F};
    matrix_load_at(units[0].matrices, units[0].position);
    matrix_product(&matrix_current, &units[0].matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    matrix_stack_push();
    matrix_load_inverse(&matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    float target = 0.0F;
    if (point.z > 0.0F) {
        target = atan2(-point.y, point.z);
        if (target > PITCH_SLOW_DOWN_LIMIT) {
            target = PITCH_SLOW_DOWN_LIMIT;
        } else if (-PITCH_SLOW_UP_LIMIT > target) {
            target = -PITCH_SLOW_UP_LIMIT;
        }
    }
    if (!world_paused) {
        if (unit->move_subclass == PITCH_SLOW_MOVE_SUBCLASS) {
            float step = target - pitch->pitch;
            if (float_abs(step) > PITCH_SLOW_SLACK) {
                if (step > PITCH_SLOW_RATE) {
                    step = PITCH_SLOW_RATE;
                } else if (-PITCH_SLOW_RATE > step) {
                    step = -PITCH_SLOW_RATE;
                }
                pitch->pitch += step;
            }
        } else {
            float step = -pitch->pitch;
            if (step > PITCH_SLOW_RATE) {
                step = PITCH_SLOW_RATE;
            } else if (-PITCH_SLOW_RATE > step) {
                step = -PITCH_SLOW_RATE;
            }
            pitch->pitch += step;
        }
    }
    matrix_rotate_x_radians(pitch->pitch);
    pitch->frame = system_state.frame_count;
    return 1;
}

NodePitch *node_pitch_high_find_or_take(ModelNode *node)
{
    NodePitch *result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_HIGH; i++) {
        NodePitch *pitch = &node_pitches_high[i];
        if (node == pitch->holder) {
            result = pitch;
            break;
        }
    }
    if (!result) {
        for (unsigned int i = 0; i < NODE_PITCHES_HIGH; i++) {
            NodePitch *pitch = &node_pitches_high[i];
            if (!pitch->holder) {
                pitch->holder = node;
                pitch->pitch = 0.0F;
                pitch->frame = system_state.frame_count - 1;
                result = pitch;
                break;
            }
        }
    }
    return result;
}

int node_pitch_high_free(ModelNode *node)
{
    int result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_HIGH; i++) {
        NodePitch *pitch = &node_pitches_high[i];
        if (node == pitch->holder) {
            pitch->holder = 0;
            result = 1;
            break;
        }
    }
    return result;
}

int node_pitch_high_step(ModelNode *node)
{
    NodePitch *pitch = node_pitch_high_find_or_take(node);
    if (!pitch) {
        return 0;
    }
    matrix_stack_push();
    Vector point = {0.0F, PITCH_TARGET_HEIGHT, 0.0F, 0.0F};
    matrix_load_at(units[0].matrices, units[0].position);
    matrix_product(&matrix_current, &units[0].matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    matrix_stack_push();
    matrix_load_inverse(&matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    float target = 0.0F;
    if (point.z > 0.0F) {
        target = atan2(-point.y, point.z);
        if (target > PITCH_HIGH_DOWN_LIMIT) {
            target = PITCH_HIGH_DOWN_LIMIT;
        } else if (-PITCH_HIGH_UP_LIMIT > target) {
            target = -PITCH_HIGH_UP_LIMIT;
        }
    }
    if (!world_paused) {
        float step = target - pitch->pitch;
        step = step_held(step, PITCH_RATE);
        pitch->pitch += step;
    }
    matrix_rotate_x_radians(pitch->pitch);
    pitch->frame = system_state.frame_count;
    return 1;
}

NodePitch *node_pitch_low_find_or_take(ModelNode *node)
{
    NodePitch *result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_LOW; i++) {
        NodePitch *pitch = &node_pitches_low[i];
        if (node == pitch->holder) {
            result = pitch;
            break;
        }
    }
    if (!result) {
        for (unsigned int i = 0; i < NODE_PITCHES_LOW; i++) {
            NodePitch *pitch = &node_pitches_low[i];
            if (!pitch->holder) {
                pitch->holder = node;
                pitch->pitch = 0.0F;
                pitch->frame = system_state.frame_count - 1;
                result = pitch;
                break;
            }
        }
    }
    return result;
}

int node_pitch_low_free(ModelNode *node)
{
    int result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_LOW; i++) {
        NodePitch *pitch = &node_pitches_low[i];
        if (node == pitch->holder) {
            pitch->holder = 0;
            result = 1;
            break;
        }
    }
    return result;
}

int node_pitch_low_step(ModelNode *node)
{
    NodePitch *pitch = node_pitch_low_find_or_take(node);
    if (!pitch) {
        return 0;
    }
    matrix_stack_push();
    Vector point = {0.0F, PITCH_TARGET_HEIGHT, 0.0F, 0.0F};
    matrix_load_at(units[0].matrices, units[0].position);
    matrix_product(&matrix_current, &units[0].matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    matrix_stack_push();
    matrix_load_inverse(&matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    float target = 0.0F;
    if (point.z > 0.0F) {
        target = atan2(-point.y, point.z);
        if (target > PITCH_LOW_DOWN_LIMIT) {
            target = PITCH_LOW_DOWN_LIMIT;
        } else if (-PITCH_LOW_UP_LIMIT > target) {
            target = -PITCH_LOW_UP_LIMIT;
        }
    }
    if (!world_paused) {
        float step = target - pitch->pitch;
        step = step_held(step, PITCH_RATE);
        pitch->pitch += step;
    }
    matrix_rotate_x_radians(pitch->pitch);
    pitch->frame = system_state.frame_count;
    return 1;
}

NodePitch *node_pitch_low_held_find_or_take(ModelNode *node)
{
    NodePitch *result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_LOW_HELD; i++) {
        NodePitch *pitch = &node_pitches_low_held[i];
        if (node == pitch->holder) {
            result = pitch;
            break;
        }
    }
    if (!result) {
        for (unsigned int i = 0; i < NODE_PITCHES_LOW_HELD; i++) {
            NodePitch *pitch = &node_pitches_low_held[i];
            if (!pitch->holder) {
                pitch->holder = node;
                pitch->pitch = 0.0F;
                pitch->frame = system_state.frame_count - 1;
                result = pitch;
                break;
            }
        }
    }
    return result;
}

int node_pitch_low_held_free(ModelNode *node)
{
    int result = 0;
    for (unsigned int i = 0; i < NODE_PITCHES_LOW_HELD; i++) {
        NodePitch *pitch = &node_pitches_low_held[i];
        if (node == pitch->holder) {
            pitch->holder = 0;
            result = 1;
            break;
        }
    }
    return result;
}

int node_pitch_low_held_step(ModelNode *node, Unit *unit)
{
    NodePitch *pitch = node_pitch_low_held_find_or_take(node);
    if (!pitch) {
        return 0;
    }
    matrix_stack_push();
    Vector point = {0.0F, PITCH_TARGET_HEIGHT, 0.0F, 0.0F};
    matrix_load_at(units[0].matrices, units[0].position);
    matrix_product(&matrix_current, &units[0].matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    matrix_stack_push();
    matrix_load_inverse(&matrix_current);
    matrix_current_transform_point_in_place(&point.x);
    matrix_pop(1);
    float target = 0.0F;
    if (point.z > 0.0F && unit->carrier != UNIT_NONE) {
        target = atan2(-point.y, point.z);
        if (target > PITCH_LOW_DOWN_LIMIT) {
            target = PITCH_LOW_DOWN_LIMIT;
        } else if (-PITCH_LOW_UP_LIMIT > target) {
            target = -PITCH_LOW_UP_LIMIT;
        }
    }
    if (!world_paused) {
        float step = target - pitch->pitch;
        step = step_held(step, PITCH_RATE);
        pitch->pitch += step;
    }
    matrix_rotate_x_radians(pitch->pitch);
    pitch->frame = system_state.frame_count;
    return 1;
}
