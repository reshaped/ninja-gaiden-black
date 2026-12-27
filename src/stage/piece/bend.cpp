// the pieces that turn about x, and the bends

#include <d3d8.h>
#include <math.h>
#include <stdlib.h>
#include "character/move.h"
#include "effect/request.h"
#include "file/pack.h"
#include "game/play.h"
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
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_vertices.h"
#include "stage/piece.h"
#include "stage/piece/bend.h"
#include "stage/stage.h"
#include "unit/unit.h"

void bend_reset(StagePiece *pieces, int index);
// @hack redundant: stage_index, which bend_state_step, bend_state_run,
// bend_can_catch and bend_carrier_pin take and none reads
void bend_state_step(StagePiece *pieces, int stage_index, int index);
void bend_state_run(StagePiece *pieces, int stage_index, int index);
void bend_caught_effects(void);
void bend_carrier_pin(StagePiece *pieces, int stage_index, int index);
void bend_release(StagePiece *pieces, int index);
void bend_sway_step(StagePiece *pieces, int index);
void bend_vertices(Stage *stage, int index);

#define PIECE_TURN_X_STEP (ANGLE_TURN / 64)

void piece_turn_x_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    matrix_rotate_x_radians_in(&piece->matrix,
                               PIECE_TURN_X_STEP * ANGLE_TO_RADIANS);
    Matrix *slot = &piece_matrices[stage_index * STAGE_PIECES + index];
    matrix_copy(slot, &piece->matrix);
    slot->_41 = piece->position.x;
    slot->_42 = piece->position.y;
    slot->_43 = piece->position.z;
}

void piece_bend_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    bend_reset(pieces, index);
    matrix_push(0);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    piece->kind = PIECE_BEND;
}

void piece_bend_step(StagePiece *pieces, int stage_index, int index)
{
    bend_state_step(pieces, stage_index, index);
    bend_state_run(pieces, stage_index, index);
    bend_vertices((Stage *)pieces, index);
}

void bend_reset(StagePiece *pieces, int index)
{
    StagePiece *piece = &pieces[index];
    Bend *bend = piece->bend;
    bend->offset.x = 0.0F;
    bend->offset.y = 0.0F;
    bend->offset.z = 0.0F;
    bend->offset.w = 0.0F;
    bend->previous.x = 0.0F;
    bend->previous.y = 0.0F;
    bend->previous.z = 0.0F;
    bend->previous.w = 0.0F;
    bend->state = BEND_AT_REST;
    bend->left = 0;
    bend->forward = 0.0F;
    bend->length = 0.0F;
    Matrix *matrix = &bend->matrix;
    matrix_copy_inline(matrix, &matrix_base);
    __declspec(align(16)) Matrix flat;
    matrix_copy_inline(&flat, &matrix_base);
    flat._22 = 0.0F;
    flat._33 = 0.0F;
    matrix_product(matrix, &flat, matrix);
    matrix_rotate_y_angle_in(matrix, -bend->angle_y);
    float radians = ANGLE_RADIANS(-bend->angle_x);
    float c = cosf(radians);
    float s = sinf(radians);
    float x = matrix->_21;
    float y = matrix->_22;
    float z = matrix->_23;
    matrix->_21 = (matrix->_31 * s) + (x * c);
    matrix->_22 = (matrix->_32 * s) + (y * c);
    matrix->_23 = (matrix->_33 * s) + (z * c);
    matrix->_31 = ((-s) * x) + (matrix->_31 * c);
    matrix->_32 = ((-s) * y) + (matrix->_32 * c);
    z = ((-s) * z);
    matrix->_33 = z + matrix->_33 * c;
    matrix_rotate_z_angle_in(matrix, -bend->angle_z);
}

// set *to to the part's mesh centre, through its matrix and the current one
void unit_part_centre(Unit *unit, int part, float *to)
{
    Mesh *mesh = model_file_mesh(unit->model->file, part);
    axis_box_centre(&mesh->box, to);
    matrix_stack_push();
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + part],
                   &matrix_current);
    matrix_transform_point(&matrix_current, to, to);
    matrix_pop(1);
}

#define BEND_CATCH_DISTANCE 1.0F

bool bend_can_catch(StagePiece *pieces, int stage_index, int index)
{
    Bend *bend = pieces[index].bend;
    Vector point;
    point_transform_inline(&point.x, &bend->point.x,
                           &map_frames[map_frame_current].to_world);
    if (units[0].move_class == MOVE_CLASS_HOLD_TARGET) {
        const unsigned char &carrier = units[0].carrier;
        if (units[carrier].kind == bend->carrier_kind &&
            vector_distance_squared(&units[carrier].positions[0], &point) <=
                BEND_CATCH_DISTANCE * BEND_CATCH_DISTANCE) {
            return true;
        }
    }
    return false;
}

