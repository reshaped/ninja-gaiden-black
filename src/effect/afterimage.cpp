// the frozen and the posed after-images

#include "camera/view.h"
#include "character/query.h"
#include "effect/afterimage.h"
#include "game/play.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define FROZEN_AFTERIMAGES 4
#define POSED_AFTERIMAGES 4

// shared ring of recorded positions for frozen and posed after-images
struct AfterimageHead {
    unsigned char used;
    unsigned char count; // of places, AFTERIMAGE_PLACES at most
    signed char wait; // steps until a place is kept, or -1 for never
    signed char wait_reset; // reload wait after each sample
    unsigned char held; // the places kept so far, up to count
    // next write slot. once full, this is the oldest sample
    unsigned char next;
    signed char fade; // the steps left of the fade, or -1 before it
    signed char fade_total;
    unsigned char skip_fade; // 1 to hold back the next fade
    unsigned char mode; // an AFTERIMAGE_RECORD_ mode
    unsigned char unk_a; // unused argument to set_ease
    unsigned char ease; // an AFTERIMAGE_EASE_ curve
    Unit *unit;
};

// all copies use the starting pose. shift each by the change in the focus
// part's offset from the unit
struct FrozenAfterimage {
    AfterimageHead head;
    Vector start_offset; // from the focus part to the unit, at the start
    Vector points[AFTERIMAGE_PLACES]; // by place, the unit's position
    Vector offsets[AFTERIMAGE_PLACES]; // unit to focus part
    Matrix matrices[AFTERIMAGE_PLACES]; // and the unit's matrices[0]
    // parent matrices at the initial pose, in MESH_COMMAND_AFTERIMAGES mesh
    // order starting at tilt_mesh_first
    Matrix parts[UNIT_PARTS];
};

struct PosedAfterimage {
    AfterimageHead head;
    Vector points[AFTERIMAGE_PLACES]; // by place, the unit's position
    Matrix matrices[AFTERIMAGE_PLACES]; // and its matrices[0]
    // posed_afterimage_record indexes by part. posed_afterimage_keep uses the
    // mesh order of FrozenAfterimage.parts
    Matrix parts[AFTERIMAGE_PLACES][UNIT_PARTS];
};

FrozenAfterimage frozen_afterimages[FROZEN_AFTERIMAGES];

PosedAfterimage posed_afterimages[POSED_AFTERIMAGES];

unsigned char unit_afterimage_slot[UNITS];

static inline void afterimage_head_reset(AfterimageHead *head)
{
    head->used = 0;
    head->unit = 0;
    head->count = 0;
    head->wait = 0;
    head->wait_reset = 0;
    head->held = 0;
    head->next = 0;
    head->fade = -1;
    head->fade_total = -1;
    head->skip_fade = 0;
    head->mode = AFTERIMAGE_RECORD_THROUGH_FADE;
    head->unk_a = 0;
    head->ease = AFTERIMAGE_EASE_LINEAR;
}

// @bug logic: this leaves skip_fade set, and neither start clears it. the next
// after-image in this slot can inherit a skipped fade
static inline void afterimage_head_free(AfterimageHead *head)
{
    head->used = 0;
    head->unit = 0;
    head->fade = -1;
    head->mode = AFTERIMAGE_RECORD_THROUGH_FADE;
    head->unk_a = 0;
    head->ease = AFTERIMAGE_EASE_LINEAR;
}

static inline void afterimage_head_advance(AfterimageHead *head)
{
    head->wait = head->wait_reset;
    if (head->held < head->count) {
        head->held++;
    }
    head->next = (head->next + 1) % head->count;
}

// @hack link: __forceinline rather than inline holds the code of
// frozen_afterimage_record and frozen_afterimages_step in place
static __forceinline void frozen_afterimage_keep(FrozenAfterimage *slot,
                                                 Model *model)
{
    short focus = model_tree_entry_inline(model, PART_TREE_FOCUS)->children[0];
    floats3_copy(&slot->points[slot->head.next].x, slot->head.unit->position);
    floats3_subtract(&slot->offsets[slot->head.next].x,
                     &slot->head.unit->points[focus].x,
                     slot->head.unit->position);
    matrix_copy(&slot->matrices[slot->head.next],
                &slot->head.unit->matrices[0]);
    afterimage_head_advance(&slot->head);
}

