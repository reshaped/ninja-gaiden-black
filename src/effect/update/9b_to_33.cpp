// the updates of EFFECT_ARUMA_SHORT_GLOW and EFFECT_YOKU_BEAM,
// EFFECT_BEAM_BURST, EFFECT_BLAST_00, EFFECT_OK_LASER_BEAM,
// EFFECT_OK_LASER_BURST and EFFECT_BLADE_GLINT

#include <stdlib.h>
#include "effect/kinds.h"
#include "actor/actor.h"
#include "camera/view.h"
#include "character/state.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/update.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "math/curve.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/particle.h"
#include "render/texture_animation.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// EFFECT_ARUMA_S_ARU positions the short glow on part 0. both variants rotate
// with part 14
void effect_aruma_short_glow_update(Effect *effect)
{
    Vector from_part_14 = {0.0F, -0.25F, 0.2F, 1.0F};
    Vector from_part_0 = {0.0F, 0.75F, 0.3F, 1.0F};
    // @hack spelling: each arm repeats the push. a single push before the arms
    // covers them all
    if (effect->variant != EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_SHORT_GLOW) {
        matrix_stack_push();
        matrix_load_at(effect->unit->matrices, &effect->unit->points[14].x);
        matrix_multiply_rotation(
            matrix_current.m, matrix_current.m,
            effect->unit->matrices[UNIT_OWN_MATRICES + 14].m);
        point_transform_inline(&effect->position.x, &from_part_14.x,
                               &matrix_current);
    } else {
        matrix_stack_push();
        matrix_load_at(effect->unit->matrices, &effect->unit->points[0].x);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 effect->unit->matrices[UNIT_OWN_MATRICES].m);
        point_transform_inline(&effect->position.x, &from_part_0.x,
                               &matrix_current);
    }
    matrix_pop(1);
    unsigned short age = effect->age;
    unsigned short opaque_at = effect->aruma_glow_words.opaque_age;
    if (age < opaque_at) {
        effect->aruma_glow.glow_alpha = (1.0F / opaque_at) * age;
    } else if (age < effect->aruma_glow_words.fade_out_age) {
        effect->aruma_glow.glow_alpha = 1.0F;
        float grown =
            (1.0F / (effect->aruma_glow_words.fade_out_age - opaque_at)) *
            (age - opaque_at) * 0.5F;
        effect->aruma_glow.glow_scale.x = effect->aruma_glow.glow_scale.z =
            grown + 0.5F;
    } else {
        effect->aruma_glow.glow_alpha =
            1.0F -
            (1.0F / (effect->life - effect->aruma_glow_words.fade_out_age)) *
                (age - effect->aruma_glow_words.fade_out_age);
    }
}

// start_data is the point the beam ends at
void effect_yoku_beam_update(Effect *effect)
{
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->positions[0]);
    matrix_product(&matrix, &effect->unit->matrices[UNIT_OWN_MATRICES + 2],
                   &matrix);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->points[2]);
    Vector offset;
    vector_copy3(&offset, &effect_part_2_point);
    offset.x += (0.5F - random_fraction()) * 0.3F;
    point_transform_inline(&effect->position.x, &offset.x, &matrix);
    for (int i = 3; i > 0; i--) {
        vector_copy3(&effect->yoku_beam.ends[i],
                     &effect->yoku_beam.ends[i - 1]);
    }
    vector_copy3(&effect->yoku_beam.ends[0], (Vector *)effect->start_data);
    // @bug memory: without mesh 0x6f this reads animations through null
    ModelNode *node = model_node_find_inline(effect->model, 0x6f);
    if (node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    if (effect->age % 2 == 0) {
        effect_start(EFFECT_BEAM_BURST, effect->unit, effect->start_data, 1);
    }
    if (effect->age == 2) {
        effect_start(EFFECT_YOKU_BEAM_POINT, effect->unit, effect->start_data,
                     1);
    }
}