void bend_state_step(StagePiece *pieces, int stage_index, int index)
{
    Bend *bend = pieces[index].bend;
    switch (bend->state) {
    case BEND_AT_REST:
        if (bend_can_catch(pieces, stage_index, index)) {
            bend->state = BEND_CATCHING;
        }
        break;
    case BEND_CATCHING:
        bend->state = BEND_HOLDING;
        break;
    case BEND_HOLDING:
        if (units[0].move_class != MOVE_CLASS_HOLD_TARGET) {
            bend->state = BEND_LETTING_GO;
        }
        break;
    case BEND_LETTING_GO:
        bend->state = BEND_SWAYING;
        break;
    case BEND_SWAYING:
        if (bend_can_catch(pieces, stage_index, index)) {
            bend->state = BEND_CATCHING;
        } else if (bend->left < 0) {
            bend->state = BEND_AT_REST;
        }
        break;
    default:
        bend->state = BEND_AT_REST;
        break;
    }
}

void bend_state_run(StagePiece *pieces, int stage_index, int index)
{
    switch (pieces[index].bend->state) {
    case BEND_AT_REST:
        return;
    case BEND_CATCHING:
        bend_caught_effects();
        // fall through
    case BEND_HOLDING:
        bend_carrier_pin(pieces, stage_index, index);
        return;
    case BEND_LETTING_GO:
        bend_release(pieces, index);
        // fall through
    case BEND_SWAYING:
        bend_sway_step(pieces, index);
        return;
    }
}

// start two puffs at each of count random points of the box. a spread above 0
// adds up to spread - 1 more points
void puff_pairs_scatter(int count, int spread, const Vector *corner,
                        const Vector *size)
{
    int points = spread > 0 ? rand() % spread + count : count;
    for (int i = 0; i < points; i++) {
        Vector point;
        point.x = RANDOM_FRACTION() * size->x + corner->x;
        point.y = RANDOM_FRACTION() * size->y + corner->y;
        point.z = RANDOM_FRACTION() * size->z + corner->z;
        // with no unit, this starts the puffs and no debris
        effect_request(EFFECT_PUFF_PAIR, 0, &point, 1);
    }
}

void bend_caught_effects(void)
{
    // 105.229996F and 11.030001F are each one unit in the last place from
    // 105.23F and 11.03F
    Vector corner_1 = {12.93F, 2.2F, 103.95F};
    Vector size_1 = {-0.6F, -0.55F, 0.7F};
    Vector corner_2 = {11.98F, 1.48F, 105.229996F};
    Vector size_2 = {-1.35F, -0.12F, 1.0F};
    Vector corner_3 = {11.030001F, 1.5F, 106.02F};
    Vector size_3 = {-0.7F, -0.42F, 0.33F};
    if (world_paused == 1) {
        return;
    }
    puff_pairs_scatter(3, 0, &corner_1, &size_1);
    puff_pairs_scatter(3, 0, &corner_2, &size_2);
    puff_pairs_scatter(2, 0, &corner_3, &size_3);
}

void bend_carrier_pin(StagePiece *pieces, int stage_index, int index)
{
    Bend *bend = pieces[index].bend;
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    vector_copy3(&bend->previous, &bend->offset);
    matrix_load_at(&units[0].matrices[0], units[0].position);
    Vector part_5_at;
    Vector part_11_at;
    Vector toward;
    unit_part_centre(&units[0], PLAYER_HAND_FIRST, &part_5_at.x);
    unit_part_centre(&units[0], PLAYER_HAND_SECOND, &part_11_at.x);
    unit_part_centre(&units[0], PLAYER_BODY, &toward.x);
    Vector middle;
    middle.x = (part_5_at.x + part_11_at.x) * 0.5F;
    middle.y = (part_5_at.y + part_11_at.y) * 0.5F;
    middle.z = (part_5_at.z + part_11_at.z) * 0.5F;
    Vector position;
    point_transform_inline(&position.x, &bend->position.x,
                           &map_frames[map_frame_current].to_world);
    Vector along;
    vector_subtract(&along, &middle, &position);
    matrix_load(&bend->matrix);
    matrix_product(&matrix_current, &map_frames[map_frame_current].from_world,
                   &matrix_current);
    matrix_current_transform_direction(&along.x, &along.x);
    float forward = along.x;
    if (!(forward > 0.0F)) {
        forward = 0.0F;
    }
    float length = bend->reach * forward;
    Vector offset;
    vector_subtract(&offset, &toward, &middle);
    vector_set_length(&offset, &offset, length);
    bend->forward = forward;
    bend->length = length;
    bend->offset.x = offset.x;
    bend->offset.y = offset.y;
    bend->offset.z = offset.z;
    float *carrier_position = units[units[0].carrier].position;
    Vector end;
    point_transform_inline(&end.x, &bend->point.x,
                           &map_frames[map_frame_current].to_world);
    floats3_copy(carrier_position, &end.x);
    floats3_add(carrier_position, &bend->offset.x, carrier_position);
    matrix_load(&saved);
}

