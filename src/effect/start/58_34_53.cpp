// the starts of EFFECT_IMPACT, EFFECT_WALL_BLOOD and EFFECT_GROUND_BLOOD

#include "character/info.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "effect/record.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "lighting/effect_light.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "particle/particle.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// the ground burst, long flashes and all rises except smoke follow the
// character's local y axis. smoke always rises along world y
void effect_impact_start(Effect *effect, Unit *unit,
                         const EffectImpactStart *at)
{
    vector_copy3(&effect->position, &at->position);
    vector_copy3(&effect->impact.direction, &at->direction);
    vector_turn_and_tilt(&axis_x, &effect->impact.direction, &effect->angles[0],
                         &effect->angles[1]);
    effect->variant = at->variant;
    PointLight light;
    switch (at->variant) {
    case EFFECT_IMPACT_LIT_FLASH: {
        __declspec(align(16)) Matrix aim;
        Vector forward;
        vector_normalize(&forward, &effect->impact.direction);
        Vector side;
        vector_cross(&side, &axis_y, &forward);
        vector_normalize(&side, &side);
        {
            Vector up;
            vector_cross(&up, &forward, &side);
            vector_normalize(&up, &up);
            matrix_base_get(&aim);
            aim._11 = side.x;
            aim._12 = side.y;
            aim._13 = side.z;
            aim._21 = up.x;
            aim._22 = up.y;
            aim._23 = up.z;
            aim._31 = forward.x;
            aim._32 = forward.y;
            aim._33 = forward.z;
        }
        matrix_angle_radians_xyz(&effect->angles[0], &aim);
        vector_scale(&effect->impact.direction, &effect->impact.direction,
                     0.1F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact.direction);
        effect->life = 30;
        light.priority = 0;
        light.color[0] = 1.0F;
        light.color[1] = 1.0F;
        light.color[2] = 1.0F;
        light.position[0] = effect->position.x;
        light.position[1] = effect->position.y;
        light.position[2] = effect->position.z;
        light.range = 4.0F;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.15F;
        light.attenuation[2] = 0.4F;
        light.group = 1;
        vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->size = 4.0F;
        effect->light = effect_light_take(&light, effect->life);
        break;
    }
    case EFFECT_IMPACT_UNIT_FLASH: {
        __declspec(align(16)) Matrix aim;
        Vector forward;
        vector_normalize(&forward,
                         (const Vector *)&unit->matrices[0].m[MATRIX_ROW_Y]);
        Vector side;
        vector_cross(&side, &axis_y, &forward);
        vector_normalize(&side, &side);
        Vector up;
        vector_cross(&up, &forward, &side);
        vector_normalize(&up, &up);
        matrix_base_get(&aim);
        aim._11 = side.x;
        aim._12 = side.y;
        aim._13 = side.z;
        aim._21 = up.x;
        aim._22 = up.y;
        aim._23 = up.z;
        aim._31 = forward.x;
        aim._32 = forward.y;
        aim._33 = forward.z;
        matrix_angle_radians_xyz(&effect->angles[0], &aim);
        vector_scale(&effect->impact.direction, &effect->impact.direction,
                     0.1F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact.direction);
        effect->life = 30;
        break;
    }
    case EFFECT_IMPACT_DIRECTED_FLASH:
    case EFFECT_IMPACT_HALF_FLASH: {
        {
            Vector up;
            floats3_copy(&up.x, &unit->matrices[0].m[MATRIX_ROW_Y]);
            __declspec(align(16)) Matrix aim;
            matrix_aim(&aim, AXIS_Z, &effect->impact.direction, AXIS_X, &up);
            matrix_angle_radians_xyz(&effect->angles[0], &aim);
        }
        vector_scale(&effect->impact.direction, &effect->impact.direction,
                     0.1F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact.direction);
        effect->life = 30;
        break;
    }
    case EFFECT_IMPACT_PARRY_BURST: {
        {
            Vector up;
            floats3_copy(&up.x, &unit->matrices[0].m[MATRIX_ROW_Y]);
            __declspec(align(16)) Matrix aim;
            matrix_aim(&aim, AXIS_Z, &effect->impact.direction, AXIS_X, &up);
            matrix_angle_radians_xyz(&effect->angles[0], &aim);
        }
        vector_scale(&effect->impact.direction, &effect->impact.direction,
                     0.1F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact.direction);
        effect->life = 40;
        break;
    }
    case EFFECT_IMPACT_STAGGERED_RUNS: {
        {
            Vector up;
            floats3_copy(&up.x, &unit->matrices[0].m[MATRIX_ROW_Y]);
            vector_normalize(&effect->impact_staggered_runs.direction,
                             &at->direction);
            __declspec(align(16)) Matrix aim;
            matrix_aim(&aim, AXIS_Z, &effect->impact_staggered_runs.direction,
                       AXIS_X, &up);
            matrix_angle_radians_xyz(&effect->angles[0], &aim);
        }
        vector_scale(&effect->impact_staggered_runs.direction,
                     &effect->impact_staggered_runs.direction, 0.02F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact_staggered_runs.direction);
        effect->life = 30;
        vector_add(&effect->impact_staggered_runs.second_point,
                   &effect->position, &effect->impact_staggered_runs.direction);
        effect->impact_staggered_runs.second_point.y +=
            random_fraction() * 0.3F;
        effect->impact_staggered_runs.second_point.z +=
            random_fraction() * 0.3F;
        break;
    }
    case EFFECT_IMPACT_LAYERED_RUNS:
    case EFFECT_IMPACT_PERPENDICULAR_RUNS: {
        Vector step;
        vector_scale(&step, &effect->impact_runs.direction, 0.8F);
        vector_add(&effect->impact_runs.point_ahead, &step, &effect->position);
        effect->angles[0] += TURN_RADIANS / 32;
        effect->angles[1] += HALF_TURN_RADIANS;
        vector_copy3((Vector *)effect->impact_runs.second_point,
                     &effect->position);
        effect->impact_runs.second_point[0] += random_fraction() * 0.3F;
        effect->impact_runs.second_point[1] += random_fraction() * 0.3F;
        effect->impact_runs.second_point[2] += random_fraction() * 0.3F;
        effect->impact_runs.run_scale = 3.0F;
        break;
    }
    case EFFECT_IMPACT_TIPPED_RUNS:
        effect->angles[0] += TURN_RADIANS / 32;
        effect->angles[1] += HALF_TURN_RADIANS;
        effect->impact_runs.run_scale = 5.0F;
        effect->life = 20;
        break;
    case EFFECT_IMPACT_FACING_RUNS:
        vector_copy3((Vector *)effect->impact_runs.second_point,
                     &effect->position);
        effect->impact_runs.second_point[0] += random_fraction() * 0.3F;
        effect->impact_runs.second_point[1] += random_fraction() * 0.3F;
        effect->impact_runs.second_point[2] += random_fraction() * 0.3F;
        effect->impact_runs.run_scale = 2.9F;
        break;
    case EFFECT_IMPACT_BLADE_RUNS: {
        // the two blade samples give the direction across the blade one step
        // and two steps ago
        Vector along_ends[2];
        Vector across_ends[2];
        unit_trail_points_before(unit, along_ends, across_ends);
        Vector axes[2];
        vector_subtract(&axes[0], &along_ends[0], &along_ends[1]);
        vector_subtract(&axes[1], &across_ends[0], &across_ends[1]);
        vector_normalize(&axes[0], &axes[0]);
        vector_normalize(&axes[1], &axes[1]);
        {
            Vector normal;
            vector_cross(&normal, &axes[0], &axes[1]);
            vector_normalize(&normal, &normal);
            vector_scale(&axes[0], &axes[0], -1.0F);
            __declspec(align(16)) Matrix aim;
            matrix_aim(&aim, AXIS_Z, &normal, AXIS_X, &axes[0]);
            matrix_angle_radians_xyz(&effect->angles[0], &aim);
        }
        vector_scale(&axes[0], &effect->impact_runs.direction, 0.8F);
        vector_add(&effect->impact_runs.point_ahead, &axes[0],
                   &effect->position);
        vector_copy3((Vector *)effect->impact_runs.second_point,
                     &effect->position);
        effect->impact_runs.second_point[0] += random_fraction() * 0.3F;
        effect->impact_runs.second_point[1] += random_fraction() * 0.3F;
        effect->impact_runs.second_point[2] += random_fraction() * 0.3F;
        effect->impact_runs.run_scale = 2.9F;
        break;
    }
    case EFFECT_IMPACT_TILTED:
    case EFFECT_IMPACT_FLAT:
    case EFFECT_IMPACT_CHARGE_FLAT:
    case EFFECT_IMPACT_FULL_FLAT:
    case EFFECT_IMPACT_TILTED_ALT:
    case EFFECT_IMPACT_SMALL_TILTED:
        if (random_fraction() > 0.5F) {
            effect->angles[0] =
                -(TURN_RADIANS / 5) - random_fraction() * (TURN_RADIANS / 40);
        } else {
            effect->angles[0] =
                random_fraction() * (TURN_RADIANS / 40) + TURN_RADIANS / 5;
        }
        effect->life = 18;
        break;
    case EFFECT_IMPACT_DOKU_TILTED:
    case EFFECT_IMPACT_S_MUR_TILTED:
    case EFFECT_IMPACT_TITAN_TILTED:
        if (random_fraction() > 0.5F) {
            effect->angles[0] =
                -(TURN_RADIANS / 5) - random_fraction() * (TURN_RADIANS / 40);
        } else {
            effect->angles[0] =
                random_fraction() * (TURN_RADIANS / 40) + TURN_RADIANS / 5;
        }
        effect->life = 16;
        effect->unit = unit;
        effect->model = unit->model;
        effect->bound = 1;
        break;
    case EFFECT_IMPACT_LONG_CHARGE_TILTED:
    case EFFECT_IMPACT_LONG_FULL_TILTED:
        if (random_fraction() > 0.5F) {
            effect->angles[0] =
                -(TURN_RADIANS / 5) - random_fraction() * (TURN_RADIANS / 40);
        } else {
            effect->angles[0] =
                random_fraction() * (TURN_RADIANS / 40) + TURN_RADIANS / 5;
        }
        effect->life = 32;
        break;
    case EFFECT_IMPACT_CHARGE_TILTED:
    case EFFECT_IMPACT_FULL_TILTED:
        if (random_fraction() > 0.5F) {
            effect->angles[0] =
                -(TURN_RADIANS / 5) - random_fraction() * (TURN_RADIANS / 40);
        } else {
            effect->angles[0] =
                random_fraction() * (TURN_RADIANS / 40) + TURN_RADIANS / 5;
        }
        effect->life = 16;
        break;
    case EFFECT_IMPACT_CROSSED:
    case EFFECT_IMPACT_CROSSED_ALT:
    case EFFECT_IMPACT_SMALL_CROSSED:
    case EFFECT_IMPACT_TINTED_CROSSED:
        effect->angles[0] += TURN_RADIANS / 32;
        effect->angles[1] += HALF_TURN_RADIANS;
        effect->life = 18;
        break;
    case EFFECT_IMPACT_DOKU_CROSSED:
    case EFFECT_IMPACT_S_MUR_CROSSED:
    case EFFECT_IMPACT_TITAN_CROSSED:
        effect->angles[0] += TURN_RADIANS / 32;
        effect->angles[1] += HALF_TURN_RADIANS;
        effect->life = 16;
        effect->unit = unit;
        effect->model = unit->model;
        effect->bound = 1;
        break;
    case EFFECT_IMPACT_CHARGE_CROSSED:
    case EFFECT_IMPACT_FULL_CROSSED:
        effect->angles[0] += TURN_RADIANS / 32;
        effect->angles[1] += HALF_TURN_RADIANS;
        effect->life = 16;
        break;
    case EFFECT_IMPACT_LONG_CHARGE_CROSSED:
    case EFFECT_IMPACT_LONG_FULL_CROSSED:
        effect->angles[0] += TURN_RADIANS / 32;
        effect->angles[1] += HALF_TURN_RADIANS;
        effect->life = 32;
        break;
    case EFFECT_IMPACT_RISE:
    case EFFECT_IMPACT_DOUBLE_RISE:
    case EFFECT_IMPACT_FAINT_RISE:
    case EFFECT_IMPACT_RISE_EACH_STEP:
    case EFFECT_IMPACT_CIRCLE_RISE:
    case EFFECT_IMPACT_LONG_FLASH_DISTORTED:
    case EFFECT_IMPACT_LONG_FLASH: {
        // @bug logic: hammer_sweep_stage passes the hammer item to FAINT_RISE.
        // its item index selects an unrelated character's y axis. both tables
        // have 32 entries, so the read stays in bounds
        vector_normalize(&effect->impact.direction,
                         (const Vector *)&character_infos[unit->record]
                             .matrices[0]
                             .m[MATRIX_ROW_Y]);
        __declspec(align(16)) Matrix aim;
        matrix_aim(&aim, AXIS_Z, &effect->impact.direction, AXIS_X,
                   &at->direction);
        matrix_angle_radians_xyz(&effect->angles[0], &aim);
        vector_scale(&effect->impact.direction, &effect->impact.direction,
                     0.02F);
        vector_add(&effect->position, &effect->impact.direction,
                   &effect->position);
        if (at->variant == EFFECT_IMPACT_LONG_FLASH ||
            at->variant == EFFECT_IMPACT_LONG_FLASH_DISTORTED) {
            effect->life = 80;
        } else {
            effect->life = 30;
        }
        break;
    }
    case EFFECT_IMPACT_SMOKE_RISE: {
        // @hack redundant: axis_y already has unit length, so a copy gives the
        // same direction
        vector_normalize(&effect->impact.direction, &axis_y);
        __declspec(align(16)) Matrix aim;
        matrix_aim(&aim, AXIS_Z, &effect->impact.direction, AXIS_X,
                   &at->direction);
        matrix_angle_radians_xyz(&effect->angles[0], &aim);
        vector_scale(&effect->impact.direction, &effect->impact.direction,
                     0.02F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact.direction);
        effect->life = 80;
        break;
    }
    case EFFECT_IMPACT_GROUND_BURST: {
        CharacterInfo *info = &character_infos[unit->record];
        light.priority = 1;
        light.color[0] = 1.0F;
        light.color[1] = 1.0F;
        light.color[2] = 1.0F;
        light.position[0] = effect->position.x;
        light.position[1] = effect->position.y;
        light.position[2] = effect->position.z;
        light.range = 4.0F;
        light.attenuation[0] = 0.0F;
        light.attenuation[1] = 0.15F;
        light.attenuation[2] = 0.4F;
        light.group = 1;
        vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
        effect->size = 4.0F;
        effect->light = effect_light_take(&light, 20);
        vector_normalize(&effect->impact_ground_burst.direction,
                         (const Vector *)&info->matrices[0].m[MATRIX_ROW_Y]);
        __declspec(align(16)) Matrix aim;
        matrix_aim(&aim, AXIS_Z, &effect->impact_ground_burst.direction, AXIS_X,
                   &at->direction);
        matrix_angle_radians_xyz(&effect->angles[0], &aim);
        vector_scale(&effect->impact_ground_burst.direction,
                     &effect->impact_ground_burst.direction, 0.02F);
        vector_add(&effect->position, &effect->position,
                   &effect->impact_ground_burst.direction);
        effect->impact_ground_burst.spin_turns.x =
            random_fraction() * TURN_RADIANS;
        effect->impact_ground_burst.spin_turns.y =
            random_fraction() * TURN_RADIANS;
        effect->impact_ground_burst.still_turns.x =
            random_fraction() * TURN_RADIANS;
        effect->impact_ground_burst.still_turns.y =
            random_fraction() * TURN_RADIANS;
        effect->impact_ground_burst.unk_40[0].x =
            random_fraction() * 0.5F + 0.8F;
        effect->impact_ground_burst.unk_40[0].y =
            random_fraction() * 0.5F + 0.8F;
        effect->impact_ground_burst.unk_40[0].z =
            random_fraction() * 1.3F + 0.2F;
        effect->impact_ground_burst.unk_40[1].x =
            random_fraction() * 0.5F + 0.8F;
        effect->impact_ground_burst.unk_40[1].y =
            random_fraction() * 0.5F + 0.8F;
        effect->impact_ground_burst.unk_40[1].z =
            random_fraction() * 1.3F + 0.2F;
        effect->impact_ground_burst.unk_40[2].x = random_fraction() - 0.5F;
        effect->impact_ground_burst.unk_40[2].y = random_fraction() * 0.5F;
        effect->impact_ground_burst.unk_40[2].z = random_fraction() * 0.5F;
        effect->impact_ground_burst.unk_40[3].x = random_fraction() - 0.5F;
        effect->impact_ground_burst.unk_40[3].y = random_fraction() * 0.5F;
        effect->impact_ground_burst.unk_40[3].z = random_fraction() * 0.5F;
        effect->life = 30;
        break;
    }
    case EFFECT_IMPACT_FACING_FLASH:
        effect->life = 30;
        break;
    case EFFECT_IMPACT_DISTORTION:
    case EFFECT_IMPACT_SMOKE_DISTORTION:
        effect->life = 20;
        break;
    }
}