void effect_beam_burst_update(Effect *effect)
{
    Particle particle;
    if (effect->age == EFFECT_BEAM_BURST_START) {
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.kind = EFFECT_FUSE_SPARKS;
        effect_beam_burst_emit_pair(&particle, effect->unit);
        // @hack redundant: the kind stored again, as above
        particle.kind = EFFECT_FUSE_SPARKS;
        // @bug logic: effect_beam_burst_emit_pair can leave particle at its
        // second point, up to 1 away along x and z and up to 1 above the
        // effect. the four spinning particles then scatter around that point
        effect_beam_burst_emit_spinning(&particle, effect->unit);
    }
    if (effect->age > EFFECT_BEAM_BURST_START) {
        float share = 1.0F / effect->life;
        effect->beam_burst.mesh_scale.x += share * 1.5F;
        effect->beam_burst.mesh_scale.y +=
            (share * 2.25F) * effect->beam_burst.height_growth;
    }
    if (effect->age > 40 && effect->age < 47 && effect->age % 3 == 0) {
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.kind = EFFECT_BEAM_BURST;
        effect_beam_burst_emit_at_point(&particle, effect->unit,
                                        &effect->beam_burst.throw_point);
        effect->beam_burst.throw_point.y += 1.25F;
    }
}

// initial particle lifetime. from age 27 use twice the remaining steps to age
// 50
#define EFFECT_BLAST_00_PARTICLE_LIFE 48

// other is the item's carrier or owner, and must be a character. the particles
// start on the ground below the item, or at the item where none is found
void effect_blast_00_update(Effect *effect)
{
    Unit *other = effect->other;
    CharacterState *state = &character_states[other->record];
    // @hack redundant: a test of state, which is never null
    if (other->motion == 0x1b8 && state && state->move_steps > 100) {
        if (effect->age % 3 == 0 && effect->age > 4 && effect->age <= 45) {
            int life = EFFECT_BLAST_00_PARTICLE_LIFE;
            // @hack link: keep both ground probes inline. their local vectors
            // keep the lifetime passed to effect_blast_00_emit on the stack
            vector_copy3(&effect->position, &effect->unit->positions[0]);
            Vector from;
            Vector to;
            Vector point;
            vector_copy3(&from, &effect->position);
            vector_copy3(&to, &effect->position);
            from.y += 5.5F;
            to.y -= 10.0F;
            if (probe_segment(0, &from.x, &to.x, &point, 0, 0, 0)) {
                vector_copy3(&effect->position, &point);
            }
            if (effect->age > 26) {
                life = (50 - effect->age) * 2;
            }
            effect_blast_00_emit(&effect->position, effect->unit, -life);
            return;
        }
    }
    if (effect->age > 4 && effect->age <= 48 && effect->age % 3 == 0) {
        int life = EFFECT_BLAST_00_PARTICLE_LIFE;
        vector_copy3(&effect->position, &effect->unit->positions[0]);
        Vector from;
        Vector to;
        Vector point;
        vector_copy3(&from, &effect->position);
        vector_copy3(&to, &effect->position);
        from.y += 5.5F;
        to.y -= 10.0F;
        if (probe_segment(0, &from.x, &to.x, &point, 0, 0, 0)) {
            vector_copy3(&effect->position, &point);
        }
        if (effect->age > 26) {
            life = (50 - effect->age) * 2;
        }
        // @hack link: a second call changes the compiled body of
        // effect_blast_00_emit. repeat its body here
        Unit *unit = effect->unit;
        if (life >= 0) {
            effect_blast_00_emit_polar(unit, &effect->position, life);
        } else {
            effect_blast_00_emit_ring(&effect->position, unit, -life);
        }
    }
    if (effect->age == 8) {
        actor_start(effect->unit, 0x8000, 0);
    }
}

#define EFFECT_OK_LASER_BEAM_PUFF_LIFE 36

#define EFFECT_OK_LASER_BEAM_STOPPED_SOUND                                     \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARIO, 0x11) |                \
     SOUND_CUT_BY_HIT)

