// the emitters of EFFECT_PART_SPURT, EFFECT_BULLET_BURST, EFFECT_DRAGN and
// EFFECT_BODY_PUFFS, and the spray

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "character/info.h"
#include "effect/effect.h"
#include "effect/record.h"
#include "file/loaded.h"
#include "file/pack.h"
#include "map/file.h"
#include "math/angle.h"
#include "math/float_quotient.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "model/shape.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/particle.h"
#include "particle/spray.h"
#include "particle/step.h"
#include "render/color.h"
#include "render/graphics.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "particle/emit_b7_4b/values.inc"

#define SPRAY_LEVELS 10

// the span of a spin about each axis, in radians a step
#define EFFECT_BULLET_BURST_SPIN_SPAN (HALF_TURN_RADIANS / 20)

// what spray_level_set gives a spray's template for one level
struct SprayLevel {
    // the radius, the first and last sizes, and in w the fall, for vars[3]
    Vector sizes;
    // vars[4] stores starting and ending alpha in x and y. z caps spin in
    // degrees per step. w is unused
    Vector alphas;
    // unsigned integers stored in the float bits, in order of minimum life,
    // steps between copies, particle count and spread in half degrees
    float words[4];
};

SprayLevel spray_levels[SPRAY_LEVELS] = {
#include "particle/emit_b7_4b/spray_levels.inc"
};

#ifdef NGB_ARM64
// the kinds whose rows begin these tables on the xbox
#define EFFECT_RING_OFFSETS_KIND 0xe2
#define EFFECT_SPRAY_LEVELS_KIND 0xf2

EffectMeshes &effect_kind_meshes(unsigned char kind)
{
    if (kind < EFFECT_MESH_KINDS) {
        return effect_meshes[kind];
    }
    if (kind >= EFFECT_SPRAY_LEVELS_KIND) {
        EffectMeshes *rows = (EffectMeshes *)spray_levels;
        return rows[kind - EFFECT_SPRAY_LEVELS_KIND];
    }
    if (kind >= EFFECT_RING_OFFSETS_KIND) {
        EffectMeshes *rows = (EffectMeshes *)effect_outward_puffs_ring_offsets;
        return rows[kind - EFFECT_RING_OFFSETS_KIND];
    }
    // the halves of two code addresses in actor_commands, whose pointers differ
    // here. the frame keeps the low byte of first, which is past last
    static EffectMeshes weapon_flash = {-19472, 15, -18560, 15};
    static EffectMeshes part_spurt = {-18480, 15, -18304, 15};
    static EffectMeshes kasek = {-18208, 15, -18096, 15};
    static EffectMeshes fu_syuri = {-13440, 15, -12944, 15};
    static EffectMeshes blast_00 = {-14480, 15, -10688, 15};
    static EffectMeshes unread;
    switch (kind) {
    case EFFECT_WEAPON_FLASH:
        return weapon_flash;
    case EFFECT_PART_SPURT:
        return part_spurt;
    case EFFECT_KASEK:
        return kasek;
    case EFFECT_FU_SYURI:
        return fu_syuri;
    case EFFECT_BLAST_00:
        return blast_00;
    }
    // every other start stops the animation, and sets a life or releases the
    // effect. EFFECT_DRAGN alone can keep its row's life, 0 on the xbox too
    return unread;
}
#endif

short effect_part_spurt_life = EFFECT_PART_SPURT_LIFE_INITIAL;

float effect_part_spurt_drag = EFFECT_PART_SPURT_DRAG_INITIAL;

