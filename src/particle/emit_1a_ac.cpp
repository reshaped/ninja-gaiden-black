// the emitters of EFFECT_UNIT_IN_WATER, EFFECT_OUTWARD_PUFFS,
// EFFECT_WATER_DROPS, EFFECT_DA_RAIL, EFFECT_DA_STAMP, EFFECT_SPARK,
// EFFECT_BLOOD, EFFECT_HIT and EFFECT_SWAT

#include <stdlib.h>
#include "camera/view.h"
#include "character/info.h"
#include "effect/matrix.h"
#include "effect/record.h"
#include "effect/run.h"
#include "effect/update.h"
#include "file/loaded.h"
#include "map/file.h"
#include "math/angle.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/spray.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/mesh_queue.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define EFFECT_OUTWARD_PUFFS_COUNT_MOST 10
#define PUFF_LEVELS 3

struct PuffLevel {
    float rise_speed; // a distance a step
    int rise_life; // in steps
    unsigned int rise_count;
    float rise_alpha; // 0 to 1
    float stay_size;
    float stay_alpha; // 0 to 1
};

float effect_outward_puffs_ring_offsets[EFFECT_OUTWARD_PUFFS_RING_PARTICLES]
                                       [4] = {
#include "particle/emit_1a_ac/effect_outward_puffs_ring_offsets.inc"
};

PuffLevel puff_levels[PUFF_LEVELS] = {
#include "particle/emit_1a_ac/puff_levels.inc"
};

void unit_spray_emit(Unit *unit, int part, int level)
{
    CharacterInfo *info = &character_infos[unit->record];
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    EffectUnitInWaterRecord *record =
        (EffectUnitInWaterRecord *)unit_effect_record(unit,
                                                      EFFECT_UNIT_IN_WATER);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    Vector point;
    vector_copy3(&point, &unit->points[part]);
    // @hack redundant: a case for CHAR_RYU with the default's body
    switch (unit->kind) {
    case CHAR_HORSE:
    case CHAR_S_HOR:
    case CHAR_M_HOR:
        point.y -= 0.2F;
        break;
    case CHAR_RYU:
        point.y -= 0.15F;
        break;
    default:
        point.y -= 0.15F;
        break;
    }
    vector_copy3(&particle.position, &point);
    Vector up;
    vector_set_xyz(&up, info->matrices[0]._21, info->matrices[0]._22,
                   info->matrices[0]._23);
    spray_level_set(&particle.position.x, &up.x, &particle, level);
    spray_emit(&particle, unit, list);
}

// the motion in which CHAR_RYU's rings start level with the part's point, not
// 0.5 below it
#define EFFECT_OUTWARD_PUFFS_LEVEL_MOTION 0x2122
#define EFFECT_OUTWARD_PUFFS_TWO_RINGS_COUNT 4

