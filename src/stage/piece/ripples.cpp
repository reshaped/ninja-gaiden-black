// the hanging wire has two rows of points along local x. one row displaces the
// mesh in y and the other in z. neighbors pull each point toward them. the
// player's hands lift the nearest points

#include "character/move.h"
#include "game/play.h"
#include "math/box.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_vertices.h"
#include "stage/piece.h"
#include "stage/piece/ripples.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/piece/ripples/values.inc"

#define RIPPLE_POINTS 128
#define RIPPLE_RIDERS 16

struct RipplePoint {
    float height;
    float speed; // added to height each pass
    float last; // height before the pass
};

// object carried by the wire while the player hangs on
struct RippleRider {
    float position[3]; // where it stood as the player caught the wire
    char pad_c[4];
    int used;
    int unit; // object slot. kind and number must still match
    int kind;
    int number;
};

// the player's hold on the wire. it changes only while the player is near, so a
// player carried off leaves it as it was
enum RipplesState {
    RIPPLES_FREE,
    RIPPLES_CAUGHT, // for the step the player catches the wire
    RIPPLES_HANGING,
    RIPPLES_LET_GO // for the step the player lets go
};

struct Ripples {
    int unk_0;
    float spread; // scales the pull of a point's neighbours
    float damping; // the share of a point's speed lost each pass
    float push; // added to the first strip's speeds each pass
    float spacing; // divides the pull of a point's neighbours
    float cell_width; // from a point to the next, along x
    unsigned int count; // the points in use of each strip
    unsigned int passes; // made each step
    RipplePoint *first; // the strips, either of which may be null
    RipplePoint *second;
    int state; // a RipplesState
    unsigned int player_cell; // the point the player hangs at, unchecked
    // added to the speed and height of the strips' points about player_cell
    // each pass, while the player hangs
    float lift_first;
    float lift_second;
    unsigned int idle_steps; // since the player was last on the wire
    int unk_3c;
    // from the player's body to its hands, in the piece's space, as of the last
    // step it hung
    float last_offset[3];
};

void ripple_strips_step(Ripples *ripples, Stage *stage, int stage_index,
                        int index);
int ripples_player_near(Ripples *ripples, Stage *stage, int stage_index,
                        int index);
int ripples_state_step(Ripples *ripples);
void ripple_riders_keep(void);
void ripple_riders_restore(void);
void ripple_riders_place(Ripples *ripples, Stage *stage, int index);
void ripples_player_find(Ripples *ripples, StagePiece *pieces, int index);
void ripples_move(Ripples *ripples);
void ripples_vertices_bend(Ripples *ripples, Stage *stage, int index);

extern RipplePoint ripple_strip_first[RIPPLE_POINTS];
extern RipplePoint ripple_strip_second[RIPPLE_POINTS];

Ripples ripples = {
#include "stage/piece/ripples/ripples.inc"
};

// height above each rider's saved position
float ripple_rider_raise = RIPPLE_RIDER_RAISE_INITIAL;

// measure hand motion relative to the player's body each step. for each strip,
// scale the displacement, subtract the bias from the first strip's only and
// clamp to the lift range
float ripple_lift_first_bias = RIPPLE_LIFT_FIRST_BIAS_INITIAL;

float ripple_lift_first_scale = RIPPLE_LIFT_FIRST_SCALE_INITIAL;

float ripple_lift_first_high = RIPPLE_LIFT_FIRST_HIGH_INITIAL;

float ripple_lift_first_low = RIPPLE_LIFT_FIRST_LOW_INITIAL;

float ripple_lift_second_scale = RIPPLE_LIFT_SECOND_SCALE_INITIAL;

float ripple_lift_second_high = RIPPLE_LIFT_SECOND_HIGH_INITIAL;

float ripple_lift_second_low = RIPPLE_LIFT_SECOND_LOW_INITIAL;

// the idle_steps past which a free wire stands still
float ripple_idle_limit = RIPPLE_IDLE_LIMIT_INITIAL;

RipplePoint ripple_strip_first[RIPPLE_POINTS];

RipplePoint ripple_strip_second[RIPPLE_POINTS];

RippleRider ripple_riders[RIPPLE_RIDERS];