// @hack link: posed_afterimages_step relies on __forceinline, rather than
// inline, to hold its code in place
static __forceinline void posed_afterimage_keep(PosedAfterimage *slot,
                                                Model *model)
{
    int kept = 0;
    int first = model_file_info(model->file)->tilt_mesh_first;
    int meshes = model_file_info(model->file)->tilt_mesh_count;
    for (int i = 0; i < meshes; i++) {
        // @hack spelling: each pass rereads unit and reaches the model through
        // unit->model. a single read of unit before the loop, and model itself,
        // cover every pass
        Unit *unit = slot->head.unit;
        if (model_node_first(unit->model, first + i)->mesh->command.kind ==
            MESH_COMMAND_AFTERIMAGES) {
            PartTreeEntry *entry =
                model_tree_entry_inline(unit->model, first + i);
            matrix_copy(&slot->parts[slot->head.next][kept++],
                        &unit->matrices[UNIT_OWN_MATRICES + entry->parent]);
        }
    }
    floats3_copy(&slot->points[slot->head.next].x, slot->head.unit->position);
    matrix_copy(&slot->matrices[slot->head.next],
                &slot->head.unit->matrices[0]);
    afterimage_head_advance(&slot->head);
}

void unit_afterimages_reset(void)
{
    int i;
    FrozenAfterimage *frozen = frozen_afterimages;
    for (i = 0; i < FROZEN_AFTERIMAGES; i++, frozen++) {
        afterimage_head_reset(&frozen->head);
    }
    PosedAfterimage *posed = posed_afterimages;
    for (i = 0; i < POSED_AFTERIMAGES; i++, posed++) {
        afterimage_head_reset(&posed->head);
    }
}

int frozen_afterimage_start(Unit *unit, unsigned char count, int each_step,
                            unsigned char mode)
{
    int result = AFTERIMAGE_NONE;
    if (world_paused) {
        return AFTERIMAGE_NONE;
    }
    if (!count) {
        return AFTERIMAGE_NONE;
    }
    FrozenAfterimage *slot = frozen_afterimages;
    for (int i = 0; i < FROZEN_AFTERIMAGES; i++, slot++) {
        if (slot->head.used && slot->head.unit == unit) {
            slot->head.used = 0;
            slot->head.unit = 0;
        }
    }
    slot = frozen_afterimages;
    for (int i = 0; i < FROZEN_AFTERIMAGES; i++, slot++) {
        if (!slot->head.used) {
            int focus = model_tree_entry_inline(unit->model, PART_TREE_FOCUS)
                            ->children[0];
            slot->head.used = 1;
            slot->head.unit = unit;
            slot->head.count = count;
            slot->head.held = 0;
            slot->head.wait_reset = slot->head.wait = each_step ? 0 : -1;
            slot->head.next = 0;
            slot->head.fade = -1;
            slot->head.mode = mode;
            int kept = 0;
            int first = model_file_info(unit->model->file)->tilt_mesh_first;
            int meshes = model_file_info(unit->model->file)->tilt_mesh_count;
            for (int j = 0; j < meshes; j++) {
                if (model_node_first(unit->model, first + j)
                        ->mesh->command.kind == MESH_COMMAND_AFTERIMAGES) {
                    PartTreeEntry *entry =
                        model_tree_entry_inline(unit->model, first + j);
                    matrix_copy(
                        &slot->parts[kept++],
                        &unit->matrices[UNIT_OWN_MATRICES + entry->parent]);
                }
            }
            floats3_subtract(&slot->start_offset.x, unit->position,
                             &unit->points[focus].x);
            result = slot - frozen_afterimages;
            break;
        }
    }
    return result;
}

int frozen_afterimage_fade(Unit *unit, char steps)
{
    int result = 0;
    FrozenAfterimage *slot = frozen_afterimages;
    if (world_paused) {
        return 0;
    }
    for (int i = 0; i < FROZEN_AFTERIMAGES; i++, slot++) {
        if (slot->head.unit == unit) {
            if (slot->head.fade < 0 && !slot->head.skip_fade) {
                slot->head.fade = steps;
                slot->head.fade_total = steps;
                result = 1;
            }
            // @hack redundant: skip_fade tested before it is cleared
            if (slot->head.skip_fade) {
                slot->head.skip_fade = 0;
            }
            break;
        }
    }
    return result;
}

