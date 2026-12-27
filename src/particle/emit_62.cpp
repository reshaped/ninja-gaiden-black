// the emitter of EFFECT_STREAKS

#include <math.h>
#include <stdlib.h>
#include "character/info.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// @hack type: sin_cos_narrowed is sin_cos_single with double radians that it
// narrows to a float. sin_cos_single itself could replace it
static inline void sin_cos_narrowed(double radians, float *sine, float *cosine)
{
    *cosine = cos((float)radians);
    *sine = sin((float)radians);
}
// set *to to the point at radius from the origin, turn radians round y from x
// toward z and climb radians up out of the xz plane
static inline void vector_polar(Vector *to, float turn, float climb,
                                float radius)
{
    float turn_sine, turn_cosine, climb_sine, climb_cosine;
    sin_cos_narrowed(climb, &climb_sine, &climb_cosine);
    sin_cos_narrowed(turn, &turn_sine, &turn_cosine);
    to->x = turn_cosine * climb_cosine * radius;
    to->y = climb_sine * radius;
    to->z = turn_sine * climb_cosine * radius;
}
static __forceinline void vector_random_spray(Vector *offset, Vector *velocity,
                                              float distance, float speed)
{
    vector_random_sphere(offset, 1.0F);
    vector_scale(velocity, offset, speed);
    vector_scale(offset, offset, distance);
}

// hit streaks start an eighth turn below the plane perpendicular to direction.
// the extra 0.75 radians double the odds of landing in the first 0.75 radians
// of the sweep
#define CLIMB_SPAN (TURN_RADIANS + 0.75F)