// other is the item and unit its carrier or owner. the beam extends 25 units
// along the item's z axis.
//
// a contact slot unused for the last two steps triggers bursts at every strike
// on that character, regardless of attacker. the same pair can trigger another
// burst by moving to a new slot
void effect_ok_laser_beam_update(Effect *effect)
{
    Vector offset = {0.0F, 0.1F, 0.1F, 1.0F};
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &effect->unit->matrices[0]);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->positions[0]);
    matrix_product(&matrix, &effect->unit->matrices[UNIT_OWN_MATRICES + 1],
                   &matrix);
    vector_copy((Vector *)&matrix.m[12], &effect->unit->points[1]);
    offset.x += (0.5F - random_fraction()) * 0.1F;
    point_transform_inline(&effect->position.x, &offset.x, &matrix);
    for (int i = 3; i > 0; i--) {
        vector_copy3(&effect->ok_laser_beam.ends[i],
                     &effect->ok_laser_beam.ends[i - 1]);
    }
    Vector along;
    vector_copy3(&along,
                 (Vector *)&((Unit *)effect->start_data)->matrices[0].m[8]);
    vector_set_length(&along, &along, 25.0F);
    vector_add(&effect->ok_laser_beam.ends[0], &effect->position, &along);
    // @bug memory: without mesh 0x28 this reads animations through null
    ModelNode *node = model_node_find_inline(effect->model, 0x28);
    if (node->animations) {
        texture_animations_tick(node->animations);
    }
    texture_animations_queue(&node->states, node->animations);
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        if (!effect->other->contacts[0].pairs[i].used ||
            effect->other->contacts[1].pairs[i].used ||
            effect->other->contacts[2].pairs[i].used) {
            continue;
        }
        Unit *touched = &units[effect->other->contacts[0].pairs[i].other];
        if (touched->family != UNIT_CHARACTER) {
            continue;
        }
        for (int j = 0; j < CONTACT_STRIKES; j++) {
            ContactStrike *slot = &touched->contacts[0].strikes[j];
            if (slot->used) {
                effect_body_puffs_emit_burst(touched, &slot->point.x, 0.3F,
                                             EFFECT_OK_LASER_BEAM_PUFF_LIFE);
            }
        }
    }
    if (effect->age == 25) {
        channels_stop(EFFECT_OK_LASER_BEAM_STOPPED_SOUND);
    }
}

// the item's move in which EFFECT_OK_LASER_BURST bursts
#define EFFECT_OK_LASER_BURST_MOVE 2
#define EFFECT_OK_LASER_BURST_LIFE 25
#define EFFECT_OK_LASER_BURST_LIFE_SPREAD 5

#define EFFECT_OK_LASER_BURST_BURST_SOUND                                      \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_ARIO, 0x12)

// until the burst, item_move holds the move the item had at the start. from
// then on it holds EFFECT_OK_LASER_BURST_DRAWING
void effect_ok_laser_burst_update(Effect *effect)
{
    Particle particle;
    if (effect->ok_laser_burst_words.item_move !=
        EFFECT_OK_LASER_BURST_DRAWING) {
        Unit *item = effect->other;
        bool gone = !item || item->family == UNIT_NO_FAMILY;
        if (gone) {
            effect_release(effect);
            return;
        }
        if (item->move == EFFECT_OK_LASER_BURST_MOVE) {
            particle_reset(&particle);
            particle.position.x = effect->position.x;
            particle.position.y = effect->position.y;
            particle.position.z = effect->position.z;
            particle.unit = effect->unit;
            particle.kind = EFFECT_FUSE_SPARKS;
            effect_beam_burst_emit_spinning(&particle, effect->unit);
            sound_start_once(
                sound_pick_variant(EFFECT_OK_LASER_BURST_BURST_SOUND), 0,
                effect->unit - units, &effect->unit->positions[0]);
            rumble_request_set(player_pads[0], EFFECT_BEAM_BURST_RUMBLE_KIND,
                               EFFECT_BEAM_BURST_RUMBLE_PRIORITY,
                               effect->unit - units, &effect->position.x);
            effect->age = 0;
            effect->life = rand() % EFFECT_OK_LASER_BURST_LIFE_SPREAD +
                           EFFECT_OK_LASER_BURST_LIFE;
            effect->ok_laser_burst_words.item_move =
                EFFECT_OK_LASER_BURST_DRAWING;
            effect->ok_laser_burst_words.burst_age = effect->age;
        }
        return;
    }
    float share = 1.0F / effect->life;
    effect->ok_laser_burst.upper_point.y += share * 1.6F;
    effect->ok_laser_burst.upper_scale += share * 4.5F;
    effect->ok_laser_burst.lower_scale += share * 7.5F;
    if (effect->age == effect->ok_laser_burst_words.burst_age + 8) {
        particle_reset(&particle);
        particle.position.x = effect->position.x;
        particle.position.y = effect->position.y;
        particle.position.z = effect->position.z;
        particle.unit = effect->unit;
        particle.kind = EFFECT_OK_LASER_BURST;
        effect_beam_burst_emit_at_point(&particle, effect->unit,
                                        &effect->ok_laser_burst.throw_point);
    }
}