int frozen_afterimage_record(Unit *unit)
{
    int result = 0;
    FrozenAfterimage *slot = frozen_afterimages;
    for (int i = 0; i < FROZEN_AFTERIMAGES; slot++, i++) {
        if (slot->head.unit == unit && slot->head.used) {
            result = 1;
            frozen_afterimage_keep(slot, slot->head.unit->model);
            break;
        }
    }
    return result;
}

int frozen_afterimage_skip_fade(Unit *unit)
{
    int result = 0;
    FrozenAfterimage *slot = frozen_afterimages;
    for (int i = 0; i < FROZEN_AFTERIMAGES; slot++, i++) {
        if (slot->head.unit == unit && slot->head.used) {
            result = 1;
            slot->head.skip_fade = 1;
            break;
        }
    }
    return result;
}

void frozen_afterimages_step(void)
{
    FrozenAfterimage *slot = frozen_afterimages;
    for (int i = 0; i < FROZEN_AFTERIMAGES; i++, slot++) {
        if (!slot->head.used) {
            continue;
        }
        Unit *unit = slot->head.unit;
        Model *model = unit->model;
        Unit *struck = 0; // free when this unit is hit
        if (!model) {
            unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
            afterimage_head_free(&slot->head);
            continue;
        }
        if (unit->family == UNIT_CHARACTER) {
            struck = unit;
        } else if (unit->family == UNIT_ITEM && unit->carrier != UNIT_NONE) {
            struck = &units[unit->carrier];
        }
        if (unit_blow_just_taken(struck)) {
            unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
            slot->head.fade_total = -1;
            afterimage_head_free(&slot->head);
        } else {
            switch (slot->head.mode) {
            case AFTERIMAGE_RECORD_UNTIL_FADE:
                if (slot->head.fade < 0) {
                    if (slot->head.wait == 0) {
                        frozen_afterimage_keep(slot, model);
                    } else if (slot->head.wait > 0) {
                        slot->head.wait--;
                    }
                } else if (slot->head.fade > 0) {
                    slot->head.fade--;
                } else {
                    unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
                    afterimage_head_free(&slot->head);
                }
                break;
            case AFTERIMAGE_RECORD_THROUGH_FADE:
                if (slot->head.fade != 0) {
                    if (slot->head.wait == 0) {
                        frozen_afterimage_keep(slot, model);
                    } else if (slot->head.wait > 0) {
                        slot->head.wait--;
                    }
                    if (slot->head.fade > 0) {
                        slot->head.fade--;
                    }
                } else {
                    unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
                    afterimage_head_free(&slot->head);
                }
                break;
            }
        }
    }
}

#define LONE_PLACE_ALPHA 0.5F // of a lone place, where count is above 1
#define FULL_RING_SCALE 0.9999F // alpha factor once the ring fills

// the alpha of the copy at a place: 0 for the oldest, rising evenly to the
// newest. the unit's own alpha doesn't count
//
// @bug logic: a lone place that fills a ring of 1 is the oldest too, and takes
// 0, so an after-image with a count of 1 never shows
static inline float afterimage_place_alpha(const AfterimageHead *head,
                                           int place)
{
    if (head->held < head->count) {
        if (head->held != 1) {
            return (float)place / (float)head->held;
        }
        return LONE_PLACE_ALPHA;
    }
    if (place < head->next) {
        return (float)(head->count - head->next + place) / (float)head->count *
               FULL_RING_SCALE;
    }
    return (float)(place - head->next) / (float)head->count * FULL_RING_SCALE;
}

