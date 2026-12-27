// the player's position selects the current for all units in the water.
// inside the box everyone gets the same push. outside it each unit drifts
// away from a fixed point

#include <xmmintrin.h>
#include "game/data_file.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "stage/ids.h"
#include "stage/push.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "unit/unit.h"

// map coordinates
struct PushBox {
    Vector centre; // source of the radial current
    Vector size;
    Vector corner;
    Vector push;
};

PushBox ssato_05_box = {
#include "stage/push/ssato_05_box.inc"
};

// zero-initialized and never written, so the box stays axis-aligned
float ssato_05_box_turn[3];

// full strength through distance 5, then a quadratic falloff to 10% at 15.
// cut off at 30. height counts toward distance even though the final push is
// horizontal
#define PUSH_REACH 30.0F
#define PUSH_FALL_START 5.0F
#define PUSH_FALL_END 15.0F
#define PUSH_LEAST_SHARE 0.1F
#define PUSH_LENGTH 0.0965F

int ssato_05_box_push(Vector *push, const float *point, int move_case)
{
    if (!push || !point) {
        return 0;
    }
    push->x = 0.0F;
    push->y = 0.0F;
    push->z = 0.0F;
    matrix_push(&map_frames[map_frame_current].from_world);
    struct {
        Vector away;
        Vector player;
        Vector local;
    } space;
    point_transform_inline(&space.local.x, point, &matrix_current);
    matrix_pop(1);
    Stage *stage = stages;
    for (int i = 0; i < STAGES; i++, stage++) {
        if (!stage->used) {
            continue;
        }
        int count = 0;
        if (DATA_FILE) {
            int offset = DATA_FILE->stage_rows_added;
            if (offset) {
                char *cursor = (char *)DATA_FILE;
                cursor += offset;
                count = *(int *)cursor;
            }
        }
        unsigned int id = stage->id;
        if (count + STAGE_IDS > id && id == STG_SSATO_05 &&
            (move_case == PUSH_CASE_UNDERWATER ||
             move_case == PUSH_CASE_AFLOAT)) {
            point_transform(&space.player.x, units[0].position,
                            &map_frames[map_frame_current].from_world);
            __declspec(align(16)) Matrix box;
            // @hack redundant: the outer condition already checks the stage ID
            if (id == STG_SSATO_05) {
                matrix_base_get(&box);
            }
            matrix_translate_xyz_in(ssato_05_box.size.x * -0.5F,
                                    ssato_05_box.size.y * -0.5F,
                                    ssato_05_box.size.z * -0.5F, &box);
            matrix_rotate_z_angle_in(
                &box, angle_from_degrees_negated(ssato_05_box_turn[2]));
            matrix_rotate_x_angle_in(
                &box, angle_from_degrees_negated(ssato_05_box_turn[0]));
            matrix_rotate_y_angle_in(
                &box, angle_from_degrees_negated(ssato_05_box_turn[1]));
            matrix_translate_xyz_in(-ssato_05_box.corner.x,
                                    -ssato_05_box.corner.y,
                                    -ssato_05_box.corner.z, &box);
            // measure from the centre along the box's local axes
            point_transform(&space.player.x, &space.player.x, &box);
            // @hack spelling: both branches give space.player.x
            float x = push == &ssato_05_box.push
                          ? space.player.x
                          : -(true ? -space.player.x : 0.0F);
            // @hack redundant: nothing reads space.player.x after this store
            if (x < 0.0F) {
                x = -x;
                space.player.x = x;
            }
            if (space.player.y < 0.0F) {
                space.player.y = -space.player.y;
            }
            if (space.player.z < 0.0F) {
                space.player.z = -space.player.z;
            }
            // @hack redundant: write barrier between the SSE constant and
            // comparisons
            __m128 half = _mm_set_ss(0.5F);
            _WriteBarrier();
            const float &width = +ssato_05_box.size.x;
            if (_mm_comige_ss(_mm_mul_ss(_mm_set_ss(width), half),
                              _mm_set_ss(x)) &&
                _mm_comige_ss(_mm_mul_ss(_mm_set_ss(ssato_05_box.size.y), half),
                              _mm_set_ss(space.player.y)) &&
                _mm_comige_ss(_mm_mul_ss(_mm_set_ss(ssato_05_box.size.z), half),
                              _mm_set_ss(space.player.z))) {
                push->x += ssato_05_box.push.x;
                push->y += ssato_05_box.push.y;
                push->z += ssato_05_box.push.z;
                return 1;
            }
            space.away.x = space.local.x - ssato_05_box.centre.x;
            space.away.y = space.local.y - ssato_05_box.centre.y;
            space.away.z = space.local.z - ssato_05_box.centre.z;
            float distance = vector_length(&space.away);
            if (distance < PUSH_REACH) {
                float share;
                if (distance >= PUSH_FALL_END) {
                    share = PUSH_LEAST_SHARE;
                } else {
                    share = (PUSH_FALL_END - distance) *
                            (1.0F / (PUSH_FALL_END - PUSH_FALL_START));
                    share =
                        level_clamp(share * share * (1.0F - PUSH_LEAST_SHARE) +
                                    PUSH_LEAST_SHARE);
                }
                vector_set_length(&space.away, &space.away,
                                  share * PUSH_LENGTH);
                // @bug logic: every non-NaN y passes at least one test. even
                // underwater the current has no vertical component
                if (move_case == PUSH_CASE_AFLOAT || space.away.y > -0.05F ||
                    space.away.y < 0.0F) {
                    space.away.y = 0.0F;
                }
                push->x += space.away.x;
                push->y += space.away.y;
                push->z += space.away.z;
                // @bug logic: from_world rotates the map-space push backwards.
                // only zero and half turns give the same result as to_world
                matrix_push(&map_frames[map_frame_current].from_world);
                matrix_current_transform_direction(&push->x, &push->x);
                matrix_pop(1);
            }
            return 1;
        }
    }
    return 0;
}