void effect_part_spurt_emit(const Vector *position, Unit *unit,
                            const Vector *velocity, unsigned short level,
                            short trail_count)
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
    particle.buffered = 1;
    // @hack redundant: color, alpha, sets_states, faces_camera and collides
    // here and angles below stored as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.unit = unit;
    particle.kind = EFFECT_PART_SPURT;
    particle.model = list->model;
    particle.meshes = 0;
    particle.mesh = list->meshes->first;
    particle.life = effect_part_spurt_life;
    particle.trail_count = trail_count;
    particle.alpha = 1.0F;
    particle.sets_states = 0;
    particle.faces_camera = 0;
    particle.fall = 0.4F;
    particle.collides = 0;
    float size;
    if (level < 2) {
        size = random_fraction() * 0.2F;
        size += 0.2F;
    } else {
        size = (random_fraction() * 0.5F + 1.0F) * level * 0.2F;
    }
    Vector spread;
    spread.w = 1.0F;
    vector_copy3(&particle.position, position);
    vector_copy3(&particle.velocity, velocity);
    vector_set(&particle.size, size, size, size, 0.0F);
    spread.x = 0.0F;
    spread.y = 0.0F;
    spread.z = 0.0F;
    vector_set(&particle.velocity_scale, effect_part_spurt_drag,
               effect_part_spurt_drag, effect_part_spurt_drag, 0.0F);
    vector_copy3(&particle.angles, &vector_zero);
    particle_emit(list, &particle, &spread.x);
}

void spray_level_set(const float *point, const float *axis, Particle *particle,
                     int level)
{
    if (level > SPRAY_LEVELS - 1) {
        level = SPRAY_LEVELS - 1;
    } else if (level < 0) {
        level = 0;
    }
    floats3_copy(&particle->vars[0].x, point);
    floats3_copy(&particle->vars[1].x, axis);
    const SprayLevel *values = &spray_levels[level];
    vector_copy3(&particle->vars[3], &values->sizes);
    vector_copy3(&particle->vars[4], &values->alphas);
    particle->vars[3].w = values->sizes.w;
    particle->spray_words[0] = values->words[0];
    particle->spray_words[1] = values->words[1];
    particle->spray_words[2] = values->words[2];
    particle->spray_words[3] = values->words[3];
}

#define SPRAY_THROW_STEPS 10
#define SPRAY_LIFE_EXACT_MOST 8

void spray_particle_start(Particle *particle)
{
    // @hack spelling: v serves as both the offset and the throw. two variables
    // could hold them separately
    Vector v;
    if (particle->vars[3].x > 0.0F) {
        Vector point;
        vector_copy3(&point, &particle->vars[0]);
        vector_random_circle(&v, &particle->vars[1], particle->vars[3].x);
        vector_scale(&v, &v, random_fraction());
        vector_add(&particle->position, &v, &point);
    } else {
        vector_copy3(&particle->position, &particle->vars[0]);
    }
    matrix_stack_push();
    unsigned int number = particle->spray_number;
    float spread = particle->spray_spread * (DEGREES_TO_RADIANS / 2);
    float lean;
    if (!number) {
        lean = 0.0F;
    } else if (number & 1) {
        lean = spread * 2.0F;
    } else {
        lean = spread * -2.0F;
    }
    particle->fall = particle->vars[3].w;
    matrix_load_base();
    float tilt = (0.5F - rand() / (RAND_MAX + 1.0F)) * spread + lean;
    float turn = rand() / (RAND_MAX + 1.0F);
    turn *= HALF_TURN_RADIANS;
    matrix_rotate_y_radians(turn);
    matrix_rotate_z_radians(tilt);
    vector_set(&v, 0.0F,
               particle->fall * (PARTICLE_FALL_RATE * -SPRAY_THROW_STEPS), 0.0F,
               1.0F);
    matrix_current_transform_direction_in_place(&v.x);
    vector_copy3(&particle->velocity, &v);
    vector_set(&particle->velocity_scale, 0.8F, 0.0F, 0.8F, 1.0F);
    matrix_pop(1);
    float fraction = random_fraction();
    float spin;
    if (fraction > 0.5F) {
        spin = particle->vars[4].z * fraction * DEGREES_TO_RADIANS;
    } else {
        spin = (fraction - 1.0F) * particle->vars[4].z * DEGREES_TO_RADIANS;
    }
    vector_set(&particle->spin, 0.0F, 0.0F, spin, 0.0F);
    particle->faces_camera = 1;
    float size = particle->vars[3].y;
    vector_set(&particle->size, size, size, size, 1.0F);
    if (particle->spray_life > SPRAY_LIFE_EXACT_MOST) {
        particle->life =
            rand() % (particle->spray_life / 2) + particle->spray_life;
    } else {
        particle->life = particle->spray_life;
    }
    particle->kind = EFFECT_RISING_PUFFS;
    particle->blend = BLEND_MODE_ALPHA;
    particle->color = color_pack(texture_factor_fade_color);
    particle->sets_states = 1;
    particle->tinted = 1;
    particle->holds_nodes = 1;
    particle->nodes[0] = node_add(particle->model->file,
                                  &particle->model->nodes, particle->mesh);
    particle->node_count = 1;
}

