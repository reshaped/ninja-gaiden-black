// sohei magic and the two carrier flashes share this file. both flashes use
// effect_56_start

#include <stdlib.h>
#include "effect/kinds.h"
#include "camera/view.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_sohei_magic_item_start(Effect *effect);

// where kind 0x56 stands in its carrier's space
Vector effect_56_offset = {
#include "effect/start/6d_56/effect_56_offset.inc"
};

// the direction in the carrier's space that kind 0x56 faces
Vector effect_56_direction = {
#include "effect/start/6d_56/effect_56_direction.inc"
};

#define EFFECT_SOHEI_MAGIC_FLARE_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SOHEI, 1)

// the second word supplies the skinned pass flag in its low byte. for SHOWN,
// other is the item and unit becomes its carrier or owner. a missing sohei
// model cancels the effect
void effect_sohei_magic_start(Effect *effect, Unit *unit,
                              const unsigned short *variant)
{
    effect->variant = variant[0];
    effect->skinned_pass_on = variant[1];
    effect->animates = 0;
    switch (effect->variant) {
    case EFFECT_SOHEI_MAGIC_FLARE_SKINNED:
    case EFFECT_SOHEI_MAGIC_FLARE: {
        Vector toward;
        vector_copy3(&effect->position, &unit->points[0]);
        vector_subtract(&toward, &camera.position, &camera.target);
        vector_set_length(&toward, &toward, 0.2F);
        vector_add(&effect->position, &effect->position, &toward);
        effect->life = 28;
        vector_set(&effect->sohei_magic_flare.spin_turns[0], 0.0F, 0.0F, 0.0F,
                   0.0F);
        vector_set(&effect->sohei_magic_flare.spin_turns[1], 0.0F, 0.0F, 0.0F,
                   0.0F);
        vector_set(&effect->sohei_magic_flare.spin_turns[2], 0.0F, 0.0F, 0.0F,
                   0.0F);
        for (int i = 0; i < 4; i++) {
            float x = rand() / (RAND_MAX + 1.0F);
            x *= TURN_RADIANS;
            float y = rand() / (RAND_MAX + 1.0F);
            y *= TURN_RADIANS;
            float z = rand() / (RAND_MAX + 1.0F);
            z *= TURN_RADIANS;
            vector_set(&effect->sohei_magic_flare.start_turns[i], x, y, z,
                       1.0F);
        }
        effect_sound(EFFECT_SOHEI_MAGIC, EFFECT_SOHEI_MAGIC_FLARE_SOUND,
                     &effect->position, SOUND_NO_UNIT, 0);
        break;
    }
    case EFFECT_SOHEI_MAGIC_SHOWN:
        effect_sound(EFFECT_SOHEI_MAGIC, EFFECT_SOHEI_MAGIC_SOUND,
                     &unit->points[0], unit - units, 0);
        effect->frame = 0x19;
        effect->other = unit;
        effect->unit = item_unit_carrier_or_owner(unit);
        if (effect->unit && effect->unit->family == UNIT_CHARACTER &&
            effect->unit->kind == CHAR_SOHEI && effect->unit->model) {
            effect->model = effect->unit->model;
            effect->life = 6000;
            vector_set(&effect->sohei_magic_item.unk_0[0],
                       TURN_RADIANS / 4 + 0.2F, 0.0F, 0.0F, 0.0F);
            vector_set(&effect->sohei_magic_item.unk_0[1],
                       TURN_RADIANS / 4 - 0.2F, 0.0F, 0.0F, 0.0F);
            floats4_set(effect->sohei_magic_item.pad_20, 0.0F, 0.0F, 0.0F,
                        0.0F);
            effect_sohei_magic_item_start(effect);
        } else {
            effect_release(effect);
        }
        break;
    }
}

// nodes[0] is null where node_add makes no node
void effect_sohei_magic_item_start(Effect *effect)
{
    effect->nodes[0] =
        node_add(effect->model->file, &effect->model->nodes, 0x27);
}

// position the flash relative to the carrier. a missing carrier, empty unit
// slot or missing model leaves the starting position unchanged
//
// only one EFFECT_CARRIER_FLASH_1 runs at a time. a second request releases the
// new effect, resets the existing flash to age zero and places it relative to
// the new carrier. the original unit and model stay attached
void effect_56_start(Effect *effect, Unit *unit, Effect *others)
{
    Effect *other = others;
    Unit *carrier = &units[unit->carrier];
    if (unit->carrier == UNIT_NONE) {
        return;
    }
    // @hack redundant: recompute the address already in carrier and test
    // it for null
    effect->unit = &units[unit->carrier];
    if (!effect->unit) {
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        return;
    }
    Model *model = effect->unit->model;
    if (!model) {
        return;
    }
    effect->model = model;
    if (effect->kind == EFFECT_CARRIER_FLASH_1) {
        for (int i = 0; i < EFFECTS; i++, other++) {
            if (other->used && effect != other &&
                other->kind == EFFECT_CARRIER_FLASH_1) {
                effect_release(effect);
                other->age = 0;
                effect = other;
                break;
            }
        }
    }
    matrix_load_at(&carrier->matrices[0], carrier->position);
    Vector axes[4];
    matrix_transform_point(&matrix_current, &axes[1].x, &effect_56_offset.x);
    matrix_current_transform_direction(&axes[2].x, &effect_56_direction.x);
    vector_normalize(&axes[2], &axes[2]);
    axes[0].x = camera.target.x - camera.position.x;
    axes[0].y = camera.target.y - camera.position.y;
    axes[0].z = camera.target.z - camera.position.z;
    vector_normalize(&axes[0], &axes[0]);
    float tilt;
    float turn;
    vector_turn_and_tilt(&axes[0], &axes[2], &tilt, &turn);
    float from_quarter = ABS(ABS(turn) - TURN_RADIANS / 4);
    float step;
    // @bug logic: from_quarter, an absolute value, is never below 0, so every
    // view steps angles[1] by -TURN_RADIANS / 32
    // @hack redundant: both arms of the turn sign test set the same step. one
    // statement could cover them
    if (turn > 0.0F) {
        step = from_quarter < 0.0F ? TURN_RADIANS / 32 : -TURN_RADIANS / 32;
    } else {
        step = from_quarter < 0.0F ? TURN_RADIANS / 32 : -TURN_RADIANS / 32;
    }
    vector_copy3(&effect->position, &axes[1]);
    vector_copy3(&effect->kind_56.forward_step, &axes[2]);
    matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1], &axis_z,
                         &effect->kind_56.forward_step, &carrier->matrices[0]);
    effect->angles[1] += step;
    vector_scale(&effect->kind_56.forward_step, &effect->kind_56.forward_step,
                 0.1F);
    vector_add(&effect->position, &effect->position,
               &effect->kind_56.forward_step);
}