void effect_streaks_emit(Unit *unit, unsigned short pattern, int attach,
                         const Vector *point, const Vector *direction)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    Particle particle;
    particle_reset(&particle);
    particle.mesh = pattern;
    particle.kind = EFFECT_STREAKS;
    particle.unit = unit;
    Vector unit_start;
    if (unit->family == UNIT_ITEM &&
        (unit->kind == ITEM_NCHAK || unit->kind == ITEM_FLAIL ||
         unit->kind == ITEM_MCHAK || unit->kind == ITEM_E_NCHAK ||
         unit->kind == ITEM_E_FLAIL || unit->kind == ITEM_E_FLAIL2)) {
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        vector_set_xyz(&unit_start, matrix_current._41, matrix_current._42,
                       matrix_current._43);
    } else if (unit->family == UNIT_ITEM &&
               (unit->kind == ITEM_ROD || unit->kind == ITEM_ROD2 ||
                unit->kind == ITEM_ROD3 || unit->kind == ITEM_E_ROD ||
                unit->kind == ITEM_E_ROD2 || unit->kind == ITEM_E_ROD3)) {
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES],
                       &matrix_current);
        vector_set_xyz(&unit_start, matrix_current._41, matrix_current._42,
                       matrix_current._43);
    } else {
        vector_copy3(&unit_start, &unit->positions[0]);
    }
    Vector color;
    Vector start;
    Vector way;
    float reach;
    int life;
    int attached_life;
    int count;
    int attached_period;
    int trail_count;
    // @hack spelling: the two charge cases, the blue and red bursts, and the
    // outward and spiral cases repeat the same settings. each pair could share
    // one body
    switch (pattern) {
    case EFFECT_STREAKS_INWARD:
        vector_set(&color, 25.0F, 25.0F, 255.0F, 50.0F);
        vector_copy3(&start, &unit_start);
        reach = 0.6F;
        life = 120;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        count = 1;
        attached_period = 1;
        trail_count = 4;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_CHARGE_RISING:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, &unit_start);
        reach = random_fraction() + 2.0F;
        life = 120;
        count = 5;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        trail_count = 2;
        attached_period = 1;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_CHARGE_FULL:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, &unit_start);
        reach = random_fraction() + 2.0F;
        life = 120;
        count = 5;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        trail_count = 2;
        attached_period = 1;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_HIT:
    case EFFECT_STREAKS_ROD_HIT:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, point);
        reach = random_fraction() + 1.0F;
        life = 60;
        count = 3;
        attached_life = 10;
        trail_count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_BLUE_BURST:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, point);
        reach = random_fraction() * 0.5F + 1.5F;
        life = 50;
        count = 3;
        attached_life = 10;
        trail_count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_RED_BURST:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, point);
        reach = random_fraction() * 0.5F + 1.5F;
        life = 50;
        count = 3;
        attached_life = 10;
        trail_count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_YELLOW_BURST:
        vector_set(&color, 255.0F, 255.0F, 150.0F, 255.0F);
        vector_copy3(&start, point);
        reach = random_fraction() * 0.5F + 1.5F;
        life = 50;
        attached_life = 10;
        count = 3;
        trail_count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ALPHA;
        particle.unit = 0;
        break;
    case EFFECT_STREAKS_LONG_RED_BURST:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, point);
        reach = random_fraction() * 0.5F + 4.5F;
        life = 220;
        count = 5;
        attached_life = 10;
        trail_count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_PARRY:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, point);
        reach = random_fraction() + 1.0F;
        life = 120;
        attached_life = 10;
        trail_count = 2;
        count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_SMALL_PARRY:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, point);
        reach = (random_fraction() + 1.0F) * 0.5F;
        life = 80;
        attached_life = 8;
        trail_count = 2;
        count = 2;
        attached_period = 1;
        vector_copy3(&particle.trail[EFFECT_STREAKS_DIRECTION_POINT],
                     direction);
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_OUTWARD:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, &unit_start);
        reach = 0.6F;
        life = 120;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        count = 2;
        attached_period = 1;
        trail_count = 4;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_SPIRAL:
        vector_set(&color, 200.0F, 200.0F, 200.0F, 255.0F);
        vector_copy3(&start, &unit_start);
        reach = 0.6F;
        life = 120;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        count = 2;
        attached_period = 1;
        trail_count = 4;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_INWARD_CONE: {
        // matrix is part 2's turn in the world, placed at the part's point
        __declspec(align(16)) Matrix matrix;
        matrix_copy(&matrix, &unit->matrices[0]);
        vector_copy((Vector *)&matrix._41, &unit->positions[0]);
        matrix_product(&matrix, &unit->matrices[UNIT_OWN_MATRICES + 2],
                       &matrix);
        vector_copy((Vector *)&matrix._41, &unit->points[2]);
        vector_copy3(&start, &effect_part_2_point);
        point_transform(&start.x, &start.x, &matrix);
        vector_subtract(&way, &start, &unit->points[2]);
        vector_normalize(&way, &way);
        vector_add(&start, &way, &start);
        vector_set(&color, 50.0F, 50.0F, 0.0F, 50.0F);
        reach = 1.0F;
        life = 120;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        count = 1;
        attached_period = 1;
        trail_count = 4;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    }
    case EFFECT_STREAKS_KAEN_BALL:
        vector_set(&color, 255.0F, 25.0F, 25.0F, 50.0F);
        vector_copy3(&start, point);
        reach = point->w;
        life = 50;
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        count = 1;
        trail_count = 2;
        attached_period = 1;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    case EFFECT_STREAKS_COLOUR_SPRAY:
        // vars[0].w sets trail width. angles stores RGB for particle_step_trail
        particle.vars[0].w = 1.3F;
        count = 20;
        life = 120;
        reach = random_fraction() * (3.6F - 2.4F) + 2.4F;
        vector_copy3(&particle.angles, direction);
        // @bug uninitialized: vector_copy3 leaves color.w unset. all twenty
        // particles use a stack value for alpha until particle_step_trail
        // updates their colour
        vector_copy3(&color, direction);
#ifdef NGB_ARM64
        // choose the alpha that particle_step_trail gives at start
        color.w = 255.0F;
