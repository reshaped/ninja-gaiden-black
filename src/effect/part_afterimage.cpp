// the part after-images

#include "character/query.h"
#include "effect/afterimage.h"
#include "game/play.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define PART_AFTERIMAGES 34

// the last count places of one part, newest first round a ring
struct PartAfterimage {
    unsigned char used;
    unsigned char part;
    unsigned char copies;
    unsigned char count; // of places, PART_AFTERIMAGE_PLACES at most
    unsigned char newest; // the index of the newest place
    unsigned char held; // the places kept so far, up to count
    signed char fade; // the steps left of the fade, or -1 before it
    signed char fade_total;
    unsigned char skip_fade; // 1 to hold back the next fade
    unsigned char unk_9; // unused argument to set_ease
    unsigned char ease; // an AFTERIMAGE_EASE_ curve
    char pad_b;
    Unit *unit;
    Vector positions[PART_AFTERIMAGE_PLACES]; // unit position by sample
    Vector part_points[PART_AFTERIMAGE_PLACES]; // nothing reads these
    Matrix part_matrices[PART_AFTERIMAGE_PLACES];
    Matrix matrices[PART_AFTERIMAGE_PLACES]; // the unit's matrices[0]
};

static inline void part_afterimage_free(PartAfterimage *slot)
{
    slot->used = 0;
    slot->unk_9 = 0;
    slot->ease = AFTERIMAGE_EASE_LINEAR;
    slot->unit = 0;
}

PartAfterimage part_afterimages[PART_AFTERIMAGES];

void part_afterimages_reset(void)
{
    PartAfterimage *slot = part_afterimages;
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        slot->used = 0;
        slot->unit = 0;
        slot->count = 0;
        slot->copies = 0;
        slot->newest = PART_AFTERIMAGE_PLACES - 1;
        slot->fade = -1;
        slot->fade_total = -1;
        slot->skip_fade = 0;
        slot->unk_9 = 0;
        slot->ease = AFTERIMAGE_EASE_LINEAR;
    }
}

void part_afterimages_step(void)
{
    if (world_paused) {
        return;
    }
    PartAfterimage *slot = part_afterimages;
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        if (!slot->used) {
            continue;
        }
        Unit *unit = slot->unit;
        // unit_afterimage_slot tracks the unit's frozen or posed after-image.
        // the step for that after-image frees it under the same two conditions
        if (!unit->model) {
            unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
            slot->fade = -1;
            slot->fade_total = -1;
            part_afterimage_free(slot);
        } else if (unit->family == UNIT_CHARACTER &&
                   unit_blow_just_taken(unit)) {
            unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
            slot->fade = -1;
            slot->fade_total = -1;
            part_afterimage_free(slot);
        } else if (slot->fade < 0) {
            slot->newest = (slot->newest + slot->count - 1) % slot->count;
            floats3_copy(&slot->part_points[slot->newest].x,
                         &unit->points[slot->part].x);
            matrix_copy(&slot->part_matrices[slot->newest],
                        &slot->unit->matrices[UNIT_OWN_MATRICES + slot->part]);
            matrix_copy(&slot->matrices[slot->newest],
                        &slot->unit->matrices[0]);
            floats3_copy(&slot->positions[slot->newest].x,
                         slot->unit->position);
            if (slot->held < slot->count) {
                slot->held++;
            }
        } else if (slot->fade > 0) {
            slot->fade--;
        } else {
            part_afterimage_free(slot);
        }
    }
}

int part_afterimage_start(Unit *unit, int copies, unsigned int count, int part)
{
    PartAfterimage *slot = part_afterimages;
    int result = AFTERIMAGE_NONE;
    if (!copies) {
        return AFTERIMAGE_NONE;
    }
    if (!count) {
        return AFTERIMAGE_NONE;
    }
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        if (!slot->used) {
            // @bug logic: reusing a slot with skip_fade set skips the first
            // fade of the new after-image
            slot->used = 1;
            slot->unit = unit;
            slot->copies = copies;
            if (count > PART_AFTERIMAGE_PLACES) {
                slot->count = PART_AFTERIMAGE_PLACES;
            } else {
                slot->count = count;
            }
            slot->part = part;
            // @bug logic: newest uses the original count. above the limit, a
            // count that is not a multiple of PART_AFTERIMAGE_PLACES puts the
            // write index out of step with the draw. copies can blend toward
            // empty slots until the ring fills
            slot->newest = count;
            slot->held = 0;
            slot->fade = -1;
            result = slot - part_afterimages;
            break;
        }
    }
    return result;
}

int part_afterimage_fade(Unit *unit, int part, int steps)
{
    int result = 0;
    PartAfterimage *slot = part_afterimages;
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        if (slot->unit == unit && slot->part == part) {
            if (slot->fade < 0 && !slot->skip_fade) {
                slot->fade = steps;
                slot->fade_total = steps;
                result = 1;
            }
            // @hack redundant: skip_fade tested before it is cleared
            if (slot->skip_fade) {
                slot->skip_fade = 0;
            }
            break;
        }
    }
    return result;
}