void effect_outward_puffs_emit_rings(unsigned int count, Unit *unit, int part)
{
    Vector offset;
    int passes;
    float amount;
    float size;
    float base_least;
    if (count > EFFECT_OUTWARD_PUFFS_COUNT_MOST) {
        count = EFFECT_OUTWARD_PUFFS_COUNT_MOST;
    } else if (count < 1) {
        count = 1;
    }
    // @hack spelling: every arm sets passes, amount, size and base_least alike.
    // setting each once after the if removes the repeats
    if (unit->family == UNIT_CHARACTER) {
        switch (unit->kind) {
        case CHAR_RYU:
            passes = 2;
            offset.x = 0.0F;
            offset.y = unit->motion == EFFECT_OUTWARD_PUFFS_LEVEL_MOTION
                           ? 0.0F
                           : -0.5F;
            offset.z = -0.2F;
            amount = (float)count;
            size = amount * 0.3F;
            base_least = amount * 0.06F;
            break;
        case CHAR_KASEK:
            passes = 2;
            offset.x = -0.6F;
            offset.y = -0.54F;
            offset.z = -0.2F;
            amount = (float)count;
            size = amount * 0.3F;
            base_least = amount * 0.06F;
            break;
        case CHAR_DINO:
            passes = 2;
            offset.x = 0.0F;
            offset.y = -1.54F;
            offset.z = -0.2F;
            amount = (float)count;
            size = amount * 0.3F;
            base_least = amount * 0.06F;
            break;
        case CHAR_WHIP:
        case CHAR_TITAN:
            passes = 2;
            offset.x = 0.0F;
            offset.y = -1.34F;
            offset.z = -0.2F;
            amount = (float)count;
            size = amount * 0.3F;
            base_least = amount * 0.06F;
            break;
        default:
            passes = 2;
            offset.x = 0.0F;
            offset.y = -0.54F;
            offset.z = -0.2F;
            amount = (float)count;
            size = amount * 0.3F;
            base_least = amount * 0.06F;
            break;
        }
    } else {
        passes = 2;
        offset.x = 0.0F;
        offset.y = 0.0F;
        offset.z = 0.0F;
        amount = (float)count;
        size = amount * 0.3F;
        base_least = amount * 0.06F;
    }
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_OUTWARD_PUFFS;
    particle.color = color_pack(effect_colors[4]);
    ParticleList *list = meshes_outward_puffs_particles;
    list->wind = 0.0F;
    ParticleList *source = slow_banded_particles;
    list->model = source->model;
    list->meshes = source->meshes;
    list->step = particle_step_grow_falling;
    list->meshes_end = PARTICLE_MESHES_REMOVE;
    particle.mesh = list->meshes->first;
    particle.model = source->model;
    particle.meshes = source->meshes;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    if (count < EFFECT_OUTWARD_PUFFS_TWO_RINGS_COUNT) {
        passes = 1;
    }
    unsigned int life = count * 6;
    float speed = amount * 0.002F + 0.15F;
    for (int pass = 0; pass < passes; pass++) {
        for (unsigned int i = 0; i < EFFECT_OUTWARD_PUFFS_RING_PARTICLES; i++) {
            Vector from;
            vector_add(&from, &unit->points[part], &offset);
            // @hack spelling: particle.position stores y before x. the x store
            // could come first
            particle.position.y = from.y;
            particle.position.x =
                effect_outward_puffs_ring_offsets[i][0] + from.x;
            particle.position.z =
                effect_outward_puffs_ring_offsets[i][1] + from.z;
            Vector direction;
            vector_set_xyz(&direction,
                           effect_outward_puffs_ring_offsets[i][2] * 2.0F, 0.0F,
                           effect_outward_puffs_ring_offsets[i][3] * 2.0F);
            particle.life = (int)(RANDOM_FRACTION() * life) + life;
            particle.fall = RANDOM_FRACTION() * 0.07F - 0.12F;
            float scale = (RANDOM_FRACTION() * 0.2F + 0.5F) * speed;
            vector_normalize(&direction, &direction);
            vector_scale(&direction, &direction, scale);
            vector_copy3(&particle.velocity, &direction);
            float drag = RANDOM_FRACTION() * 0.05F + 0.9F;
            vector_set(&particle.velocity_scale, drag, drag, drag, 1.0F);
            float base = RANDOM_FRACTION() + base_least;
            vector_set(&particle.size, size, size, size, base);
            if (unit->kind == CHAR_YOKU) {
                particle.blend = BLEND_MODE_ALPHA;
                particle.color = color_pack(texture_factor_fade_color);
                particle.sets_states = 1;
                particle.tinted = 1;
                particle.holds_nodes = 1;
                particle.nodes[0] =
                    node_add(particle.model->file, &particle.model->nodes,
                             particle.mesh);
                particle.node_count = 1;
            }
            particle_emit(meshes_outward_puffs_particles, &particle, &spread.x);
        }
    }
}

