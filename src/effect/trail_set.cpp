// trail lifetimes and sample lists

#include "camera/view.h"
#include "effect/effect.h"
#include "effect/trail.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "system/compiler.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void trail_reset(Trail *trail)
{
    for (int i = 0; i < TRAIL_SAMPLES; i++) {
        trail_sample_reset(&trail->samples[i]);
        trail->samples[i].index = i;
    }
    trail->count = 0;
    trail->held = 0;
    trail->life = 0;
    trail->unk_6d2e = 0;
    trail->unit = 0;
    trail->used = 0;
    trail->points_each = 0;
    trail->span_points = 0;
    trail->point_table = 0;
    trail->texture = 0;
    trail->second_texture = 0;
    trail->clash_unit = 0;
    trail->first = 0;
    trail->clash = 0;
    trail->effect_kind = EFFECT_NO_KIND;
    trail->kind = TRAIL_NO_KIND;
    trail->clash_timer = TRAIL_CLASH_STEPS;
    trail->clash_kind = EFFECT_HIT;
}

void trail_sample_reset(TrailSample *sample)
{
    sample->next = 0;
    sample->previous = 0;
    sample->used = 0;
    sample->age = 0;
    vector_set(&sample->color, 0.0F, 0.0F, 100.0F, 0.0F);
}