int frozen_afterimage_queue(int part, int index, Unit *unit, int mesh)
{
    FrozenAfterimage *slot = &frozen_afterimages[index];
    int glows = 0;
    int result = 0;
    Unit *owner = slot->head.unit;
    if (owner == unit && slot->head.used) {
        result = 1;
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_RYU) {
            glows = 1;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_FU_SYURI) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_DOKU) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_CAT) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_G_CAT) {
            glows = 1;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_FU_SYU2) {
            glows = 1;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_E_FU_SYU) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_E_RYU) {
            glows = 1;
        }
        Vector origin;
        origin.x = matrix_current.m[12];
        origin.y = matrix_current.m[13];
        origin.z = matrix_current.m[14];
        matrix_stack_push();
        for (int i = 0; i < slot->head.held; i++) {
            PassStates *states = 0;
            matrix_load_at(&slot->matrices[i], &origin.x);
            floats3_copy(&matrix_current.m[12], &slot->points[i].x);
            Vector offset;
            vector_add(&offset, &slot->offsets[i], &slot->start_offset);
            // @bug logic: offset is in world space. matrix_translate applies it
            // in the recorded local axes, displacing a turned unit's copy in
            // the wrong direction
            matrix_translate(&offset.x);
            matrix_product(&matrix_current, &slot->parts[part],
                           &matrix_current);
            // @hack spelling: afterimage_place_alpha written out, not called
            float alpha;
            unsigned char held = slot->head.held;
            if (held < slot->head.count) {
                if (held != 1) {
                    alpha = (float)i / (float)held;
                } else {
                    alpha = LONE_PLACE_ALPHA;
                }
            } else {
                // @bug logic: a full ring with count 1 always gives alpha 0
                if (i < slot->head.next) {
                    alpha = (float)(slot->head.count - slot->head.next + i) /
                            (float)slot->head.count * FULL_RING_SCALE;
                } else {
                    alpha = (float)(i - slot->head.next) /
                            (float)slot->head.count * FULL_RING_SCALE;
                }
            }
            // @hack spelling: each arm queues the glow. one call after the test
            // covers both
            signed char fade = slot->head.fade;
            if (fade < 0) {
                if (glows) {
                    states = pass_states_afterimage_queue(0, alpha);
                }
            } else {
                unsigned char curve = slot->head.ease;
                signed char total = slot->head.fade_total;
                float eased = afterimage_ease(curve, 0, total, fade);
                alpha *= eased;
                if (glows) {
                    states = pass_states_afterimage_queue(0, alpha);
                }
            }
            mesh_queue(unit->model, states, mesh, &matrix_current, alpha,
                       DRAW_GROUP_FRAME);
        }
        matrix_stack_pop();
    }
    return result;
}

int frozen_afterimage_set_ease(Unit *unit, int unused, int ease)
{
    int result = 0;
    FrozenAfterimage *slot = frozen_afterimages;
    for (int i = 0; i < FROZEN_AFTERIMAGES; slot++, i++) {
        if (slot->head.unit == unit && slot->head.used) {
            result = 1;
            slot->head.unk_a = unused;
            slot->head.ease = ease;
            break;
        }
    }
    return result;
}

int posed_afterimage_start(Unit *unit, unsigned char count, int each_step,
                           unsigned char mode)
{
    int result = AFTERIMAGE_NONE;
    if (world_paused) {
        return AFTERIMAGE_NONE;
    }
    if (!count) {
        return AFTERIMAGE_NONE;
    }
    PosedAfterimage *slot = posed_afterimages;
    for (int i = 0; i < POSED_AFTERIMAGES; i++, slot++) {
        if (slot->head.used && slot->head.unit == unit) {
            slot->head.used = 0;
            slot->head.unit = 0;
        }
    }
    slot = posed_afterimages;
    for (int i = 0; i < POSED_AFTERIMAGES; i++, slot++) {
        if (!slot->head.used) {
            slot->head.used = 1;
            slot->head.unit = unit;
            slot->head.count = count;
            slot->head.held = 0;
            slot->head.wait_reset = slot->head.wait = each_step ? 0 : -1;
            slot->head.next = 0;
            slot->head.fade = -1;
            slot->head.mode = mode;
            result = slot - posed_afterimages;
            break;
        }
    }
    return result;
}

int posed_afterimage_fade(Unit *unit, char steps)
{
    int result = 0;
    PosedAfterimage *slot = posed_afterimages;
    if (world_paused) {
        return 0;
    }
    for (int i = 0; i < POSED_AFTERIMAGES; i++, slot++) {
        if (slot->head.unit == unit) {
            if (slot->head.fade < 0 && !slot->head.skip_fade) {
                slot->head.fade = steps;
                slot->head.fade_total = steps;
                result = 1;
            }
            // @hack redundant: skip_fade tested before it is cleared
            if (slot->head.skip_fade) {
                slot->head.skip_fade = 0;
            }
            break;
        }
    }
    return result;
}