void effect_water_drops_emit_puff(Unit *unit, unsigned int level, int part)
{
    if (mesh_draw_count_before * (1.0F / MESH_DRAWS) > EFFECT_LOAD_LIMIT) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: buffered and trail_count as particle_reset sets them
    particle.buffered = 0;
    particle.trail_count = 1;
    Vector from;
    vector_copy3(&from, &unit->points[part]);
    from.y -= 0.15F;
    vector_copy3(&particle.position, &from);
    if (level > PUFF_LEVELS - 1) {
        level = PUFF_LEVELS - 1;
    }
    PuffLevel *puff = &puff_levels[level];
    Vector velocity;
    vector_set(&velocity, 0.007F, 1.0F, 0.007F, 1.0F);
    vector_normalize(&velocity, &velocity);
    vector_scale(&velocity, &velocity, puff->rise_speed);
    particle.velocity.x = velocity.x;
    particle.velocity.y = velocity.y;
    particle.velocity.z = velocity.z;
    Vector spread;
    vector_set(&spread, 0.75F, 0.75F, 0.75F, 1.0F);
    particle.alpha = puff->rise_alpha;
    particle.color =
        ((((unsigned int)FLOAT_WORD(effect_colors[DROPS_COLOR][0]) << 16) |
          (((unsigned int)FLOAT_WORD(effect_colors[DROPS_COLOR][1]) & 0xff)
           << 8) |
          ((unsigned int)FLOAT_WORD(effect_colors[DROPS_COLOR][2]) & 0xff)) &
         0xffffff) |
        ((unsigned int)FLOAT_WORD((particle.alpha * 255.0F)) << 24);
    particle.life = puff->rise_life;
    particle.fall = 0.3F;
    particle.kind = EFFECT_WATER_DROPS;
    particle.model = default_points->model;
    particle.meshes = default_points->meshes;
    for (unsigned int i = 0; i < puff->rise_count; i++) {
        particle_emit(default_points, &particle, &spread.x);
    }
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.alpha = puff->stay_alpha;
    particle.color =
        ((((unsigned int)FLOAT_WORD(effect_colors[DROPS_COLOR][0]) << 16) |
          (((unsigned int)FLOAT_WORD(effect_colors[DROPS_COLOR][1]) & 0xff)
           << 8) |
          ((unsigned int)FLOAT_WORD(effect_colors[DROPS_COLOR][2]) & 0xff)) &
         0xffffff) |
        ((unsigned int)FLOAT_WORD((particle.alpha * 255.0F)) << 24);
    particle.fall = 0.1F;
    particle.kind = EFFECT_SPLASH;
    particle.life = meshes_splash_particles->meshes->life;
    particle.model = meshes_splash_particles->model;
    particle.meshes = meshes_splash_particles->meshes;
    particle.mesh = meshes_splash_particles->meshes->first;
    vector_set(&particle.size, puff->stay_size, puff->stay_size,
               puff->stay_size, 0.0F);
    particle_emit(meshes_splash_particles, &particle, &spread.x);
}