bool unit_trail_set(unsigned char effect_kind, Unit *unit, unsigned char mode,
                    void *other)
{
    Trail *trail;
    unsigned char color;
    unsigned char life;
    unsigned char kind_kept = effect_kind;
    enum {
        KIND_FOR_NEITHER,
        KIND_FOR_LIFE,
        KIND_FOR_BOTH
    } fallback = KIND_FOR_NEITHER;
    switch (effect_kind) {
    case EFFECT_SLASH_HAZE:
        trail = unit_trail_wrapped(unit, TRAIL_HAZE);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 10;
        break;
    case EFFECT_BLADE_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE);
        if (!trail) {
            return false;
        }
        kind_kept = effect_kind;
        color = 8;
        switch (unit->kind) {
        case ITEM_KATANA:
        case ITEM_SKATA:
        case ITEM_BOKU:
        case ITEM_YOTO:
        case ITEM_YOTO2:
        case ITEM_BOKUX:
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_KATA:
        case ITEM_E_SKATA:
        case ITEM_E_BOKU:
        case ITEM_E_YOTO:
        case ITEM_E_YOTO2:
        case ITEM_E_BOKUX:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
        case ITEM_YOTO_1:
        case ITEM_YOTO_3:
            life = 20;
            color = 8;
            break;
        case ITEM_SABER:
        case ITEM_SSABE:
        case ITEM_E_SABER:
        case ITEM_E_SSABE:
            life = 20;
            color = 8;
            break;
        case ITEM_AMY_GUN:
        case ITEM_NINJATOU:
        case ITEM_SAI:
        case ITEM_ONO:
        case ITEM_G_FL:
        case ITEM_HAMMER:
        case ITEM_SPEAR:
        case ITEM_DO_SW:
        case ITEM_MU_SW:
        case ITEM_SD_SW:
        case ITEM_SM_SW:
        case ITEM_SAMY_GUN:
        case ITEM_ZANBA:
        case ITEM_S_SPR:
        case ITEM_JYONINTO:
        case ITEM_KOKU:
            life = 10;
            color = 8;
            break;
        case ITEM_KUROTO:
        case ITEM_D_AX:
        case ITEM_HANINTO:
        case ITEM_M_A_GUN:
        case ITEM_E_HAMMER:
        case ITEM_E_ZANBA:
        case ITEM_E_KOKU:
        case ITEM_E_HAMMER2:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
        case ITEM_AKATOU:
        case ITEM_GINTOU:
            life = 10;
            color = 8;
            break;
        default:
            fallback = KIND_FOR_LIFE;
            break;
        }
        break;
    case EFFECT_RIBBON_TRAIL:
        if (unit->kind != ITEM_FU_SYURI && unit->kind != ITEM_FU_SYU2 &&
            unit->kind != ITEM_E_FU_SYU && mode == TRAIL_SET_LET_GO) {
            unit_trail_end(unit, TRAIL_RIBBON);
            return true;
        }
        trail = unit_trail_wrapped(unit, TRAIL_RIBBON);
        if (!trail) {
            return false;
        }
        switch (unit->kind) {
        case ITEM_SYURI_02:
            color = 11;
            life = 7;
            break;
        case ITEM_FU_SYURI:
        case ITEM_FU_SYU2:
        case ITEM_E_FU_SYU:
            color = 9;
            life = 20;
            break;
        case ITEM_EX_SYURI:
        case ITEM_EX_SYU2:
        case ITEM_E_EX_SYU:
            color = 9;
            life = 7;
            break;
        default:
            color = 9;
            life = 7;
            break;
        }
        break;
    case EFFECT_SPRITE_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_SPRITES);
        if (!trail) {
            return false;
        }
        color = 12;
        life = 4;
        break;
    case EFFECT_LINE_TRAIL: {
        trail = unit_trail_wrapped(unit, TRAIL_LINES);
        if (!trail) {
            return false;
        }
        kind_kept = effect_kind;
        Unit *followed = trail->unit;
        switch (followed->family) {
        case UNIT_CHARACTER:
            if (followed->kind != CHAR_WHIP) {
                color = 12;
                life = 8;
            } else {
                color = 23;
                life = 8;
            }
            break;
        case UNIT_ITEM:
            switch (followed->kind) {
            case ITEM_HAMMER:
            case ITEM_E_HAMMER:
            case ITEM_E_HAMMER2:
                color = 17;
                life = 8;
                break;
            case ITEM_ZANBA:
            case ITEM_E_ZANBA:
            case ITEM_E_ZANBA2:
            case ITEM_E_ZANBA3:
                color = 16;
                life = 8;
                break;
            default:
                fallback = KIND_FOR_BOTH;
                break;
            }
            break;
        default:
            fallback = KIND_FOR_BOTH;
            break;
        }
        break;
    }
    case EFFECT_BAND_TRAIL: {
        trail = unit_trail_wrapped(unit, TRAIL_BANDS);
        if (!trail) {
            return false;
        }
        Unit *followed = trail->unit;
        switch (followed->family) {
        case UNIT_CHARACTER: {
            int followed_kind = followed->kind;
            color = followed_kind >= CHAR_DOK_R && followed_kind <= CHAR_DOK_L
                        ? 20
                        : 18;
            life = 10;
            break;
        }
        case UNIT_ITEM:
            switch (followed->kind) {
            case ITEM_SM_SY:
                color = 20;
                life = 10;
                break;
            case ITEM_AB_LASER:
            case ITEM_AB_BALL:
                color = 22;
                life = 10;
                break;
            default:
                goto unnamed;
            }
            break;
        default:
        unnamed:
            color = 18;
            life = 10;
            break;
        }
        break;
    }
    case EFFECT_BAND_TRAIL_OF_EFFECT:
        trail = unit_trail_find_owned(unit, TRAIL_EFFECT_BANDS, other);
        if (!trail) {
            return false;
        }
        kind_kept = effect_kind;
        color = 19;
        life = 8;
        break;
    case EFFECT_SOHEI_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_SOHEI);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 10;
        break;
    case EFFECT_BOTH_ENDS_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BOTH_ENDS);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 10;
        break;
    case EFFECT_SECOND_PART_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_SECOND_PART);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 10;
        break;
    case EFFECT_FIRST_PART_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_FIRST_PART);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 10;
        break;
    case EFFECT_HAND_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_HAND);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_OTHER_HAND_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_OTHER_HAND);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_BLADE_14_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE_14);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_BLADE_15_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE_15);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_BLADE_16_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE_16);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_BLADE_17_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE_17);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_BLADE_18_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE_18);
        if (!trail) {
            return false;
        }
        switch (unit->kind) {
        case CHAR_CAT:
        case CHAR_G_CAT:
            color = 8;
            // @hack redundant: retain the barrier between stores
            _ReadWriteBarrier();
            life = 16;
            break;
        case CHAR_TITAN:
        case CHAR_DINO:
        case CHAR_WHIPW:
            color = 8;
            life = 10;
            break;
        default:
            fallback = KIND_FOR_BOTH;
            break;
        }
        break;
    case EFFECT_BLADE_19_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_BLADE_19);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 16;
        break;
    case EFFECT_ITEM_BAND_TRAIL:
        trail = unit_trail_wrapped(unit, TRAIL_ITEM_BANDS);
        if (!trail) {
            return false;
        }
        color = 8;
        life = 10;
        break;
    default:
        return false;
    }
    // @hack redundant: retain the barriers before the default stores
    if (fallback == KIND_FOR_BOTH) {
        _ReadWriteBarrier();
        const unsigned char *const &kind_for_color = &effect_kind;
        // @bug memory: the effect kind indexes past the 24 entries in
        // effect_colors. callers never request this combination
        color = *kind_for_color;
    }
    if (fallback != KIND_FOR_NEITHER) {
        _ReadWriteBarrier();
        const unsigned char *const &kind_for_life = &effect_kind;
        life = *kind_for_life;
    }
    switch (mode) {
    case TRAIL_SET_HOLD:
        trail->color = color;
        trail->effect_kind = kind_kept;
        trail->clash = 0;
        trail->clash_unit = 0;
        trail->held = 1;
        trail->life = life;
        break;
    case TRAIL_SET_LET_GO:
        trail->color = color;
        trail->effect_kind = kind_kept;
        trail->life = life;
        trail->held = 0;
        break;
    case TRAIL_SET_CLEAR:
        for (unsigned int i = 0; i < TRAIL_SAMPLES; i++) {
            TrailSample *sample = &trail->samples[i];
            trail_sample_reset(sample);
            sample->index = i;
        }
        trail->count = 0;
        trail->unk_6d2e = 0;
        break;
    case TRAIL_SET_CLEAR_LIFE:
        for (unsigned int i = 0; i < TRAIL_SAMPLES; i++) {
            TrailSample *sample = &trail->samples[i];
            trail_sample_reset(sample);
            sample->index = i;
        }
        trail->count = 0;
        trail->life = 0;
        trail->unk_6d2e = 0;
        trail->held = 0;
        break;
    }
    return true;
}

