// the starts of EFFECT_FURAU_ICE, EFFECT_BONE_TAIL, EFFECT_BONE_BURST and
// EFFECT_GROUND_BURST. EFFECT_GROUND_BURST throws a splash on water, and puffs
// and pieces elsewhere

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "effect/effect.h"
#include "effect/matrix.h"
#include "effect/start.h"
#include "file/loaded.h"
#include "game/frame.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/unit.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/model.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "render/color.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_ground_burst_dry_start(Effect *effect, Unit *unit,
                                   const EffectGroundBurstStart *start);
void effect_ground_burst_water_start(Effect *effect,
                                     const EffectGroundBurstStart *start);

#define EFFECT_FURAU_ICE_STAND_SOUND                                           \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_FURAU, 0xd) |                \
     SOUND_CUT_BY_HIT)

// variant must not be null
void effect_furau_ice_start(Effect *effect, Unit *unit,
                            const unsigned short *variant)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    effect->other = carrier;
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
    } else {
        effect->model = carrier->model;
        effect->start_data = (void *)variant; // nothing reads it
        effect->animates = 0;
        effect->variant = *variant;
        effect->bound = 0;
        effect->furau_ice_words.last_move = effect->unit->move;
        switch (effect->variant) {
        case EFFECT_FURAU_ICE_PIECE: {
            effect->life = 24;
            Vector forward;
            floats3_copy(&forward.x, &carrier->matrices[0].m[MATRIX_ROW_Z]);
            __declspec(align(16)) Matrix aim;
            matrix_aim(&aim, AXIS_Y, &axis_y, AXIS_Z, &forward);
            matrix_angle_radians_xyz(&effect->angles[0], &aim);
            effect->angles[2] +=
                (random_fraction() - 0.5F) * (TURN_RADIANS / 8);
            floats3_copy(&effect->position.x, effect->unit->position);
            float scale = (random_fraction() * 0.2F + 0.3F) * 0.8F;
            vector_set(&effect->furau_ice.mesh_scale, scale, scale, scale,
                       scale);
            break;
        }
        case EFFECT_FURAU_ICE_STAND:
            effect->life = 60;
            matrix_angle_radians_xyz(&effect->angles[0],
                                     &camera_matrices.rotation);
            floats3_copy(&effect->position.x, effect->unit->position);
            vector_set(&effect->furau_ice.mesh_scale, 0.8F, 0.8F, 0.8F, 0.8F);
            floats4_set(&effect->furau_ice.grown_mesh_alpha, 0.0F, 0.0F, 0.0F,
                        0.0F);
            vector_set(&effect->furau_ice.mesh_turns, 0.0F, 0.0F, 0.0F, 0.0F);
            floats4_set(&effect->furau_ice.crossed_mesh_alpha, 0.0F, 0.0F, 0.0F,
                        0.0F);
            vector_set(&effect->furau_ice.unk_60, 1.0F, 2.0F, 1.0F, 2.0F);
            effect->furau_ice.grown_mesh_turn =
                random_fraction() * HALF_TURN_RADIANS;
            effect_sound(EFFECT_FURAU_ICE, EFFECT_FURAU_ICE_STAND_SOUND,
                         &effect->position, effect->unit - units, 0);
            break;
        case EFFECT_FURAU_ICE_TRAIL:
            effect->life = steps_per_second * 5;
            floats3_copy(&effect->position.x, effect->unit->position);
            break;
        }
    }
}

#define EFFECT_BONE_TAIL_START_SOUND                                           \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_KASEK, 0xf)

void effect_bone_tail_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(effect->unit);
    if (carrier && carrier->family == UNIT_CHARACTER &&
        carrier->kind == CHAR_KASEK) {
        effect->other = carrier;
    } else {
        effect->other = 0;
    }
    effect->bound = 1;
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->bone_tail.tail_scale, 1.0F, 1.0F, 0.0F, 1.0F);
    vector_set(&effect->bone_tail.late_scales[0], 0.0F, 0.0F, 0.0F, 1.0F);
    vector_set(&effect->bone_tail.late_scales[1], 0.0F, 0.0F, 0.0F, 1.0F);
    effect_sound(EFFECT_BONE_TAIL, EFFECT_BONE_TAIL_START_SOUND,
                 &unit->positions[0], unit - units, 0);
}

#define EFFECT_BONE_BURST_RUMBLE_KIND 0x249
#define EFFECT_BONE_BURST_RUMBLE_PRIORITY 5

