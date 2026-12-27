// camera-dependent brightness and culling for beams of light

#include "camera/view.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "stage/piece.h"
#include "stage/piece/beam.h"

void beam_sides_fade(Beam *beam, const Vector *point, const Vector *foot);

// @hack spelling: this copy of vector_distance_to_line sums the dot product in
// y, z, x order and the square in z, y, x order. the helper uses x, y, z for
// both
static inline float vector_distance_to_line_inline(Vector *nearest,
                                                   const Vector *start,
                                                   const Vector *end,
                                                   const Vector *point)
{
    float dx = end->x - start->x;
    float dy = end->y - start->y;
    float dz = end->z - start->z;
    float dot = (start->y - point->y) * dy + (start->z - point->z) * dz +
                (start->x - point->x) * dx;
    if (dot != 0.0F) {
        float reciprocal = (dz * dz + dy * dy + dx * dx) * (-1.0F / dot);
        if (reciprocal != 0.0F) {
            float t = 1.0F / reciprocal;
            Vector foot;
            foot.x = t * dx + start->x;
            foot.y = t * dy + start->y;
            foot.z = t * dz + start->z;
            if (nearest) {
                vector_copy3(nearest, &foot);
            }
            return vector_distance(point, &foot);
        } else {
            if (nearest) {
                vector_copy3(nearest, start);
            }
            return vector_distance(start, point);
        }
    } else {
        if (nearest) {
            vector_copy3(nearest, start);
        }
        return vector_distance(start, point);
    }
}

// whether the segment, taken through projection, crosses the screen, which runs
// from -1 to 1 in x and y
int segment_on_screen(const Vector *start, const Vector *end,
                      const Matrix *projection)
{
    Vector screen_start;
    Vector screen_end;
    matrix_transform_point(projection, &screen_start.x, &start->x);
    matrix_transform_point(projection, &screen_end.x, &end->x);
    vector_scale_all(&screen_start, &screen_start,
                     float_abs(1.0F / screen_start.w));
    vector_scale_all(&screen_end, &screen_end, float_abs(1.0F / screen_end.w));
    float half_x = (screen_end.x - screen_start.x) * 0.5F;
    float half_y = (screen_end.y - screen_start.y) * 0.5F;
    float reach_x = float_abs(half_x);
    float reach_y = float_abs(half_y);
    float centre_x = (screen_start.x + screen_end.x) * 0.5F;
    float centre_y = (screen_start.y + screen_end.y) * 0.5F;
    if (float_abs(centre_x) > reach_x + 1.0F) {
        return 0;
    }
    if (float_abs(centre_y) > reach_y + 1.0F) {
        return 0;
    }
    if (float_abs(centre_x * half_y - centre_y * half_x) > reach_y + reach_x) {
        return 0;
    }
    return 1;
}

// the square of the least length a beam needs across the view to be culled
#define ACROSS_LEAST_SQUARED 1e-08

void piece_beam_cull(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    Beam *beam = piece->beam;
    piece->shown = 1;
    Vector along;
    along.x = beam->end.x - beam->start.x;
    along.y = beam->end.y - beam->start.y;
    along.z = beam->end.z - beam->start.z;
    Vector view;
    view.x = camera.target.x - camera.position.x;
    view.y = camera.target.y - camera.position.y;
    view.z = camera.target.z - camera.position.z;
    vector_normalize(&view, &view);
    Vector toward;
    vector_scale(&toward, &view, vector_dot_inline(&view, &along));
    Vector across;
    vector_subtract(&across, &along, &toward);
    // across is the beam's part square to the view
    if (vector_dot_inline(&across, &across) > ACROSS_LEAST_SQUARED) {
        __declspec(align(16)) Matrix projection;
        matrix_product(&projection, &camera_matrices.view,
                       &camera_matrices.plain_projection);
        Vector side;
        vector_cross_inline(&side, &across, &view);
        vector_normalize(&side, &side);
        Vector side_start;
        float half_width_start = beam->start.w;
        vector_scale(&side_start, &side, half_width_start);
        Vector side_end;
        float half_width_end = beam->end.w;
        vector_scale(&side_end, &side, half_width_end);
        Vector starts[2];
        Vector ends[2];
        vector_subtract(&starts[0], &beam->start, &side_start);
        vector_add(&starts[1], &beam->start, &side_start);
        vector_subtract(&ends[0], &beam->end, &side_end);
        vector_add(&ends[1], &beam->end, &side_end);
        if (!segment_on_screen(&starts[0], &ends[0], &projection) &&
            !segment_on_screen(&starts[1], &ends[1], &projection)) {
            piece->shown = 0;
        }
    }
}

void piece_beam_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        Beam *beam = piece->beam;
        beam->direction.x = beam->end.x - beam->start.x;
        beam->direction.y = 0.0F;
        beam->direction.z = beam->end.z - beam->start.z;
        vector_normalize(&beam->direction, &beam->direction);
        matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                    &piece->matrix);
        piece_matrices[stage_index * STAGE_PIECES + index]._41 =
            piece->position.x;
        piece_matrices[stage_index * STAGE_PIECES + index]._42 =
            piece->position.y;
        piece_matrices[stage_index * STAGE_PIECES + index]._43 =
            piece->position.z;
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        piece->kind = PIECE_BEAM;
        piece_beam_step(pieces, stage_index, index);
    }
}

