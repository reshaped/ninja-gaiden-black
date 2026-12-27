// the stores and the starts of stage/piece/store.h

#include <math.h>
#include "camera/view.h"
#include "game/play.h"
#include "map/file.h"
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
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "scene/scene.h"
#include "stage/ids.h"
#include "stage/piece.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/piece/store/values.inc"

// the move of a SOBJ_SWITCH that shows or hides the switch stores' pieces
#define SWITCH_MOVE 2

// the data of a piece that starts as one kind and goes on as another
struct PieceStart {
    union {
        // PIECE_START_KEEP preserves the matching Material field
        struct {
            int fog;
            int z_write;
            int stencil_enable;
            int stencil_ref;
        };
        float scale[3]; // for piece_start_scaled
    };
    unsigned char kind; // the PieceKind it becomes
    int offset; // its next data, in the map file's data
};
// leave the material's own
#define PIECE_START_KEEP -1

// the data of a piece_kind_switch piece
struct PieceKindSwitch {
    float scale; // for its node
    unsigned char kind; // the PieceKind it becomes
    int offset; // its next data, in the map file's data
};

// the data of a piece_store_pulse piece
struct Pulse {
    float scale;
    float depth; // the most the pulse takes off scale
    int step; // added to phase each step
    int phase; // in 16-bit turns
};

// rotation per step in degrees
float piece_spin_degrees = PIECE_SPIN_DEGREES_INITIAL;

// what player_outside_boxes last returned
int player_outside;

// 1 while scene_current is neither 0x3c nor 0x3f
int scenes_3c_3f_absent;

// system_state.frame_count when each of the two was last worked out
int player_outside_frame = 0;
int scenes_3c_3f_frame = 0;

// save the draw matrix translated to the piece's position
//
// @hack link: a static helper changes global numbering and the generated code
// for trail_haze_queue
#define PIECE_MATRIX_KEEP(piece, its_matrix, stage_index, index)               \
    matrix_push(0);                                                            \
    matrix_load_at(its_matrix, (piece)->point);                                \
    matrix_current_get(                                                        \
        &piece_matrices[(stage_index) * STAGE_PIECES + (index)]);              \
    matrix_pop(1)

void piece_store(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        piece->kind = PIECE_STILL;
    }
}

// minimum pitch for a tilted piece, five degrees short of a full turn
#define STORE_TILT_LEAST 0xfc76

void piece_store_tilted(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    __declspec(align(16)) Matrix base;
    if (camera.angle_x > ANGLE_HALF_TURN) {
        camera_facing_matrix_tilted(&base, STORE_TILT_LEAST, 0);
    } else {
        matrix_base_get(&base);
    }
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &base, stage_index, index);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
}

void piece_store_after_switch(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_SWITCH &&
            unit->move == SWITCH_MOVE) {
            piece->shown = 1;
            PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
            piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
            piece->kind = PIECE_STILL;
            return;
        }
    }
    piece->shown = 0;
}

void piece_store_unless_switch(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_OBJECT && unit->kind == SOBJ_SWITCH &&
            unit->move == SWITCH_MOVE) {
            piece->shown = 0;
            piece_alphas[stage_index * STAGE_PIECES + index] = 0.0F;
            return;
        }
    }
    piece->shown = 1;
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
}

#define FLICKER_ALPHA_SPAN 0.4F

void piece_store_flicker(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    // @hack redundant: base copies matrix_base. passing matrix_base itself
    // skips the copy
    __declspec(align(16)) Matrix base;
    matrix_base_get(&base);
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &base, stage_index, index);
        if (system_state.frame_count & 1) {
            piece_alphas[stage_index * STAGE_PIECES + index] =
                random_fraction() * FLICKER_ALPHA_SPAN;
        }
    }
}

