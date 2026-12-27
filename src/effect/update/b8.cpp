// the update of EFFECT_KASEK

#include <math.h>
#include <stdlib.h>
#include "effect/effect.h"
#ifdef NGB_ARM64
#include "effect/turn_order.h"
#endif
#include "effect/update.h"
#include "file/loaded.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "render/texture_animation.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// play_steps of the last animation update. only the first effect of this kind
// advances textures each step, even if another uses a different model
int effect_kasek_animated_at = 0;

void effect_kasek_limb_update(Effect *effect);

void effect_kasek_update(Effect *effect)
{
    switch (effect->unit->kind) {
    case CHAR_KASEK:
    case CHAR_KAS_F:
        effect_kasek_limb_update(effect);
    }
}

#define EFFECT_KASEK_FADE_AFTER 50
#define EFFECT_KASEK_THROW_AFTER 46
#define EFFECT_KASEK_THROW_BEFORE 53
#define EFFECT_KASEK_FLICKER_TURN (TURN_RADIANS / 6)
#define EFFECT_KASEK_SPIN (TURN_RADIANS / 100)

// emit from the curved surface of a cylinder around the limb. all 32 meshes
// need nodes because the animation loop dereferences each one
void effect_kasek_limb_update(Effect *effect)
{
    Vector rim;
    short meshes[32] = {
        0x6c, 0x4e, 0x68, 0x66, 0x64, 0x62, 0x5e, 0x60, 0x6d, 0x4f, 0x69,
        0x67, 0x65, 0x63, 0x5f, 0x61, 0x6e, 0x6a, 0x5c, 0x5a, 0x58, 0x56,
        0x52, 0x54, 0x6f, 0x6b, 0x5d, 0x5b, 0x59, 0x57, 0x53, 0x55,
    };
    if (effect_kasek_animated_at != play_steps) {
        for (unsigned int i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            ModelNode *node = model_node_find_inline(effect->model, meshes[i]);
            if (node->animations) {
                texture_animations_tick_inline(node->animations);
            }
            texture_animations_queue(&node->states, node->animations);
        }
        effect_kasek_animated_at = play_steps;
    }
    if (effect->age > EFFECT_KASEK_FADE_AFTER) {
        int past = effect->age - EFFECT_KASEK_FADE_AFTER;
        float alpha = 1.0F -
                      past / (float)(effect->life - EFFECT_KASEK_FADE_AFTER) +
                      sin(past * EFFECT_KASEK_FLICKER_TURN) * 0.1F;
        effect->kasek.alpha = alpha;
        LEVEL_CLAMP(effect->kasek.alpha);
    }
    Vector end;
    vector_scale(&end, &axis_x, effect->kasek.limb_length);
    matrix_load_at(&effect->unit->matrices[0], effect->unit->position);
    matrix_product(&matrix_current,
                   &effect->unit->matrices[UNIT_OWN_MATRICES +
                                           effect->kasek_words.throw_part],
                   &matrix_current);
    matrix_transform_point(&matrix_current, &end.x, &end.x);
    Vector centre;
    centre.x = matrix_current.m[12];
    centre.y = matrix_current.m[13];
    centre.z = matrix_current.m[14];
    Vector axis;
    vector_subtract(&axis, &end, &centre);
    if (effect->age <= EFFECT_KASEK_THROW_AFTER ||
        effect->age >= EFFECT_KASEK_THROW_BEFORE) {
        return;
    }
    Vector spread;
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    spread.w = 0.0F;
    for (int n = 0; n < 3; n++) {
        Vector at;
        vector_random_cylinder(&at, &rim, &centre, &axis,
                               effect->kasek.limb_radius);
        Particle particle;
        particle_reset(&particle);
        floats3_copy(&particle.position.x, &at.x);
        // @hack redundant: the code copies rim to velocity, then the throw sets
        // all of velocity, here and below
        floats3_copy(&particle.velocity.x, &rim.x);
        particle.kind = EFFECT_HIT_DEBRIS;
        particle.life = 60;
        // @hack redundant: here and below, the color and sets_states stores
        // repeat what particle_reset leaves
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.2F;
        particle.model = (Model *)loaded_files[LOADED_MODEL].data;
        particle.meshes = 0;
        particle.mesh = 0x88;
        float speed;
        int tilt;
        float degrees;
        int heading;
        float cosine;
        float sine;
        for (int k = 0; k < 2; k++) {
            turn_set(&particle.angles,
                     (random_fraction() - 0.5F) * TURN_RADIANS,
                     (random_fraction() - 0.5F) * TURN_RADIANS,
                     (random_fraction() - 0.5F) * TURN_RADIANS);
            turn_set(&particle.spin,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN);
            speed = (rand() / (RAND_MAX + 1.0F)) * 0.05F;
            tilt = angle_from_degrees_by_reciprocal(
                random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
            degrees = random_fraction() * TURN_DEGREES;
            heading = angle_from_degrees_by_reciprocal(degrees);
            cosine = (float)cos((double)angle_radians(tilt));
            sine = (float)sin((double)angle_radians(tilt));
            // here and below, velocity.w is the throw's ground speed
            particle.velocity.w = cosine * speed;
            particle.velocity.y = sine * speed;
            cosine = (float)cos((double)angle_radians(heading));
            sine = (float)sin((double)angle_radians(heading));
            particle.velocity.x = cosine * particle.velocity.w;
            particle.velocity.z = sine * particle.velocity.w;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 0.4F + 0.2F;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
        particle_reset(&particle);
        floats3_copy(&particle.position.x, &at.x);
        floats3_copy(&particle.velocity.x, &rim.x);
        particle.kind = EFFECT_HIT_DEBRIS;
        particle.life = 30;
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.2F;
        particle.model = (Model *)loaded_files[LOADED_MODEL].data;
        particle.meshes = 0;
        particle.mesh = 0x89;
        for (int k = 0; k < 2; k++) {
            turn_set(&particle.angles,
                     (random_fraction() - 0.5F) * TURN_RADIANS,
                     (random_fraction() - 0.5F) * TURN_RADIANS,
                     (random_fraction() - 0.5F) * TURN_RADIANS);
            turn_set(&particle.spin,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN);
            speed = (rand() / (RAND_MAX + 1.0F)) * 0.1F;
            tilt = angle_from_degrees_by_reciprocal(
                random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
            degrees = random_fraction() * TURN_DEGREES;
            heading = angle_from_degrees_by_reciprocal(degrees);
            cosine = (float)cos((double)angle_radians(tilt));
            sine = (float)sin((double)angle_radians(tilt));
            particle.velocity.w = cosine * speed;
            particle.velocity.y = sine * speed;
            cosine = (float)cos((double)angle_radians(heading));
            sine = (float)sin((double)angle_radians(heading));
            particle.velocity.x = cosine * particle.velocity.w;
            particle.velocity.z = sine * particle.velocity.w;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 0.3F + 0.6F;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
        particle_reset(&particle);
        floats3_copy(&particle.position.x, &at.x);
        floats3_copy(&particle.velocity.x, &rim.x);
        particle.kind = EFFECT_HIT_DEBRIS;
        particle.life = 40;
        particle.color = OPAQUE_WHITE;
        particle.fall = -0.1F;
        particle.model = (Model *)loaded_files[LOADED_MODEL].data;
        particle.meshes = 0;
        particle.mesh = 0x87;
        particle.faces_camera = 1;
        particle.sets_states = 0;
        for (int k = 0; k < 4; k++) {
            turn_set(&particle.angles,
                     (random_fraction() - 0.5F) * TURN_RADIANS, 0.0F, 0.0F);
            turn_set(&particle.spin,
                     (random_fraction() - 0.5F) * EFFECT_KASEK_SPIN, 0.0F,
                     0.0F);
            speed = (rand() / (RAND_MAX + 1.0F)) * 0.01F;
            tilt = angle_from_degrees_by_reciprocal(
                random_fraction() * (TURN_DEGREES / 2) - TURN_DEGREES / 4);
            degrees = random_fraction() * TURN_DEGREES;
            heading = angle_from_degrees_by_reciprocal(degrees);
            cosine = (float)cos((double)angle_radians(tilt));
            sine = (float)sin((double)angle_radians(tilt));
            particle.velocity.w = cosine * speed;
            particle.velocity.y = sine * speed;
            cosine = (float)cos((double)angle_radians(heading));
            sine = (float)sin((double)angle_radians(heading));
            particle.velocity.x = cosine * particle.velocity.w;
            particle.velocity.z = sine * particle.velocity.w;
            particle.size.x = particle.size.y = particle.size.z =
                random_fraction() * 0.45F + 0.9F;
            particle_emit(meshes_08_particles, &particle, &spread.x);
        }
    }
}