// other must be non-null. angles[1] measures the tilt between local z and its
// horizontal projection. the sign is negative when local x points away from
// that projection
void effect_bone_burst_start(Effect *effect, Unit *unit, Unit *other)
{
    effect->model = unit->model;
    effect->animates = 0;
    effect->life = 71;
    vector_copy3(&effect->position, &other->positions[0]);
    vector_set(&effect->bone_burst.first_scale, 0.5F, 1.0F, 0.5F, 1.0F);
    vector_set(&effect->bone_burst.second_scale, 0.75F, 1.0F, 0.75F, 1.0F);
    vector_set(&effect->bone_burst.tall_scale, 0.5F, 0.25F, 0.5F, 1.0F);
    vector_set(&effect->bone_burst.unk_50, 0.0F, 0.1F, 0.0F, 1.0F);
    matrix_load_at(&unit->matrices[0], unit->position);
    Vector direction;
    vector_normalize(&direction, (Vector *)&unit->matrices[0].m[MATRIX_ROW_Z]);
    vector_copy3(&effect->bone_burst.direction, &direction);
    matrix_turn_and_tilt(&effect->angles[0], &effect->angles[1], &axis_z,
                         &effect->bone_burst.direction, &unit->matrices[0]);
    Vector flat;
    vector_set(&flat, effect->bone_burst.direction.x, 0.0F,
               effect->bone_burst.direction.z, 0.0F);
    if (vector_dot_inline((Vector *)&unit->matrices[0].m[MATRIX_ROW_X],
                          &flat) >= 0.0F) {
        effect->angles[1] = vector_angle_radians(
            (Vector *)&unit->matrices[0].m[MATRIX_ROW_Z], &flat);
    } else {
        effect->angles[1] = -vector_angle_radians(
            (Vector *)&unit->matrices[0].m[MATRIX_ROW_Z], &flat);
    }
    EffectGroundBurstStart start;
    vector_copy3(&start.position, &effect->position);
    vector_copy3(&start.normal, (Vector *)&unit->matrices[0].m[MATRIX_ROW_Y]);
    start.variant = 1;
    // @bug logic: effect_ground_burst_start replaces the 71-step lifetime with
    // 2. on dry ground the effect ends at age 3, well before the 15-step growth
    // finishes. in water it inherits the splash lifetime of 60 and the shared
    // effects model
    effect_ground_burst_start(effect, unit, &start);
    rumble_request_set(player_pads[0], EFFECT_BONE_BURST_RUMBLE_KIND,
                       EFFECT_BONE_BURST_RUMBLE_PRIORITY, unit - units,
                       &effect->position.x);
}

// start must not be null. the effect's life is 2 unless a volume of water or
// of splash holds start's position. unit is not read
void effect_ground_burst_start(Effect *effect, Unit *unit,
                               const EffectGroundBurstStart *start)
{
    effect->life = 2;
    effect->animates = 0;
    unsigned char kind = volumes_kind_at(&start->position.x, 0, 0, 0, 0);
    if (kind == VOLUME_WATER || kind == VOLUME_SPLASH) {
        effect_ground_burst_water_start(effect, start);
    } else {
        effect_ground_burst_dry_start(effect, unit, start);
    }
}