int posed_afterimage_record(Unit *unit)
{
    int result = 0;
    PosedAfterimage *slot = posed_afterimages;
    for (int i = 0; i < POSED_AFTERIMAGES; slot++, i++) {
        if (slot->head.unit == unit && slot->head.used) {
            ModelFile *file = slot->head.unit->model->file;
            int parts = model_file_info(file)->part_count;
            // @bug logic: explicit recording stores each part matrix by part
            // index. automatic recording stores the parent matrix of each
            // mesh's part by mesh index. the queue always reads by part index,
            // so the same mesh can draw with two different parts' transforms
            for (int j = 0; j < parts; j++) {
                matrix_copy(&slot->parts[slot->head.next][j],
                            &slot->head.unit->matrices[UNIT_OWN_MATRICES + j]);
            }
            floats3_copy(&slot->points[slot->head.next].x,
                         slot->head.unit->position);
            matrix_copy(&slot->matrices[slot->head.next],
                        &slot->head.unit->matrices[0]);
            afterimage_head_advance(&slot->head);
            result = 1;
            break;
        }
    }
    return result;
}

int posed_afterimage_skip_fade(Unit *unit)
{
    int result = 0;
    PosedAfterimage *slot = posed_afterimages;
    for (int i = 0; i < POSED_AFTERIMAGES; slot++, i++) {
        if (slot->head.unit == unit && slot->head.used) {
            result = 1;
            slot->head.skip_fade = 1;
            break;
        }
    }
    return result;
}

void posed_afterimages_step(void)
{
    PosedAfterimage *slot = posed_afterimages;
    for (int i = 0; i < POSED_AFTERIMAGES; i++, slot++) {
        if (!slot->head.used) {
            continue;
        }
        Unit *unit = slot->head.unit;
        Model *model = unit->model;
        Unit *struck = 0;
        if (!model) {
            unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
            afterimage_head_free(&slot->head);
            continue;
        }
        unsigned char family = unit->family;
        if (family == UNIT_CHARACTER) {
            struck = unit;
        } else if (family == UNIT_ITEM && unit->carrier != UNIT_NONE) {
            struck = &units[unit->carrier];
        }
        if (unit_blow_just_taken(struck)) {
            unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
            slot->head.fade_total = -1;
            afterimage_head_free(&slot->head);
        } else {
            unsigned char mode = slot->head.mode;
            switch (mode) {
            case AFTERIMAGE_RECORD_UNTIL_FADE: {
                signed char fade = slot->head.fade;
                if (fade < 0) {
                    signed char wait = slot->head.wait;
                    if (wait == 0) {
                        posed_afterimage_keep(slot, model);
                    } else if (wait > 0) {
                        slot->head.wait--;
                    }
                } else if (fade > 0) {
                    slot->head.fade--;
                } else {
                    unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
                    afterimage_head_free(&slot->head);
                }
                break;
            }
            case AFTERIMAGE_RECORD_THROUGH_FADE:
                if (slot->head.fade != 0) {
                    signed char wait = slot->head.wait;
                    if (wait == 0) {
                        posed_afterimage_keep(slot, model);
                    } else if (wait > 0) {
                        slot->head.wait--;
                    }
                    if (slot->head.fade > 0) {
                        slot->head.fade--;
                    }
                } else {
                    unit_afterimage_slot[unit - units] = AFTERIMAGE_NONE;
                    afterimage_head_free(&slot->head);
                }
                break;
            }
        }
    }
}

// how much each copy outgrows the last, at half a turn from the camera
#define POSED_AFTERIMAGE_GROWTH 0.035F
#define FU_SYURI_ALPHA 0.4F // scales the alpha of the three FU_SYURI items