void spray_emit(Particle *from, Unit *unit, ParticleList *list)
{
    if (!list) {
        return;
    }
    Particle particle = *from;
    particle_reset(&particle);
    particle.unit = unit;
    // @hack redundant: tied_to_unit stored as particle_reset leaves it
    particle.tied_to_unit = 1;
    particle.fades_near = 0;
    particle.model = list->model;
    particle.meshes = list->meshes;
    particle.mesh = list->meshes->first;
    list->wind = 0.0F;
    list->meshes_end = PARTICLE_MESHES_HOLD;
    particle.spray_number = 0;
    spray_particle_start(&particle);
    list->step = particle_step_spray;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle_emit(list, &particle, &spread.x);
}

#define EFFECT_BULLET_BURST_THROWN_STEPS 3

void effect_bullet_burst_emit_scatter(Effect *effect)
{
    Particle particle;
    particle_reset(&particle);
    Unit *unit = effect->unit;
    unsigned char scatter_count;
    unsigned char thrown_count;
    switch (unit->kind) {
    case ITEM_BULLT_02:
        particle.scattered_mesh = 56;
        scatter_count = 1;
        particle.thrown_mesh = 51;
        thrown_count = 1;
        break;
    case ITEM_BULLT_08:
        particle.scattered_mesh = 24;
        scatter_count = 1;
        particle.thrown_mesh = 19;
        thrown_count = 1;
        break;
    case ITEM_BULLT_10:
    case ITEM_M_BLT_10:
        particle.scattered_mesh = 17;
        scatter_count = 2;
        particle.thrown_mesh = 12;
        thrown_count = 2;
        break;
    case ITEM_BULLT_11:
        particle.scattered_mesh = 36;
        scatter_count = 2;
        particle.thrown_mesh = 31;
        thrown_count = 2;
        break;
    default:
        return;
    }
    Vector toward;
    vector_subtract(&toward, &camera.position, &unit->positions[0]);
    vector_set_length(&toward, &toward, 0.2F);
    // @hack redundant: unit read from effect again
    unit = effect->unit;
    Vector point;
    vector_add(&point, &unit->positions[0], &toward);
    particle.scatter_unit_kind = unit->kind;
    particle.kind = EFFECT_BULLET_BURST;
    // @hack redundant: unit, color, alpha and fades_near stored as
    // particle_reset leaves them, and a velocity_scale that each arm below
    // replaces
    particle.unit = 0;
    particle.tied_to_unit = 0;
    meshes_08_particles->meshes_end = PARTICLE_MESHES_HOLD;
    particle.color = OPAQUE_WHITE;
    particle.model = effect->model;
    particle.meshes = 0;
    particle.alpha = 1.0F;
    particle.faces_camera = 1;
    particle.fades_near = 1;
    vector_set(&particle.velocity_scale, 0.99F, 0.99F, 0.99F, 1.0F);
    Vector spread;
    unsigned char count;
    if (effect->age < EFFECT_BULLET_BURST_THROWN_STEPS) {
        particle.mesh = particle.thrown_mesh;
        count = thrown_count;
        particle.life = rand() % 5 + 20;
        particle.fall = 0.2F;
        float size = random_fraction() * 0.3F + 0.4F;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_set(&spread, 0.3F, 0.3F, 0.3F, 1.0F);
        vector_set(&particle.velocity_scale, 0.9F, 0.9F, 0.9F, 1.0F);
        vector_set(&particle.vars[0], 0.01F, 0.01F, 0.0F, 0.0F);
    } else {
        particle.mesh = particle.scattered_mesh;
        count = scatter_count;
        particle.life = rand() % 10 + 40;
        particle.fall = -0.008F;
        float size = random_fraction() * 0.3F + 0.4F;
        vector_set(&particle.size, size, size, size, 0.0F);
        vector_set(&spread, 3.0F, 2.0F, 3.0F, 1.0F);
        vector_set(&particle.velocity_scale, 0.99F, 0.99F, 0.99F, 1.0F);
        vector_set(&particle.vars[0], 0.01F, 0.01F, 0.0F, 0.0F);
    }
    for (int i = 0; i < count; i++) {
        particle.angles.z = random_fraction() * TURN_RADIANS;
        particle.spin.z =
            (random_fraction() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        if (particle.mesh == particle.scattered_mesh) {
            Vector offset;
            offset.x = (random_fraction() - 0.5F) * 0.2F;
            offset.y = (random_fraction() - 0.5F) * 0.2F;
            offset.z = (random_fraction() - 0.5F) * 0.2F;
            point_transform_inline(&offset.x, &offset.x,
                                   &effect->unit->matrices[0]);
            vector_add(&particle.position, &point, &offset);
            vector_normalize(&offset, &offset);
            vector_scale(&offset, &offset, 0.005F);
            vector_copy3(&particle.velocity, &offset);
        } else {
            vector_copy3(&particle.position, &point);
            float speed = random_fraction() * 0.005F;
            float turn = random_fraction() * TURN_RADIANS;
            // @hack spelling: the code casts products that are already float.
            // the casts could go
            particle.velocity.x = (float)(sin(turn) * speed);
            particle.velocity.y = random_fraction() * 0.15F + 0.01F;
            particle.velocity.z = (float)(cos(turn) * speed);
        }
        particle_emit(meshes_08_particles, &particle, &spread.x);
    }
}

void effect_bullet_burst_emit_spun(Effect *effect)
{
    int flash_mesh;
    int smoke_mesh;
    switch (effect->unit->kind) {
    case ITEM_BULLT_02:
        if (rand() % 2 == 0) {
            return;
        }
        flash_mesh = 57;
        smoke_mesh = 59;
        break;
    case ITEM_BULLT_08:
        if (rand() % 2 == 0) {
            return;
        }
        flash_mesh = 25;
        smoke_mesh = 27;
        break;
    case ITEM_BULLT_10:
    case ITEM_M_BLT_10:
        if (rand() % 2 == 0) {
            return;
        }
        flash_mesh = 18;
        smoke_mesh = 20;
        break;
    case ITEM_BULLT_11:
        if (rand() % 2 == 0) {
            return;
        }
        flash_mesh = 37;
        smoke_mesh = 39;
        break;
    default:
        return;
    }
    float turn;
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: unit, node_count and faces_camera stored as
    // particle_reset leaves them
    particle.unit = 0;
    particle.tied_to_unit = 0;
    particle.node_count = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.model = effect->model;
    particle.meshes = 0;
    Vector point;
    vector_copy3(&point, &effect->unit->positions[0]);
    particle.fall = 0.12F;
    Vector spread;
    spread.x = 0.7F;
    spread.y = 0.7F;
    spread.z = 0.7F;
    particle.kind = EFFECT_BULLET_BURST;
    particle.faces_camera = 0;
    spread.w = 1.0F;
    particle.life = 20;
    vector_copy3(&particle.position, &point);
    particle.mesh = rand() % 2 + flash_mesh;
    for (int i = 0; i < 1; i++) {
        float size = RANDOM_FRACTION() * 0.2F + 0.6F;
        vector_set(&particle.size, size, size, size, 1.0F);
        float drag = RANDOM_FRACTION() * 0.02F + 0.92F;
        vector_set(&particle.velocity_scale, drag, drag, drag, 1.0F);
        Vector offset;
        offset.x = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        offset.y = RANDOM_FRACTION() * 0.6F;
        offset.z = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset,
                     ((RANDOM_FRACTION() - 0.5F) * 0.04F + 0.1F) * 0.5F);
        vector_copy3(&particle.velocity, &offset);
        turn = RANDOM_FRACTION() * TURN_RADIANS;
        float turn_y = RANDOM_FRACTION() * TURN_RADIANS;
        float angle_z = RANDOM_FRACTION() * TURN_RADIANS;
        particle.angles.x = turn;
        particle.angles.y = turn_y;
        particle.angles.z = angle_z;
        particle.angles.w = 1.0F;
        turn = (RANDOM_FRACTION() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        turn_y = (RANDOM_FRACTION() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        float spin_z =
            (RANDOM_FRACTION() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        particle.spin.x = turn;
        particle.spin.y = turn_y;
        particle.spin.z = spin_z;
        particle.spin.w = 1.0F;
        particle_emit(fade_from_one_particles, &particle, &spread.x);
    }
    particle.mesh = rand() % 2 + smoke_mesh;
    particle.life = 40;
    vector_copy3(&particle.position, &point);
    for (int i = 0; i < 2; i++) {
        float size = RANDOM_FRACTION() * 0.2F + 0.8F;
        vector_set(&particle.size, size, size, size, 1.0F);
        float drag = RANDOM_FRACTION() * 0.02F + 0.97F;
        vector_set(&particle.velocity_scale, drag, drag, drag, 1.0F);
        Vector offset;
        offset.x = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        offset.y = RANDOM_FRACTION() * 1.2F;
        offset.z = (RANDOM_FRACTION() - 0.5F) * 1.2F;
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset,
                     (RANDOM_FRACTION() - 0.5F) * 0.08F + 0.06F);
        vector_copy3(&particle.velocity, &offset);
        float turn_x = RANDOM_FRACTION() * TURN_RADIANS;
        turn = RANDOM_FRACTION() * TURN_RADIANS;
        float angle_z = RANDOM_FRACTION() * TURN_RADIANS;
        particle.angles.x = turn_x;
        particle.angles.y = turn;
        particle.angles.z = angle_z;
        particle.angles.w = 1.0F;
        turn_x = (RANDOM_FRACTION() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        turn = (RANDOM_FRACTION() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        float spin_z =
            (RANDOM_FRACTION() - 0.5F) * EFFECT_BULLET_BURST_SPIN_SPAN;
        particle.spin.x = turn_x;
        particle.spin.y = turn;
        particle.spin.z = spin_z;
        particle.spin.w = 1.0F;
        particle_emit(fade_from_one_particles, &particle, &spread.x);
    }
}

// the span of a drifting particle's turn about z, in radians
#define EFFECT_BULLET_BURST_DRIFT_TURN_SPAN (HALF_TURN_RADIANS / 6)

void effect_bullet_burst_emit_drift(Effect *effect)
{
    short mesh;
    switch (effect->unit->kind) {
    case ITEM_BULLT_02:
        mesh = 54;
        break;
    case ITEM_BULLT_08:
        mesh = 22;
        break;
    case ITEM_BULLT_10:
    case ITEM_M_BLT_10:
        mesh = 15;
        break;
    case ITEM_BULLT_11:
        mesh = 34;
        break;
    default:
        return;
    }
    Particle particle;
    particle_reset(&particle);
    // @hack redundant: unit stored as particle_reset leaves it
    particle.unit = 0;
    particle.tied_to_unit = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.model = effect->model;
    particle.meshes = 0;
    const float *point = effect->unit->position;
    float x = point[0];
    float y = point[1];
    float z = point[2];
    particle.fall = 0.12F;
    particle.kind = EFFECT_BULLET_BURST;
    particle.faces_camera = 1;
    Vector spread;
    vector_set(&spread, 0.7F, 0.7F, 0.7F, 1.0F);
    particle.life = 15;
    vector_set_xyz(&particle.position, x, y, z);
    particle.mesh = rand() % 2 + mesh;
    for (int i = 0; i < 1; i++) {
        float size = random_fraction() * 0.2F + 0.6F;
        vector_set(&particle.size, size, size, size, 1.0F);
        float drag = random_fraction() * 0.02F + 0.92F;
        vector_set(&particle.velocity_scale, drag, drag, drag, 1.0F);
        Vector direction;
        direction.x = (random_fraction() - 0.5F) * 1.2F;
        direction.y = random_fraction() * 0.6F;
        direction.z = (random_fraction() - 0.5F) * 1.2F;
        vector_normalize(&direction, &direction);
        vector_scale(&direction, &direction,
                     ((random_fraction() - 0.5F) * 0.04F + 0.1F) * 0.5F);
        vector_copy3(&particle.velocity, &direction);
        particle.angles.z =
            (random_fraction() - 0.5F) * EFFECT_BULLET_BURST_DRIFT_TURN_SPAN;
        particle_emit(fade_particles, &particle, &spread.x);
    }
}

#define EFFECT_DRAGN_SHRINK_FIRST 10
#define EFFECT_DRAGN_SHRINK_LAST 25

void effect_dragn_emit(Unit *unit, Unit *other)
{
    Vector offset;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (unit->record >= CHARACTERS || unit->shown != 1) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    particle.kind = EFFECT_DRAGN;
    // @hack redundant: color and velocity set as particle_reset leaves them
    particle.color = OPAQUE_WHITE;
    particle.fall = 0.0F;
    particle.model = other->model;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.unit = unit;
    particle.fades_near = 0;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    Pack *shapes =
        pack_child_at(&unit->model->file->pack, MODEL_SECTION_SHAPES);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    int index;
    // @hack redundant: an assignment of index that never runs
    if (false) {
        index = 0;
    }
    int count = shapes ? shapes->count : 0;
    matrix_stack_push();
    for (int pass = 0; pass < 2; pass++) {
        ModelShape *shape = 0;
        for (int tries = 0; tries < count && !shape; tries++) {
            index = rand() % count;
            for (int j = 0; j < count; j++) {
                if (unit->part_used[j] && unit->part_entries[j] == index) {
                    shape = model_file_shape(unit->model->file, index);
                    break;
                }
            }
        }
        if (!shape) {
            continue;
        }
        float shrink = 1.0F;
        if (index >= EFFECT_DRAGN_SHRINK_FIRST) {
            shrink = FLOAT_QUOTIENT(
                (EFFECT_DRAGN_SHRINK_LAST - index),
                (float)(EFFECT_DRAGN_SHRINK_LAST - EFFECT_DRAGN_SHRINK_FIRST));
        }
        matrix_load(&unit->matrices[UNIT_OWN_MATRICES + index]);
        particle.pinned_part = index;
        for (int k = 0; k < 3; k++) {
            float size = (random_fraction() * 1.5F + 3.5F) * shrink;
            vector_set(&particle.size, size, size, size, 1.0F);
            particle.mesh = rand() % 2 + 0x57;
            particle.life = rand() % 6 + 18;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            switch (model_shape_class(shape->kind)) {
            case MODEL_SHAPE_CLASS_BOX:
                vector_random_extents_face(&offset, &shape->box.x);
                break;
            case MODEL_SHAPE_CLASS_CAPSULE:
                vector_random_axis_capsule(&offset, &shape->capsule, 1);
                break;
            case MODEL_SHAPE_CLASS_SPHERE: {
                float radius = shape->sphere.radius;
                float turn = rand() / (RAND_MAX + 1.0F);
                turn *= TURN_RADIANS;
                float climb = rand() / (RAND_MAX + 1.0F);
                climb *= TURN_RADIANS;
                offset.x = cos(turn) * cos(climb) * radius;
                offset.y = sin(climb) * radius;
                offset.z = sin(turn) * cos(climb) * radius;
                offset.w = 1.0F;
                break;
            }
            }
            vector_copy(&particle.velocity_scale, &offset);
            matrix_current_transform_point(&particle.position.x, &offset.x);
            particle_emit(pinned_particles, &particle, &spread.x);
        }
    }
    matrix_stack_pop();
}

#define EFFECT_BODY_PUFFS_LIFE_LEAST 5

void effect_body_puffs_emit_burst(Unit *unit, const float *point, float scale,
                                  int life)
{
    float span = scale * 0.6F;
    if (life < EFFECT_BODY_PUFFS_LIFE_LEAST) {
        return;
    }
    int quarter = life >> 2;
    Vector toward;
    floats3_subtract(&toward.x, &camera.position.x, point);
    vector_normalize(&toward, &toward);
    Vector offset;
    vector_scale(&offset, &toward, 0.2F);
    Vector at;
    floats3_add(&at.x, point, &offset.x);
    Particle particle;
    particle_reset(&particle);
    particle.unit = unit;
    particle.model = (Model *)loaded_files[LOADED_MODEL].data;
    particle.meshes = 0;
    particle.faces_camera = 1;
    // @hack redundant: fades_near, color and alpha stored as particle_reset
    // leaves them
    particle.fades_near = 1;
    particle.buffered = 1;
    particle.tied_to_unit = 0;
    particle.kind = EFFECT_BODY_PUFFS;
    particle.color = OPAQUE_WHITE;
    particle.alpha = 1.0F;
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    for (int i = 0; i < 3; i++) {
        offset.x = (random_fraction() - 0.5F) * span;
        offset.y = (random_fraction() - 0.5F) * span;
        offset.z = (random_fraction() - 0.5F) * span;
        vector_add(&particle.position, &at, &offset);
        vector_normalize(&offset, &offset);
        vector_scale(&offset, &offset, 0.03F);
        vector_copy3(&particle.velocity, &offset);
        particle.fall = 0.05F;
        particle.mesh = 21;
        particle.life = rand() % quarter + life;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        float size = (random_fraction() * 0.5F + 0.8F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = rand() % 2 + 19;
        particle.angles.z = random_fraction() * TURN_RADIANS;
        vector_set(&particle.size, size + 0.1F, size + 0.1F, size + 0.1F, 0.0F);
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 127;
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        particle.life = rand() % quarter + life * 3 / 4;
        particle.angles.z = 0.0F;
        size = (random_fraction() * 0.6F + 1.4F) * scale;
        vector_set(&particle.size, size, size, size, 0.0F);
        // @hack redundant: offset set again to toward * 0.01, which it holds
        vector_scale(&offset, &toward, 0.01F);
        vector_add(&particle.position, &particle.position, &offset);
        particle_emit(mesh_growth_particles, &particle, &spread.x);
        particle.mesh = 22;
        // @hack redundant: velocity and fall stored again as they stand
        vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
        particle.fall = 0.0F;
        size = scale * 4.0F;
        vector_set(&particle.vars[0], size, size, size, 0.0F);
        for (int j = 0; j < 3; j++) {
            particle.life = rand() % quarter + life / 2;
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle_emit(mesh_growth_particles, &particle, &spread.x);
        }
    }
}
