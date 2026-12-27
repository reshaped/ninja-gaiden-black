// the start of EFFECT_SPARK_BOLT, from the player toward its unit

#include <stdlib.h>
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "effect/start.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define EFFECT_SPARK_BOLT_STEPS 12

// target_part keeps the part, which the draw follows on a CHAR_KASEK or a
// CHAR_KAS_F. request EFFECT_IMPACT takes from_part as its point's index with
// or without EFFECT_IMPACT_POINT_GIVEN
void effect_spark_bolt_start(Effect *effect, Unit *unit,
                             const unsigned short *variant)
{
    // @hack redundant: 12 bytes nothing reads or writes
    char unused[12];
    // @hack type: read the level in variant[0] into a signed short even though
    // the array holds unsigned short values
    short value = variant[0];
    unsigned short part = variant[1];
    Matrix *aim = &effect->spark_bolt.aim;
    effect->model = 0;
    int i;
    Unit *spark;
    for (i = 0, spark = units; i < UNITS; i++, spark++) {
        if (spark->family == UNIT_ITEM &&
            (spark->kind == ITEM_SPARK_1 || spark->kind == ITEM_SPARK_2 ||
             spark->kind == ITEM_SPARK_3)) {
            effect->model = spark->model;
            break;
        }
    }
    if (!effect->model) {
        return effect_release(effect);
    }
    short part_given;
    unsigned char from_part;
    switch (unit->kind) {
    case CHAR_KASEK:
    case CHAR_KOTEI:
    case CHAR_KOT_W:
    case CHAR_KAS_F:
    case CHAR_S_KOT:
    case CHAR_S_KOH:
    case CHAR_BON_A:
        part_given = EFFECT_IMPACT_POINT_GIVEN;
        from_part = part;
        break;
    default:
        part_given = 0;
        from_part = 1;
        break;
    }
    short request_variant;
    switch (value) {
    case 2:
    case 3:
        request_variant = part_given | EFFECT_IMPACT_CHARGE_CROSSED;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        request_variant = part_given | EFFECT_IMPACT_CHARGE_TILTED;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        if (!part_given) {
            request_variant = EFFECT_IMPACT_GROUND_BURST;
            effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        } else {
            request_variant = part_given | EFFECT_IMPACT_FACING_RUNS;
            effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        }
        break;
    case 1:
        request_variant = part_given | EFFECT_IMPACT_FACING_RUNS;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        if (!part_given) {
            request_variant = EFFECT_IMPACT_DOUBLE_RISE;
            effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        }
        request_variant = part_given | EFFECT_IMPACT_CROSSED;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        request_variant = part_given | EFFECT_IMPACT_TILTED;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        break;
    default:
        if (!part_given) {
            request_variant = EFFECT_IMPACT_FAINT_RISE;
            effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        }
        request_variant = part_given | EFFECT_IMPACT_SMALL_CROSSED;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        request_variant = part_given | EFFECT_IMPACT_SMALL_TILTED;
        effect_request(EFFECT_IMPACT, unit, &request_variant, from_part);
        break;
    }
    effect->bound = 1;
    effect->animates = 0;
    effect->life = 26;
    effect->spark_bolt_words.bolt_steps = EFFECT_SPARK_BOLT_STEPS;
    effect->other = &units[0];
    effect->variant = value;
    effect->target_part = part;
    vector_copy3(&effect->position, &units[0].points[rand() & 3]);
    if (unit->kind == CHAR_KASEK || unit->kind == CHAR_KAS_F) {
        vector_copy3(&effect->spark_bolt.target, &unit->points[part]);
    } else if (unit->kind != CHAR_RYU) {
        vector_copy3(&effect->spark_bolt.target, &unit->points[0]);
    } else if (!unit->move_class) {
        vector_copy3(&effect->spark_bolt.target, &unit->positions[0]);
    } else {
        Vector drop;
        Vector to;
        Vector hit;
        Vector normal;
        float distance;
        unsigned short surface;
        vector_scale(&drop, &axis_y, -10.0F);
        vector_add(&to, &unit->positions[0], &drop);
        if (!probe_segment(0, unit->position, &to.x, &hit, &normal, &distance,
                           &surface)) {
            return effect_release(effect);
        }
        vector_copy3(&effect->spark_bolt.target, &hit);
    }
    Vector way;
    Vector toward;
    Vector side;
    Vector up;
    vector_copy3(&way, &effect->spark_bolt.target);
    vector_subtract(&way, &way, &effect->position);
    vector_normalize(&toward, &way);
    vector_cross(&side, &axis_y, &toward);
    vector_normalize(&side, &side);
    vector_cross(&up, &toward, &side);
    vector_normalize(&up, &up);
    matrix_base_get(aim);
    matrix_set_axes(aim, &side, &up, &toward);
    matrix_load(aim);
    if (effect->unit->kind != CHAR_RYU) {
        matrix_rotate_y_radians((random_fraction() - 0.5F) *
                                (TURN_RADIANS / 4));
        matrix_rotate_x_radians(-(random_fraction() * (TURN_RADIANS / 8)));
    } else {
        matrix_rotate_x_radians(TURN_RADIANS / 4);
    }
    matrix_current_get(aim);
    // @hack redundant: the aim's z axis copied to velocity, which nothing of
    // EFFECT_SPARK_BOLT reads
    floats3_copy(&effect->velocity.x, &aim->m[MATRIX_ROW_Z]);
}
