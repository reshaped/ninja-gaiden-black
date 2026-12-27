// pieces shown and hidden by the camera's place, the scene, signals, another
// piece, the pyramid or CHAR_S_ARU

#include "camera/view.h"
#include "game/play.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/node.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/piece/scroll.h"
#include "stage/piece/shown.h"
#include "stage/piece/store.h"
#include "stage/set/pyramid.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define GATE_SIGNALS 4

// a piece_store_by_signals piece's data
struct SignalGate {
    struct {
        short id;
        short key;
    } signals[GATE_SIGNALS];
    unsigned char shown; // node visibility while any signal is set
};

// a piece_signal_drift_step piece's data
struct SignalDrift {
    Vector offset; // the whole move, in the space of its stage's MapFrame
    short id; // the signal that moves it
    short key;
    float rate; // what amount changes by in a step
    float amount; // how much of offset it is moved by, from 0 to 1
};

// a piece_store_unless_mesh_shown piece's data: the piece it watches
struct MeshWatch {
    unsigned short stage_id;
    unsigned short mesh;
};

#define BILLBOARD_POINTS 4

// where piece_billboard_at_pyramid_point places its pieces, in the map's space.
// the last two are for a pyramid that has moved
Vector billboard_points[BILLBOARD_POINTS] = {
#include "stage/piece/shown/billboard_points.inc"
};

int s_aru_absent; // 1 where no unit was CHAR_S_ARU in s_aru_absent_frame

int s_aru_absent_frame = 0; // a system_state.frame_count

unsigned char pyramid_moved_2_4 = 0;

unsigned char pyramid_move_not_2_3 = 0;

void piece_boxes_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(pieces, stage_index, index);
#ifdef NGB_ARM64
    piece->boxes = ngb::bind_boxes((Pack *)map_file, piece->data);
#endif
    CameraBoxes *boxes = piece->boxes;
    piece->kind = PIECE_BOXES;
    if (!boxes->relocated) {
        boxes->boxes = (CameraBox *)((char *)boxes->boxes + map_file_base());
        boxes->relocated = 1;
    }
    boxes->frame = 0;
    switch (boxes->kind) {
    case CAMERA_BOXES_INSIDE:
        boxes->shows = 1;
        piece->shown = 1;
        break;
    case CAMERA_BOXES_OUTSIDE:
        boxes->shows = 0;
        piece->shown = 0;
        break;
    default:
        boxes->shows = 1;
        piece->shown = 1;
        break;
    }
    piece_boxes_step(pieces, stage_index, index);
}

void piece_boxes_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used || world_paused) {
        return;
    }
    CameraBoxes *boxes = piece->boxes;
    if (boxes->frame == system_state.frame_count) {
        piece->shown = boxes->shows;
        return;
    }
    __declspec(align(16)) Matrix kept;
    Vector local;
    int inside = 0;
    matrix_copy_inline(&kept, &matrix_current);
    CameraBox *box = boxes->boxes;
    for (unsigned int i = 0; i < boxes->count; i++, box++) {
        // from the world to the box's space, about its centre
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate_xyz_inline(box->extent[0] * -0.5F,
                                    box->extent[1] * -0.5F,
                                    box->extent[2] * -0.5F);
        matrix_rotate_z(angle_from_degrees_negated(box->angles[2]));
        matrix_rotate_x(angle_from_degrees_negated(box->angles[0]));
        matrix_rotate_y(angle_from_degrees_negated(box->angles[1]));
        matrix_translate_xyz_inline(-box->position[0], -box->position[1],
                                    -box->position[2]);
        // @hack redundant: shows set, which the switch below sets anyway
        boxes->shows = 1;
        matrix_transform_point(&matrix_current, &local.x, &camera.position.x);
        if (local.x < 0.0F) {
            local.x = -local.x;
        }
        if (local.y < 0.0F) {
            local.y = -local.y;
        }
        if (local.z < 0.0F) {
            local.z = -local.z;
        }
        if (local.x <= box->extent[0] * 0.5F &&
            local.y <= box->extent[1] * 0.5F &&
            local.z <= box->extent[2] * 0.5F) {
            inside = 1;
            break;
        }
    }
    switch (boxes->kind) {
    case CAMERA_BOXES_INSIDE:
        boxes->shows = inside;
        piece->shown = inside;
        break;
    case CAMERA_BOXES_OUTSIDE:
        boxes->shows = !inside;
        piece->shown = !inside;
        break;
    default:
        boxes->shows = inside;
        piece->shown = inside;
        break;
    }
    boxes->frame = system_state.frame_count;
    matrix_copy_inline(&matrix_current, &kept);
}