// probe from the unit's position two steps ago to its projected position ten
// steps ahead
void effect_wall_blood_start(Effect *effect, Unit *unit)
{
    Vector face_normal;
    Vector point;
    float lift;
    switch (unit->kind) {
    case CHAR_KAGE:
    case CHAR_KAGEX:
    case CHAR_S_KAG:
        lift = 1.5F;
        break;
    case CHAR_HAIKI:
        lift = 0.5F;
        break;
    default:
        lift = 1.0F;
        break;
    }
    effect->frame = 0x49;
    effect->bound = 0;
    effect->at_end = EFFECT_HOLD_AT_END;
    Vector reach;
    vector_scale(&reach, &unit->velocities[0], 10.0F);
    Vector to;
    vector_add(&to, &unit->positions[0], &reach);
    Vector previous;
    vector_copy3(&previous, &unit->positions[2]);
    to.y += lift;
    previous.y += lift;
    float distance;
    unsigned short surface;
    // @bug uninitialized: a miss leaves point and face_normal unset. the effect
    // still uses them to place and rotate the mesh
    probe_segment(0, &previous.x, &to.x, &point, &face_normal, &distance,
                  &surface);
    vector_copy3(&effect->position, &point);
    Vector up;
    vector_copy3(&up, &face_normal);
    vector_normalize(&up, &up);
    // @hack redundant: nothing reads this final value of reach
    vector_set(&reach, 0.0F, -1.0F, 0.0F, 0.0F);
    Vector offset;
    vector_scale(&offset, &up, random_fraction() * 0.05F);
    vector_add(&effect->position, &effect->position, &offset);
    Vector axis;
    vector_cross_inline(&axis, &axis_z, &up);
    vector_normalize(&axis, &axis);
    matrix_push_base();
    matrix_translate(&effect->position.x);
    // @hack spelling: matrix_rotate_axis_inline written out, not called
    float sine;
    float cosine;
    angle_sin_cos(vector_angle_units(&axis_z, &up), &sine, &cosine);
    matrix_rotate_axis_in(&matrix_current, &axis.x, sine, cosine);
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_current);
    matrix_pop(1);
    matrix_angle_radians_xyz(&effect->angles[0], &matrix);
}