int part_afterimage_skip_fade(Unit *unit, int part)
{
    int result = 0;
    PartAfterimage *slot = part_afterimages;
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        if (slot->unit == unit && slot->part == part) {
            slot->skip_fade = 1;
            result = 1;
            break;
        }
    }
    return result;
}

// a glowing copy's own alpha is in its pass states. this one, below 1, has
// mesh_queue sort it with the transparent draws
#define GLOWING_ALPHA 0.999F
// how much each copy outgrows the last, at half a turn from the camera
#define PART_AFTERIMAGE_GROWTH 0.035F

int part_afterimage_queue(int part, Unit *unit, int mesh)
{
    int result = 0;
    PartAfterimage *slot = part_afterimages;
    int glows = 0;
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        if (slot->unit == unit && slot->used && part == slot->part) {
            result = 1;
            float scale = 1.0F;
            if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_RYU) {
                glows = 1;
            } else if (unit->family == UNIT_ITEM &&
                       unit->kind == ITEM_FU_SYURI) {
                glows = 1;
            } else if (unit->family == UNIT_CHARACTER &&
                       unit->kind == CHAR_DOKU) {
                glows = 1;
            } else if (unit->family == UNIT_CHARACTER &&
                       unit->kind == CHAR_CAT) {
                glows = 1;
            } else if (unit->family == UNIT_CHARACTER &&
                       unit->kind == CHAR_G_CAT) {
                glows = 1;
            } else if (unit->family == UNIT_ITEM &&
                       unit->kind == ITEM_FU_SYU2) {
                glows = 1;
            } else if (unit->family == UNIT_ITEM &&
                       unit->kind == ITEM_E_FU_SYU) {
                glows = 1;
            } else if (unit->family == UNIT_CHARACTER &&
                       unit->kind == CHAR_E_RYU) {
                glows = 1;
            }
            float factor = matrix_turned_from_camera_scale(
                &unit->matrices[0], PART_AFTERIMAGE_GROWTH);
            matrix_stack_push();
            for (int copy = 1; copy <= slot->copies; copy++) {
                scale *= factor;
                // space copies evenly over held intervals behind the newest
                // sample. t interpolates from the newer sample to the older one
                //
                // @bug logic: the oldest sample is only held - 1 intervals
                // back. a copy past it blends from the oldest sample toward the
                // newest, and the last copy reaches the newest. the place 0
                // check skips these copies until the ring fills
                float place =
                    (float)slot->held * (float)copy / (float)slot->copies;
                int back = float_to_int(place);
                float t = place - (float)back;
                if (t == 0.0F) {
                    back--;
                    t = 1.0F;
                }
                int newer = (slot->newest + back) % slot->count;
                int older = (newer + 1) % slot->count;
                // the ring fills from the end down, so place 0 comes last
                if (older == 0 && slot->held < slot->count) {
                    continue;
                }
                __declspec(align(16)) Matrix whole;
                __declspec(align(16)) Matrix part_matrix;
                matrix_blend(&whole, &slot->matrices[newer],
                             &slot->matrices[older], t);
                matrix_blend(&part_matrix, &slot->part_matrices[newer],
                             &slot->part_matrices[older], t);
                // @bug logic: the position blend uses older twice instead of
                // newer and older. each copy appears at slot->positions[older]
                float x = slot->positions[older].x * (1.0F - t) +
                          slot->positions[older].x * t;
                float y = slot->positions[older].y * (1.0F - t) +
                          slot->positions[older].y * t;
                float z = slot->positions[older].z * (1.0F - t) +
                          slot->positions[older].z * t;
                matrix_load(&whole);
                matrix_current.m[12] = x;
                matrix_current.m[13] = y;
                matrix_current.m[14] = z;
                matrix_scale(scale, scale, scale);
                matrix_product(&matrix_current, &part_matrix, &matrix_current);
                float alpha = 1.0F - (float)copy / ((float)slot->copies + 1.0F);
                if (slot->fade >= 0) {
                    alpha *= afterimage_ease(slot->ease, 0, slot->fade_total,
                                             slot->fade);
                }
                if (glows) {
                    mesh_queue(
                        unit->model, pass_states_afterimage_queue(0, alpha),
                        mesh, &matrix_current, GLOWING_ALPHA, DRAW_GROUP_FRAME);
                } else {
                    mesh_queue(unit->model, 0, mesh, &matrix_current, alpha,
                               DRAW_GROUP_FRAME);
                }
            }
            matrix_stack_pop();
            break;
        }
    }
    return result;
}

int part_afterimage_set_ease(Unit *unit, int part, int unused, int ease)
{
    int result = 0;
    PartAfterimage *slot = part_afterimages;
    for (int i = 0; i < PART_AFTERIMAGES; i++, slot++) {
        if (slot->unit == unit && slot->part == part) {
            slot->unk_9 = unused;
            slot->ease = ease;
            result = 1;
            break;
        }
    }
    return result;
}
