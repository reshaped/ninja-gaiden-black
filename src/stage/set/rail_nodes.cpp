// glares, crossfades and mounted nodes for the rail stages, and STG_RM_RAL01's
// particle lists

#include <math.h>
#include "camera/view.h"
#include "game/play.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/billboard.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/rail.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// keeping alpha below 1 puts these nodes in depth order in DRAW_FAR_FIRST
#define ALPHA_MOST 0.995F

#define GLARES 11

// a streak along a beam and a flare at its source, both facing the camera
struct StreakGlare {
    Vector position; // in the space of the stage's MapFrame
    // the beam's direction, in the same space. w is the flare's scale, and a
    // scale of 0 stands for 3
    Vector beam;
    unsigned short stage_id;
    short streak_mesh; // of the stage's model, or negative for none
    short flare_mesh;
    char pad_26[2];
    ModelNode *streak;
    ModelNode *flare;
};

// a node of STG_RAIL_11's model drawn on the SOBJ_RA_SHSW
struct MountedNode {
    float offset[3]; // in the SOBJ_RA_SHSW's own space
    float pad_c;
    float alpha; // from 0 to ALPHA_MOST
    ModelNode *node;
    short mesh; // nothing reads it
    char pad_1a[6];
};
struct MountedNodePair {
    MountedNode first;
    MountedNode second;
};

// how many SOBJ_RA_SHSW carry a pair, from the first in play
#define MOUNT_PAIRS 1

// the crossfading pairs, one for each stage that has one
#define RAIL_12_PAIR 0
#define RAIL_13_PAIR 1
#define CROSSFADE_PAIRS 2
// a pair's nodes. the second fades in as the first fades out
#define FIRST_NODE 0
#define SECOND_NODE 1

int rail_glares_end(Stage *stage, StageMessage *message);
int rail_crossfades_end(Stage *stage, StageMessage *message);

StreakGlare rail_glares[GLARES] = {
#include "stage/set/rail_nodes/rail_glares.inc"
};

Vector unread_43e060[9] = {
#include "stage/set/rail_nodes/unread_43e060.inc"
};

// the SOBJ_RA_TTDR's move at each pair's last draw
unsigned short rail_crossfade_moves[CROSSFADE_PAIRS];

ModelNode *rail_crossfade_nodes[CROSSFADE_PAIRS][2];

MountedNodePair rail_mounts[MOUNT_PAIRS];

// the frames left of each pair's fade, from CROSSFADE_FRAMES down
unsigned int rail_crossfade_frames[CROSSFADE_PAIRS];

ParticleList *rm_rail_01_bursts = 0;

ParticleList *rm_rail_01_stream = 0;

int rail_end(Stage *stage, StageMessage *message)
{
    rail_glares_end(stage, message);
    rail_crossfades_end(stage, message);
    if (message->id == STG_RAIL_11) {
        model_node_remove(stage->model, rail_mounts[0].first.node);
        model_node_remove(stage->model, rail_mounts[0].second.node);
    }
    if (message->id == STG_RAIL_13) {
        rail_13_lists_end();
    }
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_FOCUS);
    stage_shadow_rules_set(stage, 0, SHADOW_BUFFER_CASTER);
    if (message->id == STG_RAIL_99) {
        stage_signal_clear(STG_RAIL_99, RAIL_99_RECEIVERS_HELD_SIGNAL);
    }
    return 0;
}

// behind the depth of 5 that particle_list_take gives a list
#define BURSTS_DEPTH 10.0F

int rm_rail_01_start(Stage *stage)
{
    ParticleList *list = particle_list_take(stage->model, PARTICLE_DRAW_QUEUED,
                                            rm_rail_01_particle_step, 0);
    rm_rail_01_bursts = list;
    if (list) {
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->key.depth = BURSTS_DEPTH;
    }
    list = particle_list_take(stage->model, PARTICLE_DRAW_ANIMATED,
                              rm_rail_01_drift_step, 0);
    rm_rail_01_stream = list;
    if (list) {
        list->wind = 0.0F;
        list->meshes_end = PARTICLE_MESHES_REMOVE;
        list->last_index_limit *= 2;
    }
    rm_rail_01_nodes_start(stage);
    return 0;
}

int rm_rail_01_step(Stage *stage)
{
    rm_rail_01_bursts_emit(stage);
    rm_rail_01_stream_emit(stage);
    rm_rail_01_nodes_step();
    return 0;
}