void piece_ripples_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    RippleRider *rider = ripple_riders;
    for (unsigned int i = 0; i < RIPPLE_RIDERS; i++, rider++) {
        rider->used = 0;
    }
    if (!pieces[index].used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    piece->kind = PIECE_RIPPLES;
    if (ripples.first) {
        RipplePoint *points = ripples.first;
        for (unsigned int i = 0; i < ripples.count; i++) {
            points[i].height = 0.0F;
            points[i].speed = 0.0F;
            points[i].last = 0.0F;
        }
    }
    if (ripples.second) {
        RipplePoint *points = ripples.second;
        for (unsigned int i = 0; i < ripples.count; i++) {
            points[i].height = 0.0F;
            points[i].speed = 0.0F;
            points[i].last = 0.0F;
        }
    }
}

void piece_ripples_step(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    if (!world_paused) {
        ripple_strips_step(&ripples, stage, stage_index, index);
    }
    ripples_vertices_bend(&ripples, stage, index);
}

// @hack redundant: only ripples_player_near takes stage_index, and it
// never reads it
void ripple_strips_step(Ripples *ripples, Stage *stage, int stage_index,
                        int index)
{
    int state = RIPPLES_FREE;
    int near = ripples_player_near(ripples, stage, stage_index, index);
    if (near) {
        state = ripples_state_step(ripples);
        if (state == RIPPLES_CAUGHT) {
            ripple_riders_keep();
        }
        if (state == RIPPLES_CAUGHT || state == RIPPLES_HANGING) {
            ripples_player_find(ripples, stage->pieces, index);
        }
    }
    if (state == RIPPLES_FREE) {
        ripples->idle_steps++;
    } else {
        ripples->idle_steps = 0;
    }
    ripples_move(ripples);
    if (near) {
        if (state == RIPPLES_CAUGHT || state == RIPPLES_HANGING) {
            ripple_riders_place(ripples, stage, index);
        }
        if (state == RIPPLES_LET_GO) {
            ripple_riders_restore();
        }
    }
}

// the player is near the wire up to this far past its ends or to either side
#define RIPPLES_NEAR 3.0F

// whether the player is near the wire, at any height
int ripples_player_near(Ripples *ripples, Stage *stage, int stage_index,
                        int index)
{
    StagePiece *piece = &stage->pieces[index];
    // @bug logic: matrix_current is left as the inverse of the piece's matrix,
    // not put back from saved
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_invert_rigid();
    const float *from = units[0].position;
    Vector point;
    point_transform_inline(&point.x, from, &matrix_current);
    return point.x >= -RIPPLES_NEAR &&
           point.x <= ripples->count * ripples->cell_width + RIPPLES_NEAR &&
           point.z >= -RIPPLES_NEAR && point.z <= RIPPLES_NEAR;
}

// whether the player hangs from one of the wire's objects
int ripples_player_aboard(void)
{
    int result = 0;
    if (units[0].move_class == MOVE_CLASS_HOLD_TARGET) {
        int kind = units[units[0].carrier].kind;
        if (kind < SOBJ_GL_WIRE_HIT_P || kind > SOBJ_GL_WIRE_HIT_4) {
            return 0;
        }
        result = 1;
    }
    return result;
}

int ripples_state_step(Ripples *ripples)
{
    int next = RIPPLES_FREE;
    switch (ripples->state) {
    case RIPPLES_FREE:
        if (ripples_player_aboard() == 1) {
            next = RIPPLES_CAUGHT;
        }
        break;
    case RIPPLES_CAUGHT:
        next = RIPPLES_HANGING;
        break;
    case RIPPLES_HANGING:
        if (units[0].move_class == MOVE_CLASS_HOLD_TARGET) {
            next = RIPPLES_HANGING;
        } else {
            next = RIPPLES_LET_GO;
        }
        break;
    case RIPPLES_LET_GO:
        next = RIPPLES_FREE;
        break;
    default:
        next = RIPPLES_FREE;
        break;
    }
    ripples->state = next;
    return next;
}

// make riders of the wire's objects, as many as there is room for
void ripple_riders_keep(void)
{
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_OBJECT) {
            unsigned short kind = unit->kind;
            if (kind == SOBJ_GL_WIRE_HIT_P || kind == SOBJ_GL_WIRE_HIT_1 ||
                kind == SOBJ_GL_WIRE_HIT_4) {
                RippleRider *rider = ripple_riders;
                for (unsigned int j = 0; j < RIPPLE_RIDERS; j++, rider++) {
                    if (rider->used != 1) {
                        rider->used = 1;
                        rider->unit = i;
                        rider->kind = kind;
                        rider->number = unit->number;
                        rider->position[0] = unit->position[0];
                        rider->position[1] = unit->position[1];
                        rider->position[2] = unit->position[2];
                        break;
                    }
                }
            }
        }
    }
}