void piece_store_spin(StagePiece *pieces, int stage_index, int index)
{
    if (pieces[index].used) {
        StagePiece *piece = &pieces[index];
        float *angle = piece->values;
        if (!world_paused) {
            // @bug arithmetic: the angle is never brought back within a turn.
            // as it grows, the float holds each step's turn less exactly, until
            // the piece stops
            *angle +=
                (piece_spin_degrees * TURN_RADIANS) * (1.0F / TURN_DEGREES);
        }
        Matrix *matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
        matrix_base_get(matrix);
        float s;
        float c;
        sin_cos_single(*angle, &s, &c);
        rows_rotate(&matrix->m[MATRIX_ROW_X], &matrix->m[MATRIX_ROW_Y], s, c);
        matrix_product(matrix, matrix, &piece->matrix);
        matrix->_41 = piece->position.x;
        matrix->_42 = piece->position.y;
        matrix->_43 = piece->position.z;
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
}

#define STORE_ALPHA_DEFAULT 0.95F

void piece_store_alpha(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        float *alpha = piece->values;
        if (!alpha) {
            piece_alphas[stage_index * STAGE_PIECES + index] =
                STORE_ALPHA_DEFAULT;
        } else {
            piece_alphas[stage_index * STAGE_PIECES + index] = *alpha;
        }
    }
}

void piece_store_scaled(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        float *scale = piece->values;
        if (scale) {
            matrix_scale(scale[0], scale[1], scale[2]);
        }
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        piece->kind = PIECE_SCALED_STILL;
    }
}

void piece_start_materials(Stage *stage, int stage_index, int index)
{
    if (stage->pieces[index].used) {
        StagePiece *piece = &stage->pieces[index];
        PieceStart *start = piece->start;
        Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
        for (unsigned int i = 0; i < mesh->part_count; i++) {
            Material *material =
                model_file_mesh(stage->model->file, piece->mesh)
                    ->parts[i]
                    .material;
            if (start->fog != PIECE_START_KEEP) {
                material->fog = start->fog;
            }
            if (start->z_write != PIECE_START_KEEP) {
                material->z_write = start->z_write;
            }
            if (start->stencil_enable != PIECE_START_KEEP) {
                material->stencil_enable = start->stencil_enable;
            }
            if (start->stencil_ref != PIECE_START_KEEP) {
                material->stencil_ref = start->stencil_ref;
            }
        }
        piece->kind = start->kind;
        piece->data_address = map_file_base() + start->offset;
        if (stage->used == 1) {
            piece_handlers[piece->kind](stage->pieces, stage_index, index);
        }
    }
}

void piece_start_scaled(Stage *stage, int stage_index, int index)
{
    if (stage->pieces[index].used) {
        StagePiece *piece = &stage->pieces[index];
        PieceStart *start = piece->start;
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        if (piece->data) {
            matrix_scale(start->scale[0], start->scale[1], start->scale[2]);
        }
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        // @bug memory: a null start skips scaling but still gets dereferenced
        piece->kind = start->kind;
        piece->data_address = map_file_base() + start->offset;
        if (stage->used == 1) {
            piece_handlers[piece->kind](stage->pieces, stage_index, index);
        }
    }
}

void piece_kind_switch(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (piece->used) {
        PieceKindSwitch *setting = piece->kind_switch;
        piece->node->scale = setting->scale;
        piece->kind = setting->kind;
        piece->data_address = map_file_base() + setting->offset;
        if (stage->used == 1) {
            piece_handlers[piece->kind](stage->pieces, stage_index, index);
        }
    }
}

void piece_store_pulse(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    Pulse *pulse = piece->pulse;
    if (pulse && piece->node) {
        float scale = pulse->scale;
        // the sine is above 0 in every other turn of the phase
        if (sin(angle_radians(pulse->phase / 2)) > 0.0F) {
            scale -= ((1.0F - cos(angle_radians(pulse->phase))) * 0.5F) *
                     pulse->depth;
        }
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        matrix_scale(scale, scale, scale);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        if (!world_paused) {
            pulse->phase += pulse->step;
        }
    } else {
        PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
    }
}