int rm_rail_01_draw(Stage *stage)
{
    rm_rail_01_nodes_draw(stage);
    return 0;
}

int rm_rail_01_end(Stage *stage)
{
    if (rm_rail_01_bursts) {
        particle_list_free(rm_rail_01_bursts);
        rm_rail_01_bursts = 0;
    }
    if (rm_rail_01_stream) {
        particle_list_free(rm_rail_01_stream);
        rm_rail_01_stream = 0;
    }
    rm_rail_01_nodes_end(stage);
    return 0;
}

#define SPHERE_SCALE 4.0F

int rail_glares_start(Stage *stage, StageMessage *message)
{
    StreakGlare *glare = rail_glares;
    for (int i = 0; i < GLARES; i++, glare++) {
        if (glare->stage_id != message->id) {
            continue;
        }
        if (glare->streak_mesh >= 0) {
            glare->streak = model_node_add(stage->model, glare->streak_mesh);
        } else {
            glare->streak = 0;
        }
        if (glare->flare_mesh >= 0) {
            glare->flare = model_node_add(stage->model, glare->flare_mesh);
        } else {
            glare->flare = 0;
        }
    }
    if (message->id == STG_RAIL_99) {
        const unsigned short meshes[] = {5, 6, 1, 2, 3};
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            Mesh *mesh = model_file_mesh(stage->model->file, meshes[i]);
            Vector *sphere = &mesh->sphere;
            sphere->w *= SPHERE_SCALE;
            int count = mesh->part_count;
            for (int j = 0; j != count; j++) {
                mesh->parts[j].sphere.w *= SPHERE_SCALE;
            }
        }
    }
    return 0;
}

int rail_glares_end(Stage *stage, StageMessage *message)
{
    StreakGlare *glare = rail_glares;
    for (int i = 0; i < GLARES; i++, glare++) {
        if (glare->stage_id != message->id) {
            continue;
        }
        if (glare->streak) {
            model_node_remove(stage->model, glare->streak);
            glare->streak = 0;
        }
        if (glare->flare) {
            model_node_remove(stage->model, glare->flare);
            glare->flare = 0;
        }
    }
    if (message->id == STG_RAIL_99) {
        stage_signal_clear(STG_RAIL_99, RAIL_99_GLARES_HELD_SIGNAL);
    }
    return 0;
}

// measure camera distance from a point one unit along the beam. fade in from
// zero at GLARE_GONE to full visibility at GLARE_SHOWN
#define GLARE_GONE 2.0F
#define GLARE_SHOWN 4.0F
// how fast a streak's alpha rises as its beam turns across the line of sight
#define STREAK_GAIN 4.0F

#define STREAK_WIDTH 2.0F
#define STREAK_LENGTH 2.0F

// how far toward the camera the flare is drawn from the glare's position
#define FLARE_NEARER 1.0F