// project both the camera and its target to this height
#define BEAM_VIEW_HEIGHT 1.0F
// glow is at least 1 - GLOW_EXTRA. looking back along the beam can add up to
// GLOW_EXTRA. the bonus falls off with the angle and the distances of the
// eye and target from the beam line, reaching zero at GLOW_REACH. distance
// from the beam's start also caps it, from 1 at GLOW_START_NEAR to 0 at
// GLOW_START_FAR
#define GLOW_EXTRA 0.4F
#define GLOW_REACH 2.0F
#define GLOW_START_NEAR 2.0F
#define GLOW_START_FAR 5.0F

void piece_beam_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    Beam *beam = piece->beam;
    // @hack redundant: the current matrix kept, which nothing here changes
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    Vector eye;
    Vector target;
    Vector look;
    Vector nearest;
    eye.x = camera.position.x;
    eye.y = BEAM_VIEW_HEIGHT;
    eye.z = camera.position.z;
    target.x = camera.target.x;
    target.y = BEAM_VIEW_HEIGHT;
    target.z = camera.target.z;
    vector_subtract(&look, &target, &eye);
    vector_normalize(&look, &look);
    float extra = 0.0F;
    float distance =
        vector_distance_to_line(&nearest, &beam->end, &beam->start, &eye);
    beam_sides_fade(beam, &eye, &nearest);
    float facing = vector_dot_inline(&beam->direction, &look);
    if (facing < 0.0F) {
        // @hack redundant: distance cannot be negative
        if (distance > GLOW_REACH) {
            distance = GLOW_REACH;
        } else if (distance < 0.0F) {
            distance = 0.0F;
        }
        float eye_near = (GLOW_REACH - distance) * (1.0F / GLOW_REACH);
        distance = vector_distance_to_line_inline(0, &beam->end, &beam->start,
                                                  &target);
        // @hack redundant: this distance held at 0 or above too
        if (distance > GLOW_REACH) {
            distance = GLOW_REACH;
        } else if (distance < 0.0F) {
            distance = 0.0F;
        }
        float limit =
            (((GLOW_REACH - distance) * (1.0F / GLOW_REACH)) * eye_near) *
            (0.0F - facing);
        distance = vector_distance(&eye, &beam->start);
        if (distance > GLOW_START_FAR) {
            distance = GLOW_START_FAR;
        } else if (distance < GLOW_START_NEAR) {
            distance = GLOW_START_NEAR;
        }
        float level = 1.0F - (distance - GLOW_START_NEAR) *
                                 (1.0F / (GLOW_START_FAR - GLOW_START_NEAR));
        if (level > limit) {
            level = limit;
        }
        if (level > 0.0F) {
            extra = level;
        }
        if (extra > GLOW_EXTRA) {
            extra = GLOW_EXTRA;
        }
    }
    beam->glow = extra + 1.0F - GLOW_EXTRA;
    piece_alphas[stage_index * STAGE_PIECES + index] = beam->side_alphas[0];
    matrix_load(&saved);
}

// fade the side facing the camera. point is the camera's position moved to
// BEAM_VIEW_HEIGHT, and foot is its projection onto the beam line
void beam_sides_fade(Beam *beam, const Vector *point, const Vector *foot)
{
    float side;
    float run = beam->start.x - beam->end.x;
    if (run != 0.0F) {
        float slope = (beam->start.z - beam->end.z) / run;
        side = point->z - slope * (point->x - beam->end.x) - beam->end.z;
    } else {
        side = point->x - beam->start.x;
    }
    float distance = vector_distance(foot, point);
    if (side > 0.0F) {
        if (beam->radius > distance) {
            beam->side_alphas[1] = 1.0F - distance / beam->radius;
        } else if (beam->radius * 2.0F > distance) {
            beam->side_alphas[1] = (distance - beam->radius) / beam->radius;
        } else {
            beam->side_alphas[1] = 1.0F;
        }
        beam->side_alphas[0] = 1.0F;
    } else {
        if (beam->radius > distance) {
            beam->side_alphas[0] = 1.0F - distance / beam->radius;
        } else if (beam->radius * 2.0F > distance) {
            beam->side_alphas[0] = (distance - beam->radius) / beam->radius;
        } else {
            beam->side_alphas[0] = 1.0F;
        }
        beam->side_alphas[1] = 1.0F;
    }
}

void piece_beam_side_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        int slot = stage_index * STAGE_PIECES + index;
        matrix_copy(&piece_matrices[slot], &piece->matrix);
        piece_matrices[slot]._41 = piece->position.x;
        piece_matrices[slot]._42 = piece->position.y;
        piece_matrices[slot]._43 = piece->position.z;
        piece_alphas[slot] = 1.0F;
        piece->kind = PIECE_BEAM_SIDE;
        piece_beam_side_step(pieces, stage_index, index);
    }
}

void piece_beam_side_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        piece_alphas[stage_index * STAGE_PIECES + index] =
            piece->beam->side_alphas[1];
    }
}

void piece_beam_glow_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        int slot = stage_index * STAGE_PIECES + index;
        matrix_copy(&piece_matrices[slot], &piece->matrix);
        piece_matrices[slot]._41 = piece->position.x;
        piece_matrices[slot]._42 = piece->position.y;
        piece_matrices[slot]._43 = piece->position.z;
        piece_alphas[slot] = 1.0F;
        piece->kind = PIECE_BEAM_GLOW;
        piece_beam_glow_step(pieces, stage_index, index);
    }
}

void piece_beam_glow_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        piece_alphas[stage_index * STAGE_PIECES + index] = piece->beam->glow;
    }
}