void piece_store_hidden_in_box_69(StagePiece *pieces, int stage_index,
                                  int index)
{
    int outside = 1;
    // a box whose size[0] is below 0 ends the list
    TurnedBox boxes[2] = {
        {{38.72F, 8.0F, -19.68F}, {3.28F, 10.0F, 2.16F}, {0.0F, 24.05F, 0.0F}},
        {{0.0F, 0.0F, 0.0F}, {-1.0F, -1.0F, -1.0F}, {0.0F, 0.0F, 0.0F}},
    };
    StagePiece *piece = &pieces[index];
    Vector at;
    Vector turned;
    Vector offset;
    const float *from = &units[0].points[0].x;
    point_transform_inline(&at.x, from,
                           &map_frames[map_frame_current].from_world);
    TurnedBox *box = boxes;
    do {
        Vector size;
        size.x = box->size[0];
        size.y = box->size[1];
        size.z = box->size[2];
        offset.x = at.x - box->corner[0];
        offset.y = at.y - box->corner[1];
        offset.z = at.z - box->corner[2];
        // @hack redundant: a w nothing reads
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees(box->angles[1]));
        matrix_rotate_x(angle_from_degrees(box->angles[0]));
        matrix_rotate_z(angle_from_degrees(box->angles[2]));
        matrix_invert_rigid();
        matrix_current_transform_direction(&turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the far faces are tested as in player_outside_boxes
        if (!(offset.x > size.x || turned.x < 0.0F || offset.y > size.y ||
              turned.y < 0.0F || offset.z > size.z || turned.z < 0.0F)) {
            outside = 0;
            break;
        }
        box++;
    } while (box->size[0] >= 0.0F);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        if (outside) {
            piece_alphas[slot] = 1.0F;
        } else {
            piece_alphas[slot] = 0.0F;
        }
    }
}

void piece_store_stretched(StagePiece *pieces, int stage_index, int index,
                           int stretch_index)
{
    // for kinds 0x78 to 0x7f, in turn
    float stretches[8] = {1.1F,    1.15F,   1.2F,    1.4154F,
                          1.0707F, 1.1777F, 1.1457F, 1.186F};
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        float stretch = stretches[stretch_index];
        matrix_current._11 *= stretch;
        matrix_current._12 *= stretch;
        matrix_current._13 *= stretch;
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        piece->kind = PIECE_STILL;
    }
}

void piece_store_stretch_78(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 0);
}

void piece_store_stretch_79(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 1);
}

void piece_store_stretch_7a(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 2);
}

void piece_store_stretch_7b(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 3);
}

void piece_store_stretch_7c(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 4);
}

void piece_store_stretch_7d(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 5);
}

void piece_store_stretch_7e(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 6);
}

void piece_store_stretch_7f(StagePiece *pieces, int stage_index, int index)
{
    piece_store_stretched(pieces, stage_index, index, 7);
}

void piece_store_unless_player_tlna(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (piece->node) {
        unsigned short player_stage = units[0].stage;
        if (player_stage == STG_TLNA_07 || player_stage == STG_TLNA_02) {
            if (player_stage == stage->id) {
                piece->node->shown = 1;
                PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
                piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
            } else {
                piece->node->shown = 0;
            }
        } else {
            piece->node->shown = 1;
            PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
            piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        }
    }
}

void piece_store_outside_boxes(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (piece->node) {
        if (system_state.frame_count != player_outside_frame) {
            player_outside_frame = system_state.frame_count;
            player_outside = player_outside_boxes();
        }
        // @hack redundant: the node tested in each arm, as it was above
        if (player_outside) {
            if (piece->node) {
                piece->node->shown = 1;
            }
            PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        } else if (piece->node) {
            piece->node->shown = 0;
        }
    }
}