// the variant in start sets the amount thrown and the lifetime of the puffs
// @hack link: nothing reads unit, so the signature could drop it. the unused
// parameter keeps unit pushed where effect_start and effect_start_at call
// effect_ground_burst_start
void effect_ground_burst_dry_start(Effect *effect, Unit *unit,
                                   const EffectGroundBurstStart *start)
{
    Model *model = (Model *)loaded_files[LOADED_MODEL].data;
    if (!start) {
        return;
    }
    ParticleList *list = slow_banded_particles;
    if (!list) {
        return;
    }
    unsigned short scattered;
    unsigned short ringed;
    unsigned short dropped;
    short life;
    switch (start->variant) {
    case 1:
        scattered = 6;
        ringed = 3;
        dropped = 4;
        life = 90;
        break;
    case 2:
        scattered = 12;
        ringed = 6;
        dropped = 8;
        life = 100;
        break;
    case 5:
        scattered = 0;
        ringed = 12;
        dropped = 0;
        life = 180;
        break;
    default:
        scattered = 12;
        ringed = 6;
        dropped = 8;
        life = 180;
        break;
    }
    Particle particle;
    for (int i = 0; i < scattered; i++) {
        Vector spread = {0.0F};
        particle_reset(&particle);
        particle.life = life;
        // @hack redundant: here and in the next two loops, every pass sets
        // meshes_end and wind on the loop list. setting them once before each
        // loop is enough
        list->meshes_end = PARTICLE_MESHES_LOOP;
        list->wind = 0.0F;
        // @hack redundant: here and in the next two loops, the stores to the
        // colour, sets_states, fades_near and bounce repeat what particle_reset
        // left. so does the faces_camera store in the third loop
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.12F;
        particle.kind = EFFECT_GROUND_BURST;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.alpha = 0.0F;
        particle.model = list->model;
        particle.meshes = list->meshes;
        particle.mesh = list->meshes->first;
        particle.fades_near = 1;
        float scale = random_fraction() * 0.2F + 0.1F;
        float degrees = random_fraction() * TURN_DEGREES;
        float radians =
            angle_radians(angle_from_degrees_by_reciprocal(degrees));
        particle.position.y = effect->position.y + 0.05F;
        particle.position.x = sin(radians) * scale + effect->position.x;
        particle.position.z = cos(radians) * scale + effect->position.z;
        scale = random_fraction() * 0.005F;
        degrees = random_fraction() * TURN_DEGREES;
        radians = angle_radians(angle_from_degrees_by_reciprocal(degrees));
        // @hack redundant: here and in the next two loops, float casts on the x
        // and z speeds repeat the conversion that assignment performs
        particle.velocity.x = (float)(sin(radians) * scale);
        particle.velocity.y = random_fraction() * 0.15F + 0.01F;
        particle.velocity.z = (float)(cos(radians) * scale);
        particle.size.x = particle.size.y = particle.size.z = particle.size.w =
            random_fraction() + 2.5F;
        particle.bounce = 0.0F;
        particle_emit(list, &particle, &spread.x);
    }
    for (int i = 0; i < ringed; i++) {
        Vector spread = {0.0F};
        particle_reset(&particle);
        list->meshes_end = PARTICLE_MESHES_LOOP;
        list->wind = 0.0F;
        particle.life = life;
        particle.model = list->model;
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.01F;
        particle.kind = EFFECT_GROUND_BURST;
        particle.sets_states = 0;
        particle.faces_camera = 1;
        particle.alpha = 0.0F;
        particle.meshes = list->meshes;
        particle.mesh = list->meshes->first;
        particle.fades_near = 1;
        float scale = RANDOM_FRACTION() * 0.1F + 0.5F;
        float degrees = i * (TURN_DEGREES / 12);
        float radians =
            angle_radians(angle_from_degrees_by_reciprocal(degrees));
        particle.position.y = effect->position.y + 0.05F;
        particle.position.x = sin(radians) * scale + effect->position.x;
        particle.position.z = cos(radians) * scale + effect->position.z;
        scale = random_fraction() * 0.01F;
        // @hack redundant: heading copies degrees for the second conversion,
        // though degrees could be converted again
        float heading = degrees;
        radians = angle_radians(angle_from_degrees_by_reciprocal(heading));
        particle.velocity.x = (float)(sin(radians) * scale);
        particle.velocity.y = random_fraction() * 0.0125F;
        particle.velocity.z = (float)(cos(radians) * scale);
        particle.size.x = particle.size.y = particle.size.z = particle.size.w =
            random_fraction() + 2.0F;
        particle.bounce = 0.0F;
        particle_emit(list, &particle, &spread.x);
    }
    for (int i = 0; i < dropped; i++) {
        Vector spread = {0.0F};
        particle_reset(&particle);
        meshes_08_particles->meshes_end = PARTICLE_MESHES_HOLD;
        meshes_08_particles->wind = 0.0F;
        particle.life = 80;
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.3F;
        particle.model = model;
        particle.meshes = 0;
        particle.kind = EFFECT_GROUND_IMPACT;
        particle.sets_states = 0;
        particle.faces_camera = 0;
        particle.alpha = 0.0F;
        particle.mesh = 0x80;
        particle.fades_near = 1;
        float scale = (random_fraction() + 1.0F) * 0.1F;
        float degrees = random_fraction() * TURN_DEGREES;
        float radians =
            angle_radians(angle_from_degrees_by_reciprocal(degrees));
        particle.position.y = effect->position.y + 0.05F;
        particle.position.x = sin(radians) * scale + effect->position.x;
        particle.position.z = cos(radians) * scale + effect->position.z;
        scale = random_fraction() * 0.05F;
        degrees = random_fraction() * TURN_DEGREES;
        radians = angle_radians(angle_from_degrees_by_reciprocal(degrees));
        particle.velocity.x = (float)(sin(radians) * scale);
        particle.velocity.y = random_fraction() * 0.1F;
        particle.velocity.z = (float)(cos(radians) * scale);
        particle.spin.x = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 10);
        particle.spin.y = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 10);
        particle.spin.z = (random_fraction() - 0.5F) * (HALF_TURN_RADIANS / 10);
        float size = random_fraction() * 0.05F + 0.1F;
        particle.size.x = size;
        particle.size.y = size;
        particle.size.z = size;
        particle.size.w = 1.0F;
        particle.bounce = 0.0F;
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