int posed_afterimage_queue(Unit *unit, int mesh, int part, int index)
{
    PosedAfterimage *slot = &posed_afterimages[index];
    int glows = 0;
    int result = 0;
    if (slot->head.unit == unit && slot->head.used) {
        result = 1;
        if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_RYU) {
            glows = 1;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_FU_SYURI) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_DOKU) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_CAT) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_G_CAT) {
            glows = 1;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_FU_SYU2) {
            glows = 1;
        } else if (unit->family == UNIT_ITEM && unit->kind == ITEM_E_FU_SYU) {
            glows = 1;
        } else if (unit->family == UNIT_CHARACTER && unit->kind == CHAR_E_RYU) {
            glows = 1;
        }
        Vector origin;
        origin.x = matrix_current.m[12];
        origin.y = matrix_current.m[13];
        origin.z = matrix_current.m[14];
        float scale = 1.0F;
        float factor = matrix_turned_from_camera_scale(&unit->matrices[0],
                                                       POSED_AFTERIMAGE_GROWTH);
        matrix_stack_push();
        for (int i = 0; i < slot->head.held; i++) {
            PassStates *states = 0;
            // @bug logic: the scale grows by index, and alpha by age. once
            // the ring has come round, the two disagree
            scale *= factor;
            matrix_load_at(&slot->matrices[i], &origin.x);
            matrix_scale(scale, scale, scale);
            floats3_copy(&matrix_current.m[12], &slot->points[i].x);
            matrix_product(&matrix_current, &slot->parts[i][part],
                           &matrix_current);
            float alpha = afterimage_place_alpha(&slot->head, i);
            // @hack spelling: each arm queues the glow. a single call could
            // follow the test
            if (slot->head.fade < 0) {
                if (glows) {
                    if (unit->family == UNIT_ITEM &&
                        (unit->kind == ITEM_FU_SYURI ||
                         unit->kind == ITEM_FU_SYU2 ||
                         unit->kind == ITEM_E_FU_SYU)) {
                        alpha *= FU_SYURI_ALPHA;
                    }
                    states = pass_states_afterimage_queue(0, alpha);
                }
            } else {
                alpha *= afterimage_ease(
                    slot->head.ease, 0, slot->head.fade_total, slot->head.fade);
                if (glows) {
                    if (unit->family == UNIT_ITEM &&
                        (unit->kind == ITEM_FU_SYURI ||
                         unit->kind == ITEM_FU_SYU2 ||
                         unit->kind == ITEM_E_FU_SYU)) {
                        alpha *= FU_SYURI_ALPHA;
                    }
                    states = pass_states_afterimage_queue(0, alpha);
                }
            }
            mesh_queue(unit->model, states, mesh, &matrix_current, alpha,
                       DRAW_GROUP_FRAME);
        }
        matrix_stack_pop();
    }
    return result;
}

// the angle up to which matrix_turned_from_camera_scale returns 1
#define UNSCALED_TURN (ANGLE_TURN * 3 / 8)

float matrix_turned_from_camera_scale(const Matrix *matrix, float scale)
{
    float result = 1.0F;
    Vector direction;
    float tilt;
    float turn;
    matrix_push(matrix);
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    matrix_current_transform_direction(&direction.x, &x_axis.x);
    vector_turn_and_tilt(&x_axis, &direction, &tilt, &turn);
    int angle = angle_from_radians(turn);
    int camera_turn = camera.angle_y & (ANGLE_TURN - 1);
    int difference;
    if (camera_turn > angle) {
        difference = camera_turn - angle;
    } else {
        difference = angle - camera_turn;
    }
    if (difference > ANGLE_HALF_TURN) {
        difference = ANGLE_TURN - difference;
    }
    if (difference > UNSCALED_TURN) {
        result = ((float)(difference - UNSCALED_TURN) /
                  (float)(ANGLE_HALF_TURN - UNSCALED_TURN)) *
                     scale +
                 1.0F;
    }
    matrix_pop(1);
    return result;
}

int posed_afterimage_set_ease(Unit *unit, int unused, int ease)
{
    int result = 0;
    PosedAfterimage *slot = posed_afterimages;
    for (int i = 0; i < POSED_AFTERIMAGES; slot++, i++) {
        if (slot->head.unit == unit && slot->head.used) {
            result = 1;
            slot->head.unk_a = unused;
            slot->head.ease = ease;
            break;
        }
    }
    return result;
}