void effect_da_rail_emit_sparks(Unit *unit, const float *point)
{
    struct {
        Vector spread;
        Particle particle;
    } block;
    Vector pair[2];
    __declspec(align(16)) Matrix axes;

    vector_set(&block.spread, 0.0F, 0.0F, 0.0F, 0.0F);
    particle_reset(&block.particle);
    // @hack redundant: tied_to_unit here and velocity below stored as
    // particle_reset leaves them
    block.particle.tied_to_unit = 1;
    block.particle.faces_camera = 1;
    block.particle.kind = EFFECT_DA_RAIL;
    block.particle.unit = unit;
    block.particle.life = 6;
    block.particle.fall = 0.0F;
    block.particle.model = unit->model;
    block.particle.meshes = 0;
    block.particle.mesh = 43;
    vector_set(&block.particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);

    matrix_load_at(&unit->matrices[0], unit->position);
    matrix_product(&matrix_current, &unit->matrices[UNIT_OWN_MATRICES + 11],
                   &matrix_current);
    matrix_rotate_y_radians(-QUARTER_TURN_RADIANS);
    matrix_translate_xyz(0.0F, 0.0F, 1.0F);

    // the tip is the point 1 along the -x axis of part 11's matrix
    float tip_x = matrix_current._41;
    float tip_y = matrix_current._42;
    float tip_z = matrix_current._43;
    // @hack redundant: pair[1]'s y read under a test that never holds
    if (false) {
        (void)pair[1].y;
    }
    vector_set_xyz(&pair[1], tip_x, tip_y, tip_z);
    // @hack redundant: the squared distance from tip to point goes unused.
    // matrix_base overwrites the camera-facing axes built along that line
    pair[0].x = point[0] - tip_x;
    pair[0].y = point[1] - tip_y;
    pair[0].z = point[2] - tip_z;
    float length_squared = vector_dot_inline(&pair[0], &pair[0]);
    matrix_along_facing_camera(&pair[1].x, point, &axes, AXIS_Z);
    pair[0].x = point[0] - tip_x;
    pair[0].y = point[1] - tip_y;
    pair[0].z = point[2] - tip_z;
    // @hack redundant: matrix_base copied here, and again in the block below
    matrix_copy_inline(&axes, &matrix_base);

    {
        Vector side;
        Vector up;
        vector_normalize(&pair[1], &pair[0]);
        vector_cross_inline(&side, &axis_y, &pair[1]);
        vector_normalize(&side, &side);
        vector_cross_inline(&up, &pair[1], &side);
        vector_normalize(&up, &up);
        matrix_copy_inline(&axes, &matrix_base);
        matrix_set_axes(&axes, &side, &up, &pair[1]);
        axes._41 = tip_x;
        axes._42 = tip_y;
        axes._43 = tip_z;
        vector_set_xyz(&pair[0], vector_zero.x, vector_zero.y,
                       vector_zero.z + 4.0F);

        // each spark lies on a capsule centred on the axis. its straight
        // section extends reach in both directions. height measures distance
        // along the axis. beyond either end a second random angle places the
        // spark on the hemispherical cap
        for (int i = 0; i < 2; i++) {
            struct {
                float cap_cosine, radius;
            } polar;
            float reach = RANDOM_FRACTION() * 4.0F;
            polar.radius = RANDOM_FRACTION() * 0.2F + 0.55F;
            float sine, cosine;
            // @hack type: turn is a double. a float could hold it
            double turn = RANDOM_FRACTION() * TURN_RADIANS;
            sin_cos_sine_first((float)turn, &sine, &cosine);
            float height =
                (RANDOM_FRACTION() - 0.5F) * (polar.radius + reach) * 2.0F;
            float cap_sine;
            if (height > reach) {
                sin_cos_sine_first(RANDOM_FRACTION() * HALF_TURN_RADIANS,
                                   &cap_sine, &polar.cap_cosine);
            } else if (height < -reach) {
                sin_cos_sine_first(-(RANDOM_FRACTION() * HALF_TURN_RADIANS),
                                   &cap_sine, &polar.cap_cosine);
            }

            if (height > reach) {
                pair[1].x = polar.cap_cosine * sine * polar.radius;
                pair[1].y = polar.cap_cosine * cosine * polar.radius;
                pair[1].z = cap_sine * polar.radius + reach;
                vector_add(&pair[1], &pair[1], &pair[0]);
            } else if (height < -reach) {
                pair[1].x = polar.cap_cosine * sine * polar.radius;
                pair[1].y = polar.cap_cosine * cosine * polar.radius;
                pair[1].z = cap_sine * polar.radius;
                pair[1].x += pair[0].x;
                pair[1].y += pair[0].y;
                pair[1].z = pair[0].z - reach + pair[1].z;
            } else {
                pair[1].x = sine * polar.radius + pair[0].x;
                pair[1].y = cosine * polar.radius + pair[0].y;
                pair[1].z = height + pair[0].z;
            }

            point_transform_inline(&block.particle.position.x, &pair[1].x,
                                   &axes);
            float size = (RANDOM_FRACTION() * 0.5F) + 0.5F;
            vector_set(&block.particle.size, size, size, 1.0F, size);
            block.particle.angles.z = RANDOM_FRACTION() * QUARTER_TURN_RADIANS;
            float drift_x = (RANDOM_FRACTION() - 0.5F) * 0.08F;
            float drift_y = (RANDOM_FRACTION() - 0.5F) * 0.08F;
            float drift_z = (RANDOM_FRACTION() - 0.5F) * 0.06F;
            vector_set(&block.particle.velocity, drift_x, drift_y, drift_z,
                       1.0F);
            particle_emit(fade_particles, &block.particle, &block.spread.x);
        }
    }
}