int player_outside_boxes(void)
{
    int outside = 1;
    // a box whose size[0] is below 0 ends the list
    TurnedBox boxes[3] = {
        {{136.54F, -1.0F, -48.28F},
         {16.23F, 15.0F, 13.18F},
         {0.0F, 17.42F, 0.0F}},
        {{133.29F, -3.0F, -39.42F},
         {7.76F, 17.0F, 17.0F},
         {0.0F, 28.94F, 0.0F}},
        {{0.0F, 0.0F, 0.0F}, {-1.0F, -1.0F, -1.0F}, {0.0F, 0.0F, 0.0F}},
    };
    Vector point;
    Vector offset;
    Vector turned;
    point_transform_by(&point.x, &map_frames[map_frame_current].from_world,
                       &units[0].vectors[1].x);
    TurnedBox *box = boxes;
    while (box->size[0] >= 0.0F) {
        float size_x = box->size[0];
        float size_y = box->size[1];
        float size_z = box->size[2];
        offset.x = point.x - box->corner[0];
        offset.y = point.y - box->corner[1];
        offset.z = point.z - box->corner[2];
        // @hack redundant: a w nothing reads
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees_by_reciprocal(box->angles[1]));
        matrix_rotate_x(angle_from_degrees_by_reciprocal(box->angles[0]));
        matrix_rotate_z(angle_from_degrees_by_reciprocal(box->angles[2]));
        matrix_invert_rigid();
        matrix_current_transform_direction(&turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the far faces use offset in MapFrame coordinates. only
        // the near faces use turned in box coordinates. this can misclassify
        // points near either side of a rotated box
        if (!(offset.x > size_x || turned.x < 0.0F || offset.y > size_y ||
              turned.y < 0.0F || offset.z > size_z || turned.z < 0.0F)) {
            outside = 0;
            break;
        }
        box++;
    }
    return outside;
}

void piece_store_unless_scenes_3c_3f(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    ModelNode *node = piece->node;
    if (node) {
        if (system_state.frame_count != scenes_3c_3f_frame) {
            scenes_3c_3f_frame = system_state.frame_count;
            scenes_3c_3f_absent = scene_current != SCENE_MASA_SHADOW &&
                                  scene_current != SCENE_MASA_SHADOW_OTHER;
        }
        if (scenes_3c_3f_absent) {
            node->shown = 1;
            PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        } else {
            node->shown = 0;
        }
    }
}

void piece_store_hidden_in_box_62(StagePiece *pieces, int stage_index,
                                  int index)
{
    int outside = 1;
    // a box whose size[0] is below 0 ends the list
    TurnedBox boxes[2] = {
        {{-9.46F, 5.29F, 89.15F},
         {32.06F, 20.0F, 28.13F},
         {0.0F, 44.87F, 0.0F}},
        {{-1.0F, -1.0F, -1.0F}, {-1.0F, -1.0F, -1.0F}, {-1.0F, -1.0F, -1.0F}},
    };
    StagePiece *piece = &pieces[index];
    Vector at;
    Vector turned;
    Vector offset;
    const float *from = &units[0].points[0].x;
    point_transform_inline(&at.x, from,
                           &map_frames[map_frame_current].from_world);
    TurnedBox *box = boxes;
    do {
        Vector size;
        size.x = box->size[0];
        size.y = box->size[1];
        size.z = box->size[2];
        offset.x = at.x - box->corner[0];
        offset.y = at.y - box->corner[1];
        offset.z = at.z - box->corner[2];
        // @hack redundant: a w nothing reads
        offset.w = 1.0F;
        matrix_push_base();
        matrix_rotate_y(angle_from_degrees(box->angles[1]));
        matrix_rotate_x(angle_from_degrees(box->angles[0]));
        matrix_rotate_z(angle_from_degrees(box->angles[2]));
        matrix_invert_rigid();
        matrix_current_transform_direction(&turned.x, &offset.x);
        matrix_pop(1);
        // @bug logic: the far faces are tested as in player_outside_boxes
        if (!(offset.x > size.x || turned.x < 0.0F || offset.y > size.y ||
              turned.y < 0.0F || offset.z > size.z || turned.z < 0.0F)) {
            outside = 0;
            break;
        }
        box++;
    } while (box->size[0] >= 0.0F);
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, &piece->position.x);
        int slot = stage_index * STAGE_PIECES + index;
        matrix_current_get(&piece_matrices[slot]);
        matrix_pop(1);
        if (outside) {
            piece_alphas[slot] = 1.0F;
        } else {
            piece_alphas[slot] = 0.0F;
        }
    }
}

void piece_store_every_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
}

void piece_store_transparent(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        PIECE_MATRIX_KEEP(piece, &piece->matrix, stage_index, index);
        piece_alphas[stage_index * STAGE_PIECES + index] = 0.0F;
    }
}