// restore and release the riders. a slot that now holds a different object
// stays registered
void ripple_riders_restore(void)
{
    RippleRider *rider = ripple_riders;
    for (unsigned int i = 0; i < RIPPLE_RIDERS; i++, rider++) {
        if (rider->used == 1) {
            Unit *unit = &units[rider->unit];
            if (unit->family == UNIT_OBJECT && unit->kind == rider->kind &&
                unit->number == rider->number) {
                if (unit->fresh != 1) {
                    floats3_copy(unit->position, rider->position);
                }
                rider->used = 0;
            }
        }
    }
}

// move riders with the waves at the player's hands. release units created this
// step
void ripple_riders_place(Ripples *ripples, Stage *stage, int index)
{
    StagePiece *piece = &stage->pieces[index];
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    RippleRider *rider = ripple_riders;
    for (int i = 0; i < RIPPLE_RIDERS; i++, rider++) {
        if (rider->used != 1) {
            continue;
        }
        Unit *unit = &units[rider->unit];
        if (unit->family != UNIT_OBJECT || unit->kind != rider->kind ||
            unit->number != rider->number) {
            continue;
        }
        if (unit->fresh == 1) {
            rider->used = 0;
            continue;
        }
        // @bug memory: when the player's hands reach before the wire starts,
        // player_cell can wrap and index before the strips
        //
        // @bug memory: neither strip pointer is checked for null
        Vector offset;
        offset.x = 0.0F;
        offset.y = (ripples->first[ripples->player_cell].height +
                    ripples->first[ripples->player_cell + 1].height) *
                   0.5F;
        offset.z = (ripples->second[ripples->player_cell].height +
                    ripples->second[ripples->player_cell + 1].height) *
                   0.5F;
        matrix_load_at(&piece->matrix, &piece->position.x);
        matrix_current_transform_direction(&offset.x, &offset.x);
        floats3_copy(unit->position, rider->position);
        unit->position[0] += offset.x;
        unit->position[1] = unit->position[1] + ripple_rider_raise + offset.y;
        unit->position[2] += offset.z;
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void unit_part_centre_kept(Unit *unit, int index, float *to)
{
    Mesh *mesh = model_file_mesh(unit->model->file, index);
    axis_box_centre(&mesh->box, to);
    __declspec(align(16)) Matrix kept;
    matrix_copy_inline(&kept, &matrix_current);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + index],
                   &matrix_current);
    matrix_transform_point(&matrix_current, to, to);
    matrix_copy_inline(&matrix_current, &kept);
}

// find the point the player hangs at, and the lift it gives each strip, which
// is 0 in the step it catches the wire
void ripples_player_find(Ripples *ripples, StagePiece *pieces, int index)
{
    StagePiece *piece = &pieces[index];
    matrix_load_at(&units[0].matrices[0], units[0].position);
    Vector hands[2], middle, body;
    unit_part_centre_kept(&units[0], PLAYER_HAND_FIRST, &hands[0].x);
    unit_part_centre_kept(&units[0], PLAYER_HAND_SECOND, &hands[1].x);
    unit_part_centre_kept(&units[0], PLAYER_BODY, &body.x);
    middle.x = (hands[0].x + hands[1].x) * 0.5F;
    middle.y = (hands[0].y + hands[1].y) * 0.5F;
    middle.z = (hands[0].z + hands[1].z) * 0.5F;
    // @bug logic: saved already holds the player's matrix. restoring it
    // leaves the player's matrix current
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_load_at(&piece->matrix, &piece->position.x);
    matrix_invert_rigid();
    matrix_transform_point(&matrix_current, &middle.x, &middle.x);
    matrix_transform_point(&matrix_current, &body.x, &body.x);
    Vector offset;
    vector_subtract(&offset, &middle, &body);
    ripples->player_cell = FLOAT_WORD(middle.x / ripples->cell_width);
    if (ripples->state == RIPPLES_CAUGHT) {
        ripples->lift_first = 0.0F;
        ripples->lift_second = 0.0F;
    } else {
        float lift_first =
            (offset.y - ripples->last_offset[1]) * ripple_lift_first_scale -
            ripple_lift_first_bias;
        if (lift_first < ripple_lift_first_low) {
            lift_first = ripple_lift_first_low;
        }
        if (lift_first > ripple_lift_first_high) {
            lift_first = ripple_lift_first_high;
        }
        float lift_second =
            (offset.z - ripples->last_offset[2]) * ripple_lift_second_scale;
        if (lift_second < ripple_lift_second_low) {
            lift_second = ripple_lift_second_low;
        }
        if (lift_second > ripple_lift_second_high) {
            lift_second = ripple_lift_second_high;
        }
        ripples->lift_first = lift_first;
        ripples->lift_second = lift_second;
    }
    floats3_copy(ripples->last_offset, &offset.x);
    matrix_copy_inline(&matrix_current, &saved);
}