void effect_ground_blood_start(Effect *effect, Unit *unit)
{
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (record == 0 || record->list == 0) {
        effect_release(effect);
        return;
    }
    effect->at_end = EFFECT_HOLD_AT_END;
    effect->bound = 0;
    effect->model = record->list->model;
    // @hack redundant: every unit kind selects mesh 0x49
    switch (unit->kind) {
    case CHAR_KAGE:
    case CHAR_HAIKI:
    case CHAR_KAGEX:
    case CHAR_S_KAG:
        effect->frame = 0x49;
        break;
    default:
        effect->frame = 0x49;
        break;
    }
    Vector up;
    floats3_copy(&up.x, &unit->matrices[0].m[MATRIX_ROW_Y]);
    vector_normalize(&up, &up);
    Vector offset;
    vector_scale(&offset, &up, 0.02F);
    vector_add(&effect->position, &effect->position, &offset);
    Vector axis;
    vector_cross_inline(&axis, &axis_z, &up);
    vector_normalize(&axis, &axis);
    matrix_push_base();
    matrix_translate(&effect->position.x);
    matrix_rotate_axis_inline(&axis.x, vector_angle_units(&axis_z, &up));
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_current);
    matrix_pop(1);
    matrix_angle_radians_xyz(&effect->angles[0], &matrix);
}