void piece_spans_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        piece_store(pieces, stage_index, index);
        piece->kind = PIECE_SPANS;
    }
}

#define SCENE_SPANS_END (-1) // the scene that ends a run of spans

void piece_spans_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (world_paused || !piece->used || !scene_is_playing()) {
        return;
    }
    for (SceneSpan *span = piece->spans; span->scene != SCENE_SPANS_END;
         span++) {
        if (scene_current == span->scene) {
            if (span->first <= scene_clock + 1 &&
                scene_clock + 1 <= span->last) {
                piece->shown = 0;
                return;
            }
            piece->shown = 1;
        }
    }
}

void piece_store_by_signals(Stage *stage, int stage_index, int index)
{
    ModelNode *node = stage->pieces[index].node;
    if (!node) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
    SignalGate *gate = piece->gate;
    if (!gate) {
        return;
    }
    for (unsigned int i = 0; i < GATE_SIGNALS; i++) {
        if (stage_signal_find(gate->signals[i].id, gate->signals[i].key)) {
            node->shown = gate->shown;
            return;
        }
    }
    node->shown = !gate->shown;
}

void piece_signal_drift_step(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].node) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
    if (!piece->drift) {
        return;
    }
    SignalDrift *drift = piece->drift;
    // @bug logic: the piece is stored above even while the world is paused, but
    // is moved only below
    if (world_paused) {
        return;
    }
    if (stage_signal_find(drift->id, drift->key)) {
        drift->amount += drift->rate;
    } else {
        drift->amount -= drift->rate;
    }
    drift->amount = drift->amount > 1.0F ? 1.0F : drift->amount;
    drift->amount = drift->amount < 0.0F ? 0.0F : drift->amount;
    Vector moved;
    vector_scale(&moved, &drift->offset, drift->amount);
    matrix_push(&map_frames[stage->map_frame].to_world);
    matrix_current_transform_direction_in_place(&moved.x);
    matrix_pop(1);
    const float *place =
        &piece_matrices[stage_index * STAGE_PIECES + index].m[12];
    float w = place[3];
    piece_matrices[stage_index * STAGE_PIECES + index]._41 = place[0] + moved.x;
    piece_matrices[stage_index * STAGE_PIECES + index]._42 = place[1] + moved.y;
    piece_matrices[stage_index * STAGE_PIECES + index]._43 = place[2] + moved.z;
    piece_matrices[stage_index * STAGE_PIECES + index]._44 = w;
}

void piece_store_unless_mesh_shown(Stage *stage, int stage_index, int index)
{
    ModelNode *node = stage->pieces[index].node;
    if (!node) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    if (piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    }
    MeshWatch *watch = piece->mesh_watch;
    if (!watch) {
        return;
    }
    unsigned char shown = 1;
    for (int i = 0; i < STAGES; i++) {
        if (stages[i].used && watch->stage_id == stages[i].id &&
            stages[i].model) {
            for (int j = 0; j < stages[i].count; j++) {
                if (stages[i].pieces[j].used &&
                    watch->mesh == stages[i].pieces[j].mesh) {
                    shown = !stages[i].pieces[j].shown;
                    break;
                }
            }
        }
    }
    node->shown = shown;
}

void piece_store_hidden(StagePiece *pieces, int stage_index, int index)
{
    ModelNode *node = pieces[index].node;
    StagePiece *piece = &pieces[index];
    if (node && piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        node->shown = 0;
    }
}

void piece_store_shown(StagePiece *pieces, int stage_index, int index)
{
    ModelNode *node = pieces[index].node;
    StagePiece *piece = &pieces[index];
    if (node && piece->used) {
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        node->shown = 1;
    }
}

void piece_store_hidden_once(StagePiece *pieces, int stage_index, int index)
{
    ModelNode *node = pieces[index].node;
    StagePiece *piece = &pieces[index];
    if (node && piece->used) {
        piece_store_hidden(pieces, stage_index, index);
        piece->kind = PIECE_STILL;
    }
}

void piece_store_shown_once(StagePiece *pieces, int stage_index, int index)
{
    ModelNode *node = pieces[index].node;
    StagePiece *piece = &pieces[index];
    if (node && piece->used) {
        piece_store_shown(pieces, stage_index, index);
        piece->kind = PIECE_STILL;
    }
}

#define FADE_OUT_STEP 0.1F // what piece_fade_out takes off the alpha