// step both strips, unless the wire stands still
void ripples_move(Ripples *ripples)
{
    if (ripples->state == RIPPLES_FREE &&
        ripples->idle_steps > ripple_idle_limit) {
        return;
    }
    RipplePoint *points;
    RipplePoint *point;
    float push;
    float lift;
    for (unsigned int strip = 0; strip < 2; strip++) {
        switch (strip) {
        case 0:
            points = ripples->first;
            push = ripples->push;
            lift = ripples->lift_first;
            break;
        case 1:
            points = ripples->second;
            push = 0.0F;
            lift = ripples->lift_second;
            break;
        }
        if (!points) {
            continue;
        }
        for (unsigned int pass = 0; pass < ripples->passes; pass++) {
            unsigned int i;
            point = points;
            for (i = 0; i < ripples->count; i++, point++) {
                point->last = point->height;
            }
            point = points + 1;
            for (i = 1; i < ripples->count - 1; i++, point++) {
                RipplePoint *before = point - 1;
                RipplePoint *after = point + 1;
                point->speed = (1.0F - ripples->damping) * point->speed;
                point->speed =
                    (after->last + before->last - point->last * 2.0F) /
                        ripples->spacing * ripples->spread +
                    point->speed + push;
                point->height = point->speed + point->last;
            }
            if (ripples->state == RIPPLES_HANGING) {
                // @bug arithmetic: from is unsigned, and wraps where
                // player_cell is 0 or 1. it is then held to count - 1, and the
                // player lifts no point
                unsigned int from = ripples->player_cell - 2;
                unsigned int to = ripples->player_cell + 3;
                if (from < 1) {
                    from = 1;
                }
                if (from > ripples->count - 1) {
                    from = ripples->count - 1;
                }
                if (to < 1) {
                    to = 1;
                }
                if (to > ripples->count - 1) {
                    to = ripples->count - 1;
                }
                point = &points[from];
                for (i = from; i < to; i++, point++) {
                    point->speed += lift;
                    point->height += lift;
                }
            }
        }
    }
}

// move each of the piece's vertices by the strips' heights at the point nearest
// its x, unless the wire stands still. a node without vertex copies isn't
// bent
void ripples_vertices_bend(Ripples *ripples, Stage *stage, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (ripples->state == RIPPLES_FREE &&
        ripples->idle_steps > ripple_idle_limit) {
        return;
    }
    MeshRuns *runs = model_file_mesh(stage->model->file, piece->mesh)->runs;
    for (unsigned int i = 0; i < runs->count; i++) {
        unsigned int stride = runs->runs[i].stride;
        unsigned int count = runs->runs[i].vertex_count;
        ModelNode *node = piece->node;
        unsigned char *to = node_vertices_target(node, i);
        unsigned char *from = node_vertices_source(node, i);
        if (!to || !from) {
            return;
        }
        float half = ripples->cell_width * 0.5F;
        float scale = 1.0F / ripples->cell_width;
        unsigned int offset = 0;
        // @hack spelling: offset advances beside j and duplicates j * stride.
        // the z store goes through to + j * stride, though vertex[2] names the
        // same component
        for (unsigned int j = 0; j < count; offset += stride, j++) {
            float *source = (float *)(from + j * stride);
            float *vertex = (float *)(to + offset);
            unsigned int cell = FLOAT_WORD((half + vertex[0]) * scale);
            // @bug memory: either strip may be null, but goes untested here
            vertex[1] = ripples->first[cell].height + source[1];
            ((float *)(to + j * stride))[2] =
                ripples->second[cell].height + source[2];
        }
    }
}