void effect_da_stamp_emit(Unit *unit, unsigned int age, const float *radius)
{
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 0.0F);
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: tied_to_unit here and velocity below stored as
    // particle_reset leaves them
    particle.tied_to_unit = 1;
    particle.faces_camera = 1;
    particle.kind = EFFECT_DA_STAMP;
    particle.unit = unit;
    particle.fall = 0.0F;
    particle.model = unit->model;
    particle.meshes = &effect_meshes[EFFECT_DA_STAMP];
    particle.mesh = 53;
    particle.life = 10;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    Vector centre;
    vector_copy3(&centre, &unit->positions[0]);
    float steps = (float)age;
    for (int i = 0; i < 4; i++) {
        float height = random_fraction() * 0.2F;
        if (age < 10) {
            height -= steps * 0.04F;
        } else {
            height -= steps * 0.06F;
        }
        float wide = RANDOM_FRACTION() * 0.2F + *radius;
        Vector up;
        vector_set_xyz(&up, unit->matrices[0]._21, unit->matrices[0]._22,
                       unit->matrices[0]._23);
        Vector out;
        vector_random_circle(&out, &up, wide);
        vector_set_length(&up, &up, height);
        vector_add(&out, &out, &up);
        vector_add(&particle.position, &out, &centre);
        float size = random_fraction() * 0.5F;
        size += 0.5F;
        vector_set(&particle.size, size, size, 1.0F, size);
        // @bug logic: nothing sets angles' y back to 0. once one particle is
        // turned a half turn, every later one of the call is turned too
        if (rand() % 2) {
            particle.angles.y = HALF_TURN_RADIANS;
        }
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 1.0F);
        particle_emit(fade_particles, &particle, &spread.x);
    }
}

void effect_outward_puffs_emit_circle(const float *point, unsigned int count,
                                      Unit *unit, const Vector *direction,
                                      float radius, int mode)
{
    if (count > EFFECT_OUTWARD_PUFFS_COUNT_MOST) {
        count = EFFECT_OUTWARD_PUFFS_COUNT_MOST;
    }
    unsigned int life = count * 6;
    float amount = (float)count;
    float speed = amount * 0.006F + 0.15F;
    int left = count + 6;
    float size = amount * 0.3F;
    float base_least = amount * 0.06F;
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_OUTWARD_PUFFS;
    particle.unit = unit;
    particle.color = color_pack(effect_colors[4]);
    ParticleList *list = meshes_outward_puffs_particles;
    ParticleList *source = slow_banded_particles;
    list->wind = 0.0F;
    list->model = source->model;
    list->meshes = source->meshes;
    list->step = particle_step_grow_falling;
    list->meshes_end = PARTICLE_MESHES_REMOVE;
    particle.mesh = list->meshes->first;
    particle.model = source->model;
    particle.meshes = source->meshes;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    for (; left > 0; left--) {
        Vector offset;
        vector_random_circle(&offset, direction, radius);
        floats3_add(&particle.position.x, point, &offset.x);
        float scale = (RANDOM_FRACTION() * 0.2F + 0.5F) * speed;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, scale);
        vector_copy3(&particle.velocity, &offset);
        if (mode == EFFECT_OUTWARD_PUFFS_ALONG_DIRECTION) {
            Vector push;
            vector_scale(&push, direction, 0.2F);
            vector_add(&particle.velocity, &particle.velocity, &push);
        }
        float drag = random_fraction() * 0.05F + 0.9F;
        vector_set(&particle.velocity_scale, drag, drag, drag, 1.0F);
        float base = RANDOM_FRACTION() + base_least;
        vector_set(&particle.size, size, size, size, base);
        particle.life = (int)(random_fraction() * life) + life;
        particle.fall = random_fraction() * 0.07F - 0.12F;
        particle_emit(meshes_outward_puffs_particles, &particle, &spread.x);
    }
}