// the streak is brightest seen across its beam. the flare is brightest seen
// from down the beam
int rail_glares_draw(Stage *stage, StageMessage *message)
{
    if (scene_current == SCENE_NONE) {
        if (stage_signal_find(STG_RAIL_99, RAIL_99_GLARES_HELD_SIGNAL)) {
            return 1;
        }
    } else {
        stage_signal_clear(STG_RAIL_99, RAIL_99_GLARES_HELD_SIGNAL);
    }
    matrix_stack_push();
    StreakGlare *glare = rail_glares;
    for (int i = GLARES; i != 0; i--, glare++) {
        if (glare->stage_id != message->id) {
            continue;
        }
        matrix_load(&map_frames[stage->map_frame].to_world);
        // @hack spelling: source takes a copy of the position, which the
        // transform could read directly
        //
        // @hack spelling: the code copies beam.w after the turn. a single copy
        // of beam covers it
        Vector source;
        Vector beam;
        vector_copy3(&source, &glare->position);
        vector_copy3(&beam, &glare->beam);
        matrix_current_transform_point(&source.x, &source.x);
        matrix_current_transform_direction(&beam.x, &beam.x);
        beam.w = glare->beam.w;
        Vector point;
        vector_normalize(&point, &beam);
        vector_add(&point, &point, &source);
        float distance =
            sqrtf(vector_distance_squared_inline(&point, &camera.position));
        float fade;
        if (distance < GLARE_GONE) {
            fade = 0.0F;
        } else if (distance < GLARE_SHOWN) {
            fade = (distance - GLARE_GONE) / (GLARE_SHOWN - GLARE_GONE);
        } else {
            fade = 1.0F;
        }
        // @hack redundant: the ramp already keeps fade from 0 to 1
        if (fade > 1.0F) {
            fade = 1.0F;
        } else if (fade < 0.0F) {
            fade = 0.0F;
        }
        Vector to_eye;
        vector_subtract(&to_eye, &camera.position, &source);
        vector_normalize(&to_eye, &to_eye);
        // @hack redundant: the code normalizes the beam again. the direction
        // used for point already has that result
        Vector direction;
        vector_copy3(&direction, &beam);
        vector_normalize(&direction, &direction);
        __declspec(align(16)) Matrix place;
        if (glare->streak) {
            float facing = vector_dot_inline(&to_eye, &direction);
            float across = (1.0F - float_abs(facing)) * STREAK_GAIN;
            if (across > ALPHA_MOST) {
                across = ALPHA_MOST;
            } else if (across < 0.0F) {
                across = 0.0F;
            }
            matrix_axis_billboard(&place, &source.x, &beam, STREAK_WIDTH,
                                  STREAK_LENGTH);
            ModelNode *streak = glare->streak;
            // @bug memory: a full matrix_pool leaves either node a null matrix.
            // model_node_light and node_mesh_queue read through it
            streak->matrix = matrix_pool_add(&place);
            streak->alpha = across * fade;
            if (streak->alpha > 0.0F) {
                if (!world_paused) {
                    model_node_light(stage->model, streak);
                }
                node_mesh_queue(stage->model, streak, DRAW_GROUP_FRAME);
            }
        }
        matrix_billboard(&place, &source, beam.w, FLARE_NEARER);
        // @hack redundant: the streak and flare compute the same dot product
        float facing = vector_dot_inline(&to_eye, &direction);
        if (facing > 1.0F) {
            facing = 1.0F;
        } else if (facing < 0.0F) {
            facing = 0.0F;
        }
        facing *= facing;
        // @bug memory: a negative mesh or a full node pool leaves the flare
        // null. both stores then write through null
        ModelNode *flare = glare->flare;
        flare->matrix = matrix_pool_add(&place);
        flare->alpha = facing * fade;
        if (flare->alpha > 0.0F) {
            if (!world_paused) {
                model_node_light(stage->model, flare);
            }
            node_mesh_queue(stage->model, flare, DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
    return 0;
}

// the Unit.number of the SOBJ_RA_TTDR whose move the crossfades follow
#define FOLLOWED_NUMBER 3
// the first node shows in these two moves, and the second in any other. a
// change from FADE_FROM_MOVE to one that shows the second crossfades them. each
// pair starts with KEEP_MOVE as the move last seen, so that its first draw
// starts no fade
#define KEEP_MOVE 5
#define FADE_FROM_MOVE 7
#define CROSSFADE_FRAMES 15
// the alpha a frame of the fade adds, near 1 / CROSSFADE_FRAMES
#define CROSSFADE_STEP 0.0666F
// as with ALPHA_MOST, stay below 1 to sort by depth
#define CROSSFADE_SHOWN 0.999F

int rail_crossfades_start(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_RAIL_12:
        // @bug memory: if model_node_add fails for either node, the draw writes
        // through null. node_remove reads through it at the end
        rail_crossfade_nodes[RAIL_12_PAIR][FIRST_NODE] =
            model_node_add(stage->model, 7);
        rail_crossfade_nodes[RAIL_12_PAIR][SECOND_NODE] =
            model_node_add(stage->model, 5);
        rail_crossfade_moves[RAIL_12_PAIR] = KEEP_MOVE;
        rail_crossfade_frames[RAIL_12_PAIR] = 0;
        return 0;
    case STG_RAIL_13:
        rail_crossfade_nodes[RAIL_13_PAIR][FIRST_NODE] =
            model_node_add(stage->model, 0x4e);
        rail_crossfade_nodes[RAIL_13_PAIR][SECOND_NODE] =
            model_node_add(stage->model, 0x4d);
        rail_crossfade_moves[RAIL_13_PAIR] = KEEP_MOVE;
        rail_crossfade_frames[RAIL_13_PAIR] = 0;
        return 0;
    }
    return 1;
}

int rail_crossfades_end(Stage *stage, StageMessage *message)
{
    switch (message->id) {
    case STG_RAIL_12:
        model_node_remove(stage->model,
                          rail_crossfade_nodes[RAIL_12_PAIR][FIRST_NODE]);
        rail_crossfade_nodes[RAIL_12_PAIR][FIRST_NODE] = 0;
        model_node_remove(stage->model,
                          rail_crossfade_nodes[RAIL_12_PAIR][SECOND_NODE]);
        rail_crossfade_nodes[RAIL_12_PAIR][SECOND_NODE] = 0;
        return 0;
    case STG_RAIL_13:
        model_node_remove(stage->model,
                          rail_crossfade_nodes[RAIL_13_PAIR][FIRST_NODE]);
        rail_crossfade_nodes[RAIL_13_PAIR][FIRST_NODE] = 0;
        model_node_remove(stage->model,
                          rail_crossfade_nodes[RAIL_13_PAIR][SECOND_NODE]);
        rail_crossfade_nodes[RAIL_13_PAIR][SECOND_NODE] = 0;
        return 0;
    }
    return 1;
}

// matrix_pool_add with the caller's copy of matrix_pool_count. on success both
// counts advance. a full pool returns null
static inline Matrix *crossfade_matrix_add(const Matrix *placed,
                                           unsigned int &count)
{
    if (count >= MATRIX_POOL) {
        return 0;
    }
    matrix_pool[count] = *placed;
    Matrix *slot = &matrix_pool[count++];
    matrix_pool_count = count;
    return slot;
}

// where each pair stands in the stage's MapFrame, turned about y in radians
#define RAIL_12_PAIR_X -21.645F
#define RAIL_12_PAIR_Z 12.0528F
#define RAIL_12_PAIR_TURN 2.0255942F
#define RAIL_12_FIRST_Y 1.6122F
#define RAIL_12_SECOND_Y 1.1622F
#define RAIL_13_PAIR_X -22.3535F
#define RAIL_13_PAIR_Z 12.416F
#define RAIL_13_PAIR_TURN -1.1180004F
#define RAIL_13_FIRST_Y 1.6213F
#define RAIL_13_SECOND_Y 1.1852F

// @hack spelling: one draw per stage, where both could share a body
int rail_crossfades_draw(Stage *stage, StageMessage *message)
{
    ModelNode *node;
    int in_other_move = 0;
    switch (message->id) {
    case STG_RAIL_12: {
        Unit *unit = units;
        for (unsigned int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_RA_TTDR &&
                unit->number == FOLLOWED_NUMBER) {
                unsigned short move = unit->move;
                if (move != KEEP_MOVE && move != FADE_FROM_MOVE) {
                    in_other_move = 1;
                    if (rail_crossfade_moves[RAIL_12_PAIR] == FADE_FROM_MOVE) {
                        rail_crossfade_frames[RAIL_12_PAIR] = CROSSFADE_FRAMES;
                    }
                }
                rail_crossfade_moves[RAIL_12_PAIR] = move;
                break;
            }
        }
        // @hack spelling: both arms copy matrix_pool_count into count. the copy
        // could move above the test
        unsigned int count;
        matrix_push(&map_frames[stage->map_frame].to_world);
        bool show_first =
            rail_crossfade_frames[RAIL_12_PAIR] > 0 || !in_other_move;
        if (show_first) {
            __declspec(align(16)) Matrix placed;
            matrix_translate_xyz(RAIL_12_PAIR_X, RAIL_12_FIRST_Y,
                                 RAIL_12_PAIR_Z);
            matrix_rotate_y_radians(RAIL_12_PAIR_TURN);
            matrix_current_get(&placed);
            node = rail_crossfade_nodes[RAIL_12_PAIR][FIRST_NODE];
            node->states = 0;
            count = matrix_pool_count;
            // @bug memory: a full matrix_pool can leave any of the four nodes
            // with a null matrix. model_node_light and node_mesh_queue
            // dereference the matrix
            node->matrix = crossfade_matrix_add(&placed, count);
            if (!rail_crossfade_frames[RAIL_12_PAIR]) {
                node->alpha = CROSSFADE_SHOWN;
            } else {
                node->alpha =
                    rail_crossfade_frames[RAIL_12_PAIR] * CROSSFADE_STEP;
            }
            if (!world_paused) {
                model_node_light(stage->model, node);
            }
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        } else {
            count = matrix_pool_count;
        }
        if (rail_crossfade_frames[RAIL_12_PAIR] > 0 || in_other_move == 1) {
            __declspec(align(16)) Matrix placed;
            // @bug logic: during a fade, the second node inherits the first
            // node's translation and turn. it jumps back when the fade ends.
            // both stages do this
            matrix_translate_xyz(RAIL_12_PAIR_X, RAIL_12_SECOND_Y,
                                 RAIL_12_PAIR_Z);
            matrix_rotate_y_radians(RAIL_12_PAIR_TURN);
            matrix_current_get(&placed);
            node = rail_crossfade_nodes[RAIL_12_PAIR][SECOND_NODE];
            node->states = 0;
            node->matrix = crossfade_matrix_add(&placed, count);
            if (!rail_crossfade_frames[RAIL_12_PAIR]) {
                node->alpha = CROSSFADE_SHOWN;
            } else {
                node->alpha =
                    (CROSSFADE_FRAMES - rail_crossfade_frames[RAIL_12_PAIR]) *
                    CROSSFADE_STEP;
            }
            if (!world_paused) {
                model_node_light(stage->model, node);
            }
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
        matrix_stack_pop();
        if (rail_crossfade_frames[RAIL_12_PAIR] > 0) {
            rail_crossfade_frames[RAIL_12_PAIR]--;
        }
        return 0;
    }
    case STG_RAIL_13: {
        Unit *unit = units;
        for (unsigned int i = 0; i < UNITS; i++, unit++) {
            if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_RA_TTDR &&
                unit->number == FOLLOWED_NUMBER) {
                unsigned short move = unit->move;
                if (move != KEEP_MOVE && move != FADE_FROM_MOVE) {
                    in_other_move = 1;
                    if (rail_crossfade_moves[RAIL_13_PAIR] == FADE_FROM_MOVE) {
                        rail_crossfade_frames[RAIL_13_PAIR] = CROSSFADE_FRAMES;
                    }
                }
                rail_crossfade_moves[RAIL_13_PAIR] = move;
                break;
            }
        }
        unsigned int count;
        matrix_push(&map_frames[stage->map_frame].to_world);
        bool show_first =
            rail_crossfade_frames[RAIL_13_PAIR] > 0 || !in_other_move;
        if (show_first) {
            __declspec(align(16)) Matrix placed;
            matrix_translate_xyz(RAIL_13_PAIR_X, RAIL_13_FIRST_Y,
                                 RAIL_13_PAIR_Z);
            matrix_rotate_y_radians(RAIL_13_PAIR_TURN);
            matrix_current_get(&placed);
            node = rail_crossfade_nodes[RAIL_13_PAIR][FIRST_NODE];
            node->states = 0;
            count = matrix_pool_count;
            node->matrix = crossfade_matrix_add(&placed, count);
            if (!rail_crossfade_frames[RAIL_13_PAIR]) {
                node->alpha = CROSSFADE_SHOWN;
            } else {
                node->alpha =
                    rail_crossfade_frames[RAIL_13_PAIR] * CROSSFADE_STEP;
            }
            if (!world_paused) {
                model_node_light(stage->model, node);
            }
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        } else {
            count = matrix_pool_count;
        }
        if (rail_crossfade_frames[RAIL_13_PAIR] > 0 || in_other_move == 1) {
            __declspec(align(16)) Matrix placed;
            matrix_translate_xyz(RAIL_13_PAIR_X, RAIL_13_SECOND_Y,
                                 RAIL_13_PAIR_Z);
            matrix_rotate_y_radians(RAIL_13_PAIR_TURN);
            matrix_current_get(&placed);
            node = rail_crossfade_nodes[RAIL_13_PAIR][SECOND_NODE];
            node->states = 0;
            node->matrix = crossfade_matrix_add(&placed, count);
            if (!rail_crossfade_frames[RAIL_13_PAIR]) {
                node->alpha = CROSSFADE_SHOWN;
            } else {
                node->alpha =
                    (CROSSFADE_FRAMES - rail_crossfade_frames[RAIL_13_PAIR]) *
                    CROSSFADE_STEP;
            }
            if (!world_paused) {
                model_node_light(stage->model, node);
            }
            node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        }
        matrix_stack_pop();
        if (rail_crossfade_frames[RAIL_13_PAIR] > 0) {
            rail_crossfade_frames[RAIL_13_PAIR]--;
        }
        return 0;
    }
    }
    return 1;
}

// the SOBJ_RA_SHSW's moves in which each mounted node fades in, as the other
// fades out. in any other move both keep their alpha
#define FIRST_FADE_IN_MOVE 2
#define SECOND_FADE_IN_MOVE 3
#define MOUNT_FADE_IN 0.2F // alpha gained a step
#define MOUNT_FADE_OUT 0.1F // alpha lost a step

int rail_mounts_start(Stage *stage, StageMessage *message)
{
    if (message->id != STG_RAIL_11) {
        return 1;
    }
    rail_mounts[0].first.alpha = ALPHA_MOST;
    rail_mounts[0].first.offset[0] = 0.175F;
    rail_mounts[0].first.offset[1] = 0.2F;
    rail_mounts[0].first.offset[2] = 0.125F;
    rail_mounts[0].first.mesh = 0x12;
    // @bug memory: if model_node_add fails for either node, the draw writes
    // through null. node_remove reads through it at the end
    rail_mounts[0].first.node = model_node_add(stage->model, 0x12);
    rail_mounts[0].second.alpha = 0.0F;
    rail_mounts[0].second.offset[0] = -0.175F;
    rail_mounts[0].second.offset[1] = 0.2F;
    rail_mounts[0].second.offset[2] = 0.125F;
    rail_mounts[0].second.mesh = 0x10;
    rail_mounts[0].second.node = model_node_add(stage->model, 0x10);
    return 0;
}

int rail_mounts_step(StageMessage *message)
{
    if (message->id != STG_RAIL_11) {
        return 1;
    }
    unsigned int pairs = 0;
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family != UNIT_OBJECT || unit->kind != SOBJ_RA_SHSW) {
            continue;
        }
        MountedNodePair *pair = &rail_mounts[pairs];
        if (unit->move == FIRST_FADE_IN_MOVE) {
            pair->first.alpha += MOUNT_FADE_IN;
        } else if (unit->move == SECOND_FADE_IN_MOVE) {
            pair->first.alpha -= MOUNT_FADE_OUT;
        }
        pair->first.alpha =
            pair->first.alpha > ALPHA_MOST ? ALPHA_MOST : pair->first.alpha;
        pair->first.alpha = 0.0F > pair->first.alpha ? 0.0F : pair->first.alpha;
        if (unit->move == SECOND_FADE_IN_MOVE) {
            pair->second.alpha += MOUNT_FADE_IN;
        } else if (unit->move == FIRST_FADE_IN_MOVE) {
            pair->second.alpha -= MOUNT_FADE_OUT;
        }
        pair->second.alpha =
            pair->second.alpha > ALPHA_MOST ? ALPHA_MOST : pair->second.alpha;
        pair->second.alpha =
            0.0F > pair->second.alpha ? 0.0F : pair->second.alpha;
        if (++pairs >= MOUNT_PAIRS) {
            break;
        }
    }
    return 0;
}