#endif
        vector_copy3(&start, point);
        attached_life = PARTICLE_LIFE_UNTIL_REMOVED;
        trail_count = 2;
        attached_period = 1;
        particle.blend = BLEND_MODE_ADD_ALPHA;
        break;
    }
    particle.color = color_pack(&color.x);
    particle.fall = 0.0F;
    particle.trail_count = trail_count;
    particle.tied_to_unit = 0;
    particle.model = trail_particles->model;
    particle.meshes = trail_particles->meshes;
    particle.reach = reach;
    if (attach) {
        particle.effect_unit = unit;
        particle.effect_period = attached_period;
        particle.visible = 0;
        particle.life = attached_life;
    } else {
        particle.life = life;
    }
    for (int i = 0; i < count; i++) {
        switch (pattern) {
        case EFFECT_STREAKS_INWARD:
            vector_random_sphere(&particle.velocity, reach);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_set_length(&particle.velocity, &particle.velocity,
                              -((random_fraction() - 0.5F) * 0.01F + 0.02F));
            break;
        case EFFECT_STREAKS_OUTWARD:
            vector_random_sphere(&particle.velocity, reach);
            vector_normalize(&way, &particle.velocity);
            vector_scale(&particle.velocity, &way, random_fraction() * 0.5F);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_scale(&particle.velocity, &way,
                         (random_fraction() - 0.5F) * 0.01F + 0.02F);
            break;
        // both charge bursts start one unit from the centre. the first velocity
        // is overwritten but consumes a random number
        case EFFECT_STREAKS_CHARGE_RISING:
            vector_random_sphere(&particle.velocity, reach);
            vector_normalize(&way, &particle.velocity);
            vector_scale(&particle.velocity, &way, random_fraction() * 0.5F);
            vector_add(&particle.position, &way, &start);
            vector_scale(&particle.velocity, &way,
                         (random_fraction() - 0.5F) * 0.08F + 0.21F);
            break;
        case EFFECT_STREAKS_CHARGE_FULL:
            vector_random_sphere(&particle.velocity, reach);
            vector_normalize(&way, &particle.velocity);
            vector_scale(&particle.velocity, &way, random_fraction() * 0.5F);
            vector_add(&particle.position, &way, &start);
            vector_scale(&particle.velocity, &way,
                         (random_fraction() - 0.5F) * 0.08F + 0.21F);
            break;
        case EFFECT_STREAKS_PARRY:
        case EFFECT_STREAKS_SMALL_PARRY:
            vector_random_hemisphere(&particle.velocity, direction, reach);
            vector_normalize(&way, &particle.velocity);
            vector_scale(&particle.velocity, &way, random_fraction() * 0.5F);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_scale(&particle.velocity, &way,
                         (random_fraction() - 0.5F) * 0.08F + 0.21F);
            break;
        // velocity starts as out, a random point about y, rotated so that y
        // would lie along direction
        //
        // @hack spelling: the hit and coloured burst cases close their scopes
        // before the end of the case
        case EFFECT_STREAKS_HIT:
        case EFFECT_STREAKS_ROD_HIT: {
            Vector out;
            Vector along;
            Vector side;
            __declspec(align(16)) Matrix matrix;
            float turn = RANDOM_FRACTION() * TURN_RADIANS;
            float climb = RANDOM_FRACTION() * CLIMB_SPAN - TURN_RADIANS / 8;
            vector_polar(&out, turn, climb, reach);
            vector_normalize(&along, direction);
            vector_cross_inline(&side, &axis_y, &along);
            vector_normalize(&side, &side);
            matrix_copy_inline(&matrix, &matrix_base);
            matrix_rotate_axis_angle_in_inline(
                &matrix, &side.x, vector_angle_units(&axis_y, &along));
            point_transform_inline(&particle.velocity.x, &out.x, &matrix);
        }
            vector_normalize(&way, &particle.velocity);
            vector_scale(&particle.velocity, &way, random_fraction() * 0.5F);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_scale(&particle.velocity, &way,
                         (random_fraction() - 0.5F) * 0.1F + 0.08F);
            particle.fall = 0.19F;
            break;
        // the ring lies perpendicular to the character's y axis. the second
        // particle adds its random spin to the first particle's spin
        case EFFECT_STREAKS_SPIRAL: {
            Vector up;
            Vector side;
            vector_normalize(
                &up, (Vector *)&character_infos[unit->record].matrices[0]._21);
            vector_scale(&particle.velocity, &up,
                         (random_fraction() - 0.5F) * 0.01F + 0.02F);
            // @hack redundant: position set to start, which the transform
            // below overwrites unread
            vector_copy3(&particle.position, &start);
            particle.angles.x = (random_fraction() - 0.5F) * TURN_RADIANS;
            particle.spin.x += random_fraction() * (TURN_RADIANS / 64);
            vector_cross_inline(&side, &axis_y, &up);
            vector_normalize(&side, &side);
            matrix_push_base();
            floats3_copy(&matrix_current._41, &start.x);
            matrix_scale(reach, reach, reach);
            matrix_rotate_axis_inline(&side.x,
                                      vector_angle_units(&axis_y, &up));
            matrix_rotate_y_radians(particle.angles.x);
            matrix_current_transform_point(&particle.position.x, &axis_x.x);
            matrix_pop(1);
            break;
        }
        case EFFECT_STREAKS_INWARD_CONE:
            vector_random_cone(&particle.velocity, &way, reach,
                               TURN_RADIANS / 8);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_set_length(&particle.velocity, &particle.velocity,
                              -((random_fraction() - 0.5F) * 0.01F + 0.02F));
            break;
        case EFFECT_STREAKS_BLUE_BURST:
        case EFFECT_STREAKS_RED_BURST:
        case EFFECT_STREAKS_YELLOW_BURST:
        case EFFECT_STREAKS_LONG_RED_BURST: {
            Vector out;
            Vector along;
            Vector side;
            __declspec(align(16)) Matrix matrix;
            float turn = RANDOM_FRACTION() * TURN_RADIANS;
            float climb = RANDOM_FRACTION() * QUARTER_TURN_RADIANS;
            vector_polar(&out, turn, climb, reach);
            vector_normalize(&along, direction);
            vector_cross_inline(&side, &axis_y, &along);
            vector_normalize(&side, &side);
            matrix_copy_inline(&matrix, &matrix_base);
            matrix_rotate_axis_angle_in_inline(
                &matrix, &side.x, vector_angle_units(&axis_y, &along));
            point_transform_inline(&particle.velocity.x, &out.x, &matrix);
        }
            vector_normalize(&way, &particle.velocity);
            vector_scale(&particle.velocity, &way, random_fraction() * 0.5F);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_scale(&particle.velocity, &way,
                         (random_fraction() - 0.5F) * 0.1F + 0.06F);
            particle.fall = 0.13F;
            break;
        case EFFECT_STREAKS_KAEN_BALL:
            vector_random_sphere(&particle.velocity, reach);
            vector_add(&particle.position, &particle.velocity, &start);
            vector_set_length(&particle.velocity, &particle.velocity,
                              -(((random_fraction() - 0.5F) * 0.01F + 0.04F) *
                                (reach + 0.5F) * (2.0F / 3.0F)));
            break;
        case EFFECT_STREAKS_COLOUR_SPRAY:
#ifdef NGB_ARM64
        {
            // msvc takes the arguments from right to left
            float speed = random_fraction() * 0.14F + 0.05F;
            float distance = random_fraction() * 0.15F;
            vector_random_spray(&way, &particle.velocity, distance, speed);
        }
#else
            vector_random_spray(&way, &particle.velocity,
                                random_fraction() * 0.15F,
                                random_fraction() * 0.14F + 0.05F);
#endif
            vector_add(&particle.position, &way, &start);
            break;
        }
        vector_copy3(&particle.velocity_scale, &start);
        vector_copy3(&particle.size, &start);
        for (int j = 0; j < particle.trail_count; j++) {
            vector_copy3(&particle.trail[j], &particle.position);
        }
        particle_emit(trail_particles, &particle, &spread.x);
    }
}