#define EFFECT_SPARK_PARTS_MOST 40

void effect_spark_emit(Particle *particle, Unit *unit, Model *model)
{
    if (unit->record >= CHARACTERS || unit->shown != 1) {
        return;
    }
    ParticleList *list = meshes_08_particles;
    if (!list || !model) {
        return;
    }
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle->kind = EFFECT_SPARK;
    particle->trail_count = 0;
    particle->color = color_pack(effect_colors[2]);
    particle->fall = 0.0F;
    particle->model = model;
    particle->mesh = 24;
    particle->faces_camera = 1;
    particle->bounce = 0.0F;
    particle->unit = unit;
    particle->alpha = 0.0F;
    particle->meshes = 0;
    vector_set(&particle->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    int count = model_part_count(unit->model);
    // @hack redundant: this push and the pop after the loop, with nothing
    // between that changes the current matrix
    matrix_stack_push();
    for (int i = 0; i < EFFECT_SPARK_PARTS_MOST; i++) {
        int part;
        if (count < EFFECT_SPARK_PARTS_MOST) {
            if (i >= count) {
                break;
            }
            part = i;
        } else {
            part = rand() % count;
        }
        particle->pinned_part = (float)part;
        Vector drift;
        drift.x = (random_fraction() - 0.5F) * 0.04F;
        drift.y = 0.0F;
        drift.z = (random_fraction() - 0.5F) * 0.04F;
        vector_normalize(&drift, &drift);
        vector_scale(&drift, &drift, 0.0025F);
        vector_copy3(&particle->velocity, &drift);
        for (int j = 0; j < 3; j++) {
            // @hack spelling: the code clears the place and then adds to it.
            // storing the offset of each axis directly drops the clear
            particle->position.x = particle->position.y = particle->position.z =
                0.0F;
            particle->position.x += random_fraction() * 0.2F - 0.1F;
            particle->position.y += random_fraction() * 0.2F - 0.1F;
            particle->position.z += random_fraction() * 0.2F - 0.1F;
            particle->velocity_scale = particle->position;
            particle_emit(list, particle, &spread.x);
        }
    }
    matrix_pop(1);
}

void effect_blood_emit_facing(const Vector *velocity, const Vector *facing,
                              Unit *unit, const Vector *point)
{
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    Particle particle;
    __declspec(align(16)) Matrix axes;
    {
        Vector toward;
        Vector side;
        Vector along;
        vector_normalize(&along, facing);
        vector_subtract(&toward, &camera.position, point);
        vector_cross_inline(&side, &along, &toward);
        vector_normalize(&side, &side);
        vector_cross_inline(&toward, &side, &along);
        vector_normalize(&toward, &toward);
        matrix_copy_inline(&axes, &matrix_base);
        matrix_set_axes(&axes, &side, &along, &toward);
        vector_copy3(&particle.vars[0], &side);
        vector_copy3(&particle.vars[1], &along);
        vector_copy3(&particle.vars[2], &toward);
    }
    // @hack spelling: particle_reset follows the writes to vars. it could also
    // precede them
    particle_reset(&particle);
    matrix_angle_radians_xyz(&particle.angles.x, &axes);
    vector_copy3(&particle.position, point);
    Vector push;
    vector_scale(&push, velocity, 0.1F);
    particle.velocity.x = push.x;
    particle.velocity.y = push.y;
    particle.velocity.z = push.z;
    Vector spread;
    vector_scale(&spread, &particle.velocity, 10.0F);
    particle.buffered = 1;
    Unit *owner = record->unit;
    particle.unit = owner;
    unsigned char kind = record->kind;
    particle.kind = kind;
    particle.model = list->model;
    // @hack redundant: color and faces_camera here and collides in the else
    // arm stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.4F;
    particle.faces_camera = 0;
    float size;
    if (kind != EFFECT_BLOOD_UNIT_MODEL_EFFECT) {
        particle.meshes = list->meshes;
        particle.collides = 1;
        particle.mesh = particle.meshes->first;
        particle.life = fade_particles->meshes->life;
        size = random_fraction() * 0.5F + 1.5F;
    } else {
        particle.meshes = 0;
        particle.collides = 0;
        switch (owner->kind) {
        case CHAR_DOKU:
            particle.mesh = 63;
            size = (random_fraction() * 0.2F + 0.3F) * 2.0F;
            break;
        case CHAR_S_DOK:
            particle.mesh = rand() % 3 + 3;
            size = random_fraction() * 0.3F + 1.0F;
            break;
        default:
            return;
        }
        particle.life = 15;
    }
    particle.size.z = size;
    particle.size.y = size;
    particle.size.x = size;
    particle.size.w = 0.0F;
    particle_emit(list, &particle, &spread.x);
}

void effect_blood_emit_between(Unit *unit, const Vector *from, const Vector *to,
                               const Vector *velocity, int count)
{
    if (effects_frame_slow) {
        return;
    }
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->between_list;
    if (!list) {
        return;
    }
    count *= 2;
    Particle particle;
    particle_reset(&particle);
    Vector step;
    vector_scale(&step, velocity, 0.1F);
    vector_blend(&particle.position, from, to, 0.5F);
    particle.velocity.x = step.x;
    particle.velocity.y = step.y;
    particle.velocity.z = step.z;
    Vector spread;
    vector_scale(&spread, &particle.velocity, 10.0F);
    spread.y = 2.0F;
    particle.buffered = 1;
    particle.unit = record->unit;
    particle.kind = record->between_kind;
    particle.model = list->model;
    if (particle.kind == EFFECT_BLOOD_UNIT_MODEL_EFFECT) {
        return;
    }
    particle.meshes = list->meshes;
    particle.collides = 1;
    particle.mesh = particle.meshes->first;
    particle.life = fade_particles->meshes->life;
    particle.fall = 0.8F;
    // @hack redundant: color and bounce stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.bounce = 0.0F;
    for (int i = 0; i < count; i++) {
        particle.size.x = (random_fraction() * 0.4F) + 0.4F;
        // @bug logic: half a turn in radians is added to size's y, a scale
        particle.size.y =
            ((random_fraction() * 0.4F) + 0.4F) + HALF_TURN_RADIANS;
        particle.size.z = (random_fraction() * 0.4F) + 0.4F;
        particle_emit(list, &particle, &spread.x);
    }
}

void effect_hit_emit(const Vector *direction, Unit *unit, const Vector *point)
{
    Particle particle;
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    for (int i = 0; i < 5; i++) {
        Vector spread;
        particle_reset(&particle);
        vector_set_length(&particle.velocity, direction, i * 0.04F + 0.05F);
        vector_scale(&spread, &particle.velocity, 1.0F);
        __declspec(align(16)) Matrix axes;
        {
            Vector toward;
            Vector side;
            Vector along;
            vector_normalize(&along, &particle.velocity);
            vector_subtract(&toward, &camera.position, point);
            vector_cross_inline(&side, &along, &toward);
            vector_normalize(&side, &side);
            vector_cross_inline(&toward, &side, &along);
            vector_normalize(&toward, &toward);
            matrix_copy_inline(&axes, &matrix_base);
            matrix_set_axes(&axes, &side, &along, &toward);
            vector_copy3(&particle.vars[0], &side);
            vector_copy3(&particle.vars[1], &along);
            vector_copy3(&particle.vars[2], &toward);
        }
        matrix_angles_float_root(&axes, &particle.angles.x);
        vector_copy3(&particle.position, point);
        particle.buffered = 1;
        Unit *owner = record->unit;
        particle.unit = owner;
        unsigned char kind = record->kind;
        particle.kind = kind;
        particle.model = list->model;
        // @hack redundant: color and faces_camera here and collides in the
        // else arm stored as particle_reset leaves them
        particle.color = OPAQUE_WHITE;
        particle.fall = 0.4F;
        particle.faces_camera = 0;
        float size;
        if (kind != EFFECT_BLOOD_UNIT_MODEL_EFFECT) {
            particle.meshes = list->meshes;
            particle.collides = 1;
            particle.mesh = particle.meshes->first;
            particle.life = fade_particles->meshes->life;
            size = random_fraction() * 0.5F + 1.5F;
            particle.size.x = size * 2.0F;
        } else {
            particle.meshes = 0;
            particle.collides = 0;
            switch (owner->kind) {
            case CHAR_DOKU:
                particle.mesh = 63;
                size = (random_fraction() * 0.2F + 0.3F) * 2.0F;
                break;
            case CHAR_S_DOK:
                particle.mesh = rand() % 3 + 3;
                size = random_fraction() * 0.3F + 1.0F;
                break;
            default:
                return;
            }
            particle.life = 15;
            particle.size.x = size;
        }
        // @hack spelling: particle.size takes z before y. y could go first
        particle.size.z = size;
        particle.size.y = size;
        particle.size.w = 0.0F;
        particle_emit(list, &particle, &spread.x);
    }
}

void effect_swat_emit_turned(Unit *unit, const Vector *point,
                             const Vector *direction, const float *turn)
{
    EffectBloodRecord *record =
        (EffectBloodRecord *)unit_effect_record(unit, EFFECT_BLOOD);
    if (!record) {
        return;
    }
    ParticleList *list = record->list;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: color here, and sets_states, faces_camera and collides
    // below, stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.unit = unit;
    particle.kind = EFFECT_SWAT;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = list->meshes;
    particle.mesh = particle.meshes->first;
    particle.alpha = 0.0F;
    particle.trail_count = 2;
    particle.sets_states = 0;
    particle.faces_camera = 0;
    particle.fades_near = 0;
    particle.life = list->meshes->life;
    particle.fall = 0.4F;
    particle.collides = 0;
    float size = (random_fraction() * 0.3F + 0.5F) * 3.0F;
    vector_set(&particle.size, size, size, size, 0.0F);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.5F, 1.0F);
    vector_copy3(&particle.position, point);
    // @hack redundant: a loop of one pass
    for (int i = 0; i < 1; i++) {
        Vector push;
        vector_set_length(&push, direction, 0.1F);
        particle.velocity.x = push.x;
        particle.velocity.y = push.y;
        particle.velocity.z = push.z;
        // @bug logic: the third row is world z in view space. the camera's z
        // axis in the world is the third column. the two differ by up to twice
        // the angle between the camera's z and world z
        Vector z_axis;
        vector_normalize(&z_axis, (const Vector *)&camera_matrices.view._31);
        Vector x_axis;
        vector_cross_inline(&x_axis, &particle.velocity, &z_axis);
        vector_normalize(&x_axis, &x_axis);
        Vector y_axis;
        vector_cross_inline(&y_axis, &z_axis, &x_axis);
        vector_normalize(&y_axis, &y_axis);
        __declspec(align(16)) Matrix axes;
        matrix_copy_inline(&axes, &matrix_base);
        matrix_set_axes(&axes, &x_axis, &y_axis, &z_axis);
        matrix_angles_float_root(&axes, &particle.angles.x);
        particle.angles.x += turn[0];
        particle.angles.y += turn[1];
        particle.angles.z += turn[2];
        particle_emit(list, &particle, &spread.x);
    }
}