// the splash: one particle of EFFECT_SPLASH and 24 drops. where start is null
// the effect's life is 2 and nothing is thrown
void effect_ground_burst_water_start(Effect *effect,
                                     const EffectGroundBurstStart *start)
{
    effect->life = 2;
    effect->animates = 0;
    if (!start) {
        return;
    }
    effect->bound = 0;
    effect->model = (Model *)loaded_files[LOADED_MODEL].data;
    effect->life = 60;
    vector_copy3(&effect->position, &start->position);
    // nothing reads vectors[0] for an EFFECT_GROUND_BURST. for an
    // EFFECT_BONE_BURST it is first_scale, which each update sets
    vector_copy3(&effect->vectors[0], &start->normal);
    effect->vectors[0].w = 0.5F;
    Vector velocity;
    Particle particle;
    particle_reset(&particle);
    vector_copy3(&particle.position, &start->position);
    meshes_splash_particles->wind = 0.0F;
    // surface is the far side of the volume that holds the point 0.05 below
    // start->position, measured along that volume's y axis
    Vector surface;
    floats3_copy(&surface.x, &particle.position.x);
    surface.y -= 0.05F;
    Vector volume_up;
    Vector to_far_side;
    // @bug uninitialized: the kind returned goes untested, and
    // effect_ground_burst_start tested start's position, not this point. where
    // no volume holds it, to_far_side is read unset
#ifdef NGB_ARM64
    // the xbox value is unknown. choose the point itself
    to_far_side = vector_zero;
#endif
    volumes_kind_at_up_y(&surface.x, &volume_up, &to_far_side);
    surface.x += to_far_side.x;
    surface.y += to_far_side.y;
    surface.z = surface.z + to_far_side.z;
    vector_copy3(&particle.position, &surface);
    particle.color = color_pack(effect_colors[SPLASH_COLOR]);
    particle.fall = 0.0F;
    // @hack redundant: here and at trail_count below, the value particle_reset
    // left stored again
    floats4_set(&particle.velocity.x, 0.0F, 0.0F, 0.0F, 0.0F);
    Vector spread;
    floats4_set(&spread.x, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.kind = EFFECT_SPLASH;
    particle.life = meshes_splash_particles->meshes->life;
    particle.mesh = meshes_splash_particles->meshes->first;
    particle.model = meshes_splash_particles->model;
    particle.meshes = meshes_splash_particles->meshes;
    floats4_set(&particle.size.x, 2.0F, 2.0F, 2.0F, 0.0F);
    particle.position.y -= 0.4F;
    particle_emit(meshes_splash_particles, &particle, &spread.x);
    vector_copy3(&particle.position, &surface);
    floats4_set(&spread.x, 0.1F, 0.1F, 0.1F, 1.0F);
    particle.trail_count = 1;
    particle.life = 50;
    particle.color = color_pack(effect_colors[DROPS_COLOR]);
    particle.fall = 0.2F;
    particle.kind = EFFECT_WATER_DROPS;
    particle.model = default_points->model;
    particle.meshes = default_points->meshes;
    for (int i = 0; i < 24; i++) {
        velocity.x = random_fraction() - 0.5F;
        velocity.y = random_fraction();
        velocity.z = random_fraction() - 0.5F;
        vector_normalize(&velocity, &velocity);
        vector_scale(&velocity, &velocity, 0.09F);
        vector_copy3(&particle.velocity, &velocity);
        particle_emit(default_points, &particle, &spread.x);
    }
}
