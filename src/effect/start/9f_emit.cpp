// particles that EFFECT_HYOGA_PIECES emits at age 60 when the draw
// queue has room

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "effect/effect.h"
#include "effect/start.h"
#include "effect/update.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define EFFECT_HYOGA_PIECES_EMIT_SOUND                                         \
    BANK_SOUND_NUMBER(SOUND_BANK_ITEM, ITEM_HYOGA_1, 0)

// launch pieces from the selected parts. the final ten particles can leave any
// part. play the sound at the last particle
void effect_hyoga_pieces_emit(Effect *effect)
{
    // @hack redundant: a table for each arm of level's tests, which hold the
    // same meshes. level is 0, so the low ones are taken
    short later_low[3] = {10, 11, 12};
    short later_high[3] = {10, 11, 12};
    short first_low[3] = {13, 14, 15};
    short first_high[3] = {13, 14, 15};
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    if (part_draw_count_before * (1.0F / PART_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    int count = float_to_int(effect->hyoga_pieces.placement_count);
    if (!count) {
        count = 3;
    }
    // @hack redundant: room for 50 parts, of which at most 3 are used
    int parts[50];
    for (int i = 0; i < count; i++) {
        parts[i] = float_to_int(effect->hyoga_pieces.placements[i].y);
    }
    short part_count = model_part_count(effect->unit->model);

    Particle particle;
    particle_reset(&particle);
    meshes_08_particles->meshes_end = PARTICLE_MESHES_REMOVE;
    meshes_08_particles->wind = 0.0F;
    particle.meshes = 0;
    particle.fall = 0.3F;
    particle.life = 60;
    // @hack redundant: the colour, faces_camera, alpha and bounce stored as
    // particle_reset left them
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.kind = EFFECT_HYOGA_PIECES;
    particle.sets_states = 1;
    particle.faces_camera = 0;
    particle.alpha = 1.0F;
    particle.bounce = 0.0F;
    int thrown = 0;
    int total = count * 7;
    float radius;
    float speed;
    for (; thrown < total; thrown++) {
        Vector spread = {0.0F};
        radius = (RANDOM_FRACTION() + 1.0F) * 0.1F;
        float turn = RANDOM_FRACTION() * TURN_DEGREES;
        Vector *at = &effect->unit->points[parts[rand() % count]];
        D3DVECTOR point = {at->x, at->y, at->z};
        float radians = angle_radians(angle_from_degrees_by_reciprocal(turn));
        particle.position.y = point.y + 0.05F;
        particle.position.x = point.x + sin(radians) * radius;
        particle.position.z = point.z + cos(radians) * radius;
        speed = RANDOM_FRACTION() * 0.07F + 0.02F;
        float rise = RANDOM_FRACTION() * 0.08F + 0.02F;
        float heading = angle_radians(
            angle_from_degrees_by_reciprocal(RANDOM_FRACTION() * TURN_DEGREES));
        particle.velocity.y = rise;
        particle.velocity.x = sin(heading) * speed;
        particle.velocity.z = cos(heading) * speed;
        particle.spin.x = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 20);
        particle.spin.y = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 20);
        particle.spin.z = (RANDOM_FRACTION() - 0.5F) * (TURN_RADIANS / 20);
        vector_set(&particle.size, 2.0F, 2.0F, 2.0F, 1.0F);
        // @hack type: all four indexes below cast rand() to unsigned int before
        // % 3. rand() % 3 needs no cast
        if (thrown < total * 2 / 5) {
            if (effect->level < 3) {
                particle.mesh = first_low[(unsigned int)rand() % 3];
            } else {
                particle.mesh = first_high[(unsigned int)rand() % 3];
            }
        } else {
            if (effect->level < 3) {
                particle.mesh = later_low[(unsigned int)rand() % 3];
            } else {
                particle.mesh = later_high[(unsigned int)rand() % 3];
            }
        }
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
    particle.mesh = 16;
    particle.faces_camera = 1;
    particle.spin.x = 0.0F;
    particle.spin.y = 0.0F;
    particle.spin.z = 0.0F;
    for (int i = 0; i < 10; i++) {
        Vector spread = {0.0F};
        radius = (RANDOM_FRACTION() + 1.0F) * 0.1F;
        float turn = RANDOM_FRACTION() * TURN_DEGREES;
        Vector *at = &effect->unit->points[rand() % part_count];
        D3DVECTOR point = {at->x, at->y, at->z};
        float radians = angle_radians(angle_from_degrees_by_reciprocal(turn));
        particle.position.y = point.y + 0.05F;
        particle.position.x = point.x + sin(radians) * radius;
        particle.position.z = point.z + cos(radians) * radius;
        speed = RANDOM_FRACTION() * 0.07F + 0.02F;
        float rise = RANDOM_FRACTION() * 0.08F + 0.02F;
        float heading = angle_radians(
            angle_from_degrees_by_reciprocal(RANDOM_FRACTION() * TURN_DEGREES));
        particle.velocity.y = rise;
        particle.velocity.x = sin(heading) * speed;
        particle.velocity.z = cos(heading) * speed;
        particle.angles.z = RANDOM_FRACTION() * QUARTER_TURN_RADIANS;
        float size = (RANDOM_FRACTION() * 0.4F) + 0.4F;
        vector_set(&particle.size, size, size, size, 1.0F);
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
    effect_sound(EFFECT_HYOGA_PIECES, EFFECT_HYOGA_PIECES_EMIT_SOUND,
                 &particle.position, effect->unit - units, 0);
}