TrailSample *trail_sample_take(Trail *trail)
{
    int left = TRAIL_SAMPLES;
    TrailSample *sample = trail->samples;
    do {
        if (!sample->used) {
            break;
        }
        left--;
        sample++;
    } while (left > 0);
    // @bug memory: a full list reaches left == 0 with sample one past the
    // array. the test still accepts it. existing trail lifetimes keep the list
    // below capacity
    if (left >= 0) {
        int index = sample->index;
        sample->used = 1;
        sample->points = &trail->points[trail->points_each * index];
        sample->next = 0;
        sample->buffer = &trail->buffer[(trail->span_points + 1) * index];
        if (trail->count > 0) {
            TrailSample *last;
            for (last = trail->first; last->next; last = last->next)
                ;
            sample->previous = last;
            last->next = sample;
        } else {
            sample->previous = 0;
            trail->first = sample;
        }
        trail->count++;
        return sample;
    }
    return 0;
}

int trail_sample_drop(Trail *trail, TrailSample *sample)
{
    int result = 0;
    // @bug logic: a full trail rejects the removal, but the caller still resets
    // the sample and breaks the list. no trail lasts that long
    if (sample && sample->index >= 0 && sample->index < TRAIL_SAMPLES &&
        trail->count >= 0 && trail->count < TRAIL_SAMPLES) {
        TrailSample *previous = sample->previous;
        TrailSample *next = sample->next;
        sample->used = 0;
        if (previous) {
            if (next) {
                previous->next = next;
                next->previous = previous;
            } else {
                previous->next = 0;
            }
            trail->count--;
        } else if (next) {
            trail->first = next;
            next->previous = 0;
            trail->count--;
        } else {
            trail->first = 0;
            trail->count = 0;
        }
        result = 1;
    }
    return result;
}

void point_level_toward_camera(Vector *to, const Vector *point,
                               const Vector *at, float lift)
{
    Vector between;
    vector_subtract(&between, point, at);
    Vector view_axis;
    vector_set(&view_axis, camera_matrices.view.m[2], camera_matrices.view.m[6],
               camera_matrices.view.m[10], 0.0F);
    Vector level;
    vector_scale_along(&level, &between, &view_axis, 0.0F);
    vector_add(to, at, &level);
    Vector toward;
    vector_subtract(&toward, &camera.position, point);
    vector_set_length(&toward, &toward, lift);
    vector_add(to, to, &toward);
}

void trail_points_transform(Trail *trail, Vector *to, int steps_ago)
{
    if (!trail || !trail->unit) {
        return;
    }
    Matrix *matrix;
    float *position;
    Matrix *part_matrix;
    switch (steps_ago) {
    case 1:
        matrix = &trail->unit->matrices[1];
        position = &trail->unit->positions[1].x;
        part_matrix = &trail->unit->matrices[UNIT_OWN_MATRICES];
        break;
    case 2:
        matrix = &trail->unit->matrices[2];
        position = &trail->unit->positions[2].x;
        part_matrix = &trail->unit->matrices[UNIT_OWN_MATRICES];
        break;
    default:
        matrix = &trail->unit->matrices[0];
        position = &trail->unit->positions[0].x;
        part_matrix = &trail->unit->matrices[UNIT_OWN_MATRICES];
        break;
    }
    Vector *from = trail->point_table;
    matrix_load_at(matrix, position);
    if (trail->unit->motion_state != UNIT_MOTION_ENDED) {
        matrix_product(&matrix_current, part_matrix, &matrix_current);
    }
    for (int i = 0; i < trail->points_each; i++, to++, from++) {
        matrix_transform_point(&matrix_current, &to->x, &from->x);
    }
}