void bend_release(StagePiece *pieces, int index)
{
    Bend *bend = pieces[index].bend;
    if (world_paused == 1) {
        return;
    }
    bend->left = bend->steps;
    floats3_copy(&bend->previous.x, &bend->offset.x);
    float *carrier_position = units[units[0].carrier_before].position;
    Vector point;
    point_transform_inline(&point.x, &bend->point.x,
                           &map_frames[map_frame_current].to_world);
    floats3_copy(carrier_position, &point.x);
}

void bend_sway_step(StagePiece *pieces, int index)
{
    Bend *bend = pieces[index].bend;
    if (world_paused == 1 || bend->left < 0) {
        return;
    }
    int angle = (bend->steps - bend->left) * bend->speed & (ANGLE_TURN - 1);
    bend->left--;
    float share = (float)bend->left / (float)bend->steps;
    float scale = cos(angle_radians(angle)) * share * share;
    bend->offset.x = scale * bend->previous.x;
    bend->offset.y = scale * bend->previous.y;
    bend->offset.z = scale * bend->previous.z;
}

#define BEND_LENGTH_LEAST 0.000001F // below it no vertex moves

#pragma optimize("p", on)

void bend_vertices(Stage *stage, int index)
{
    // @hack spelling: bend comes from stage->pieces before the code takes
    // piece. taking piece first allows piece->bend
    Bend *bend = stage->pieces[index].bend;
    StagePiece *piece = &stage->pieces[index];
    bool bending = bend->state != BEND_AT_REST && piece->used;
    if (!bending) {
        return;
    }
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    matrix_load(&bend->matrix);
    Vector offset;
    vector_copy3(&offset, &bend->offset);
    offset.w = 0.0F;
    floats4_transform(&offset.x, &offset.x,
                      &map_frames[map_frame_current].from_world);
    MeshRuns *runs = model_file_mesh(stage->model->file, piece->mesh)->runs;
    for (unsigned int i = 0; i < runs->count; i++) {
        int stride = runs->runs[i].stride;
        unsigned int count = runs->runs[i].vertex_count;
        ModelNode *node = piece->node;
        unsigned char *to = node_vertices_target(node, i);
        unsigned char *from = node_vertices_source(node, i);
        if (!to || !from) {
            // @bug logic: this return skips matrix_load(&saved), and leaves
            // Bend.matrix current
            return;
        }
        // @hack redundant: each run recomputes forward, length, inverse,
        // quadratic and slope. all five can move above the loop
        float forward = bend->forward;
        float length = bend->length;
        float inverse = 1.0F / forward;
        float quadratic = inverse * inverse * length;
        float slope = inverse * length;
        slope *= 2.0F;
        // @hack spelling: y and z go through a separate byte offset, though
        // vertex[1] and vertex[2] address them
        unsigned int offset_bytes = 0;
        // scale offset by (x / forward)^2 up to forward. beyond that point
        // continue along the tangent
        for (unsigned int j = 0; j < count; j++, offset_bytes += stride) {
            float *vertex = (float *)(to + j * stride);
            const float *source = (const float *)(from + j * stride);
            matrix_transform_direction(&matrix_current, vertex, source);
            float x = vertex[0];
            if (!(x > 0.0F)) {
                x = 0.0F;
            }
            float weight;
            if (length < BEND_LENGTH_LEAST) {
                weight = 0.0F;
            } else {
                if (x < forward) {
                    weight = x * x * quadratic;
                } else {
                    weight = x * slope - length;
                }
                weight /= length;
            }
            vertex[0] = offset.x * weight + source[0];
            ((float *)(to + offset_bytes))[1] = offset.y * weight + source[1];
            ((float *)(to + offset_bytes))[2] = offset.z * weight + source[2];
        }
    }
    matrix_load(&saved);
}