// @hack spelling: the second offset is read into z, y and x in place of a
// matrix_translate call
int rail_mounts_draw(Stage *stage, StageMessage *message)
{
    if (message->id != STG_RAIL_11) {
        return 1;
    }
    matrix_stack_push();
    unsigned int pairs = 0;
    Unit *unit = units;
    for (int i = 0; i < UNITS; i++, unit++) {
        if (unit->family != UNIT_OBJECT || unit->kind != SOBJ_RA_SHSW) {
            continue;
        }
        MountedNode *first = &rail_mounts[pairs].first;
        ModelNode *node = first->node;
        matrix_load_at(unit->matrices, unit->position);
        matrix_translate(first->offset);
        __declspec(align(16)) Matrix place;
        matrix_current_get(&place);
        // @bug memory: a full matrix_pool leaves either node a null matrix.
        // model_node_light and node_mesh_queue read through it
        node->matrix = matrix_pool_add(&place);
        node->alpha = first->alpha;
        node->states = 0;
        if (!world_paused) {
            model_node_light(stage->model, node);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        MountedNode *second = &rail_mounts[pairs].second;
        node = second->node;
        matrix_load_at(unit->matrices, unit->position);
        float z = second->offset[2];
        float y = second->offset[1];
        float x = second->offset[0];
        matrix_translate_xyz(x, y, z);
        matrix_current_get(&place);
        node->matrix = matrix_pool_add(&place);
        node->alpha = second->alpha;
        node->states = 0;
        if (!world_paused) {
            model_node_light(stage->model, node);
        }
        node_mesh_queue(stage->model, node, DRAW_GROUP_FRAME);
        if (++pairs >= MOUNT_PAIRS) {
            break;
        }
    }
    matrix_stack_pop();
    return 0;
}