// the effect runs along the blade, on four Catmull-Rom segments in the space of
// part 0. it stands 0.05 from the curve toward the camera
void effect_blade_glint_update(Effect *effect)
{
    float t = (1.0F / effect->life) * effect->age * 4.0F;
    const float path_x[7] = {0.12499F, 0.08273F,  0.0551F,  0.03559F,
                             0.01772F, -0.00015F, -0.00015F};
    const float path_z[7] = {1.01042F, 0.92434F, 0.82363F, 0.69369F,
                             0.43706F, 0.0846F,  -0.11194F};
    Vector path[7] = {
        {path_x[0], 0.0F, path_z[0], 0.0F}, {path_x[1], 0.0F, path_z[1], 0.0F},
        {path_x[2], 0.0F, path_z[2], 0.0F}, {path_x[3], 0.0F, path_z[3], 0.0F},
        {path_x[4], 0.0F, path_z[4], 0.0F}, {path_x[5], 0.0F, path_z[5], 0.0F},
        {path_x[6], 0.0F, path_z[6], 0.0F},
    };
    // no segment reads the eighth point
    Vector do_sw_path[8] = {
        {0.0F, -1.67887F, -0.4808F, 0.0F},
        {0.0F, -1.37887F, -0.3308F, 0.0F},
        {0.0F, -1.07887F, -0.1608F, 0.0F},
        {0.0F, -0.77887F, -0.0608F, 0.0F},
        {0.0F, -0.47887F, -0.0008F, 0.0F},
        {0.0F, -0.27887F, 0.00806F, 0.0F},
        {-0.01216F, -0.12134F, 0.00806F, 1.0F},
        {-0.01216F, 0.20134F, 0.00806F, 1.0F},
    };
    Vector *points = path;
    if (effect->unit->kind == ITEM_DO_SW) {
        points = do_sw_path;
    }
    int segment;
    if (t <= 1.0F) {
        segment = 0;
    } else if (t <= 2.0F) {
        segment = 1;
        t -= 1.0F;
    } else if (t <= 3.0F) {
        segment = 2;
        t -= 2.0F;
    } else {
        segment = 3;
        t -= 3.0F;
    }
    CurveSpan span;
    Vector *control = span.points;
    span.t = t;
    matrix_load_at(effect->unit->matrices, &effect->unit->positions[0].x);
    matrix_product(&matrix_current, &effect->unit->matrices[UNIT_OWN_MATRICES],
                   &matrix_current);
    matrix_transform_point(&matrix_current, &control[0].x, &points[segment].x);
    matrix_transform_point(&matrix_current, &control[1].x,
                           &points[segment + 1].x);
    matrix_transform_point(&matrix_current, &control[2].x,
                           &points[segment + 2].x);
    matrix_transform_point(&matrix_current, &control[3].x,
                           &points[segment + 3].x);
    Vector *point = &span.point;
    catmull_rom_point(point, &control[0], &control[1], &control[2], &control[3],
                      span.t);
    vector_copy3(&effect->position, point);
    Vector toward;
    toward.x = camera.position.x - point->x;
    toward.y = camera.position.y - point->y;
    toward.z = camera.position.z - point->z;
    vector_set_length(&toward, &toward, 0.05F);
    vector_add(&effect->position, &toward, &effect->position);
}