void piece_fade_out(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    ModelNode *node = piece->node;
    if (node && piece->used) {
        float *alpha = &piece_alphas[stage_index * STAGE_PIECES + index];
        *alpha -= FADE_OUT_STEP;
        *alpha = *alpha > 1.0F ? 1.0F : *alpha;
        *alpha = *alpha < 0.0F ? 0.0F : *alpha;
    }
}

void piece_store_by_pyramid(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (node->shown) {
        if (!pyramid_move_not_6_8) {
            node->shown = 0;
            return;
        }
    } else {
        if (pyramid_move_not_6_8 == 1) {
            node->shown = 1;
        }
        return;
    }
    matrix_push(0);
    matrix_load_at(&piece->matrix, piece->point);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
}

void piece_billboard_by_pyramid_in_move_b(StagePiece *pieces, int stage_index,
                                          int index)
{
    StagePiece *piece = &pieces[index];
    __declspec(align(16)) Matrix facing;
    camera_facing_matrix(&facing);
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (node->shown) {
        if (!pyramid_in_move_b()) {
            node->shown = 0;
            return;
        }
    } else {
        if (pyramid_in_move_b() == 1) {
            node->shown = 1;
        }
        return;
    }
    matrix_push(0);
    matrix_load_at(&facing, piece->point);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
}

void piece_billboard_at_pyramid_point(StagePiece *pieces, int stage_index,
                                      int index)
{
    StagePiece *piece = &pieces[index];
    __declspec(align(16)) Matrix facing;
    camera_facing_matrix(&facing);
    if (!piece->used || pyramid_move_not_6_8) {
        return;
    }
    unsigned char *which = (unsigned char *)piece->data;
    Vector point;
    // @hack type: narrow the int sum to an unsigned char for the index
    vector_transform_inline(
        &point,
        &billboard_points[(unsigned char)(pyramid_moved_2_4 * 2 + *which)],
        &map_frames[map_frame_current].to_world);
    matrix_push(0);
    matrix_load_at(&facing, &point.x);
    matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
    matrix_pop(1);
    // @bug logic: both arms give an alpha of 0, so the piece never shows
    if (pyramid_move_not_2_3) {
        piece_alphas[stage_index * STAGE_PIECES + index] = 0.0F;
    } else {
        piece_alphas[stage_index * STAGE_PIECES + index] = 0.0F;
    }
}

void piece_store_by_pyramid_in_move_b(StagePiece *pieces, int stage_index,
                                      int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (node->shown) {
        if (!pyramid_in_move_b()) {
            node->shown = 0;
            return;
        }
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    } else if (pyramid_in_move_b() == 1) {
        node->shown = 1;
    }
}

void piece_store_unless_pyramid_in_move_b(StagePiece *pieces, int stage_index,
                                          int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (node->shown) {
        if (pyramid_in_move_b() == 1) {
            node->shown = 0;
            return;
        }
        if (!pyramid_move_not_6_8) {
            node->shown = 0;
            return;
        }
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    } else if (!pyramid_in_move_b() && pyramid_move_not_6_8 == 1) {
        node->shown = 1;
    }
}

void piece_store_until_pyramid_moved(StagePiece *pieces, int stage_index,
                                     int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (node->shown) {
        if (pyramid_move_not_6_8 && !pyramid_moved_2_4) {
            matrix_push(0);
            matrix_load_at(&piece->matrix, piece->point);
            matrix_current_get(
                &piece_matrices[stage_index * STAGE_PIECES + index]);
            matrix_pop(1);
            piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        } else {
            node->shown = 0;
        }
    } else if (pyramid_move_not_6_8 == 1 && !pyramid_moved_2_4) {
        node->shown = 1;
    }
}

int units_lack_s_aru(void)
{
    int lack = 1;
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_S_ARU) {
            lack = 0;
            break;
        }
    }
    return lack;
}

void piece_store_unless_s_aru(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (system_state.frame_count != s_aru_absent_frame) {
        s_aru_absent_frame = system_state.frame_count;
        s_aru_absent = units_lack_s_aru();
    }
    if (!piece->used) {
        return;
    }
    ModelNode *node = piece->node;
    if (!node) {
        return;
    }
    if (s_aru_absent) {
        node->shown = 1;
        matrix_push(0);
        matrix_load_at(&piece->matrix, piece->point);
        matrix_current_get(&piece_matrices[stage_index * STAGE_PIECES + index]);
        matrix_pop(1);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
    } else {
        node->shown = 0;
    }
}
