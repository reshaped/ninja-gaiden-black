// spreading EFFECT_WEAPON_OVERLAY's particles over boxes about an item

#include <math.h>
#include <stdlib.h>
#include "math/angle.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/vector.h"
#include "model/shape.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/particle.h"
#include "render/color.h"
#include "unit/kinds.h"
#include "unit/unit.h"

#define BOXES 10 // no kind of item takes more than three
// the span of a spin about z, in radians a step
#define EFFECT_WEAPON_OVERLAY_SPIN_SPAN (HALF_TURN_RADIANS / 10)

// velocity_scale holds each particle's place in its box. particle_step places
// the particle from it before the first draw, so the current matrix that places
// it here doesn't matter
void effect_weapon_overlay_emit(Unit *unit)
{
    Vector offset;
    vector_set(&offset, 0.0F, 0.0F, 0.0F, 1.0F);
    if (!unit || unit->family != UNIT_ITEM || unit->shown != 1) {
        return;
    }
    ParticleList *list = effect_weapon_overlay_particles;
    if (!list) {
        return;
    }
    Particle particle;
    particle_reset(&particle);
    Vector spread;
    vector_set(&spread, 0.0F, 0.0F, 0.0F, 1.0F);
    particle.kind = EFFECT_WEAPON_OVERLAY;
    particle.trail_count = 0;
    particle.color = color_pack(effect_colors[2]);
    particle.fall = 0.0F;
    particle.model = unit->model;
    // @hack redundant: mesh 4 here and unk_1f4 below, which the loop sets
    // before each emit. bounce and velocity below stored as particle_reset
    // leaves them
    particle.mesh = 4;
    particle.meshes = 0;
    particle.faces_camera = 1;
    particle.bounce = 0.0F;
    particle.unit = unit;
    particle.alpha = 0.0F;
    particle.fades_near = 0;
    particle.unk_1f4 = 1.0F;
    vector_set(&particle.velocity, 0.0F, 0.0F, 0.0F, 0.0F);
    // box i takes counts[i] of count places. each place takes one particle, or
    // two of one size for ITEM_BOKU, ITEM_BOKUX and their ITEM_E_ kinds. a size
    // is sizes[i] times 0.7 to 1
    ModelShape boxes[BOXES];
    float sizes[BOXES];
    unsigned short counts[BOXES];
    unsigned short count;
    int first_mesh;
    short mesh_range;
    switch (unit->kind) {
    case ITEM_KATANA:
    case ITEM_E_KATA:
        count = 25;
        first_mesh = 3;
        mesh_range = 10;
        counts[0] = float_to_int(floor((double)(count * 0.5F)));
        sizes[0] = 0.28F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = 0.0F;
        boxes[0].box.y.low = -0.01F;
        boxes[0].box.z.low = 0.5F;
        boxes[0].box.x.high = 0.04F;
        boxes[0].box.y.high = 0.01F;
        boxes[0].box.z.high = 0.9F;
        counts[1] = count - counts[0];
        sizes[1] = 0.28F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.01F;
        boxes[1].box.y.low = -0.01F;
        boxes[1].box.z.low = -0.175F;
        boxes[1].box.x.high = 0.02F;
        boxes[1].box.y.high = 0.01F;
        boxes[1].box.z.high = 0.55F;
        break;
    case ITEM_SKATA:
    case ITEM_E_SKATA:
        count = 25;
        first_mesh = 20;
        mesh_range = 1;
        counts[0] = float_to_int(floor((double)(count * 0.5F)));
        sizes[0] = 0.28F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = 0.0F;
        boxes[0].box.y.low = -0.01F;
        boxes[0].box.z.low = 0.5F;
        boxes[0].box.x.high = 0.04F;
        boxes[0].box.y.high = 0.01F;
        boxes[0].box.z.high = 0.9F;
        counts[1] = count - counts[0];
        sizes[1] = 0.28F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.01F;
        boxes[1].box.y.low = -0.01F;
        boxes[1].box.z.low = -0.175F;
        boxes[1].box.x.high = 0.02F;
        boxes[1].box.y.high = 0.01F;
        boxes[1].box.z.high = 0.55F;
        break;
    case ITEM_SABER:
    case ITEM_E_SABER:
        count = 40;
        first_mesh = 3;
        mesh_range = 10;
        counts[0] = float_to_int(floor((double)(count * 0.5F)));
        sizes[0] = 0.28F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = 0.0F;
        boxes[0].box.y.low = -0.01F;
        boxes[0].box.z.low = 0.5F;
        boxes[0].box.x.high = 0.04F;
        boxes[0].box.y.high = 0.01F;
        boxes[0].box.z.high = 0.9F;
        counts[1] = count - counts[0];
        sizes[1] = 0.28F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.01F;
        boxes[1].box.y.low = -0.01F;
        boxes[1].box.z.low = -0.175F;
        boxes[1].box.x.high = 0.02F;
        boxes[1].box.y.high = 0.01F;
        boxes[1].box.z.high = 0.55F;
        break;
    case ITEM_SSABE:
    case ITEM_E_SSABE:
        count = 40;
        first_mesh = 3;
        mesh_range = 10;
        counts[0] = float_to_int(floor((double)(count * 0.5F)));
        sizes[0] = 0.28F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = 0.0F;
        boxes[0].box.y.low = -0.01F;
        boxes[0].box.z.low = 0.5F;
        boxes[0].box.x.high = 0.04F;
        boxes[0].box.y.high = 0.01F;
        boxes[0].box.z.high = 0.9F;
        counts[1] = count - counts[0];
        sizes[1] = 0.28F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.01F;
        boxes[1].box.y.low = -0.01F;
        boxes[1].box.z.low = -0.175F;
        boxes[1].box.x.high = 0.02F;
        boxes[1].box.y.high = 0.01F;
        boxes[1].box.z.high = 0.55F;
        break;
    case ITEM_BOKU:
    case ITEM_E_BOKU:
        particle.buffered = 1;
        count = 40;
        first_mesh = 3;
        mesh_range = 15;
        counts[0] = float_to_int(floor((double)(count * 0.3F)));
        sizes[0] = 0.28F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = 0.0F;
        boxes[0].box.y.low = -0.01F;
        boxes[0].box.z.low = 0.55F;
        boxes[0].box.x.high = 0.07F;
        boxes[0].box.y.high = 0.01F;
        boxes[0].box.z.high = 0.9F;
        counts[1] = count - counts[0];
        sizes[1] = 0.28F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.01F;
        boxes[1].box.y.low = -0.01F;
        boxes[1].box.z.low = -0.175F;
        boxes[1].box.x.high = 0.02F;
        boxes[1].box.y.high = 0.01F;
        boxes[1].box.z.high = 0.6F;
        break;
    case ITEM_BOKUX:
    case ITEM_E_BOKUX:
        count = 60;
        first_mesh = 3;
        mesh_range = 15;
        counts[0] = float_to_int(floor((double)(count * 0.3F)));
        sizes[0] = 0.5F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = -0.08F;
        boxes[0].box.y.low = -0.04F;
        boxes[0].box.z.low = 0.23F;
        boxes[0].box.x.high = -0.03F;
        boxes[0].box.y.high = 0.04F;
        boxes[0].box.z.high = 1.3F;
        counts[1] = float_to_int(floor((double)(count * 0.3F)));
        sizes[1] = 0.7F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = 0.08F;
        boxes[1].box.y.low = -0.04F;
        boxes[1].box.z.low = 0.23F;
        boxes[1].box.x.high = 0.12F;
        boxes[1].box.y.high = 0.04F;
        boxes[1].box.z.high = 1.3F;
        counts[2] = count - counts[1] - counts[0];
        sizes[2] = 0.4F;
        boxes[2].kind = MODEL_SHAPE_BOX;
        boxes[2].box.x.low = -0.02F;
        boxes[2].box.y.low = -0.02F;
        boxes[2].box.z.low = -0.57F;
        boxes[2].box.x.high = 0.02F;
        boxes[2].box.y.high = 0.02F;
        boxes[2].box.z.high = 0.23F;
        break;
    case ITEM_ZANBA:
    case ITEM_E_ZANBA:
    case ITEM_E_ZANBA2:
    case ITEM_E_ZANBA3:
        count = 50;
        first_mesh = 4;
        mesh_range = 10;
        counts[0] = float_to_int(floor((double)(count * 0.8F)));
        sizes[0] = 0.42000002F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = -0.1F;
        boxes[0].box.y.low = -0.05F;
        boxes[0].box.z.low = 0.10567F;
        boxes[0].box.x.high = 0.1F;
        boxes[0].box.y.high = 0.05F;
        boxes[0].box.z.high = 1.2F;
        counts[1] = count - counts[0];
        sizes[1] = 0.21000001F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.05F;
        boxes[1].box.y.low = -0.05F;
        boxes[1].box.z.low = -0.45F;
        boxes[1].box.x.high = 0.05F;
        boxes[1].box.y.high = 0.05F;
        boxes[1].box.z.high = 0.06F;
        break;
    case ITEM_KOKU:
    case ITEM_E_KOKU:
        count = 30;
        first_mesh = 3;
        mesh_range = 10;
        counts[0] = count;
        sizes[0] = 0.6F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = -0.05F;
        boxes[0].box.y.low = -0.02F;
        boxes[0].box.z.low = 0.1378F;
        boxes[0].box.x.high = 0.05F;
        boxes[0].box.y.high = 0.02F;
        boxes[0].box.z.high = 1.4462F;
        break;
    case ITEM_HAMMER:
    case ITEM_E_HAMMER:
    case ITEM_E_HAMMER2:
        count = 50;
        first_mesh = 14;
        mesh_range = 10;
        counts[0] = float_to_int(floor((double)(count * 0.2F)));
        sizes[0] = 0.42000002F;
        boxes[0].kind = MODEL_SHAPE_BOX;
        boxes[0].box.x.low = -0.25124F;
        boxes[0].box.y.low = -0.07F;
        boxes[0].box.z.low = 0.92F;
        boxes[0].box.x.high = 0.40584F;
        boxes[0].box.y.high = 0.05F;
        boxes[0].box.z.high = 0.97F;
        counts[1] = count - counts[0];
        sizes[1] = 0.28F;
        boxes[1].kind = MODEL_SHAPE_BOX;
        boxes[1].box.x.low = -0.05F;
        boxes[1].box.y.low = -0.07F;
        boxes[1].box.z.low = -0.6F;
        boxes[1].box.x.high = 0.05865F;
        boxes[1].box.y.high = 0.07F;
        boxes[1].box.z.high = 0.8F;
        break;
    default:
        return;
    }
    int box = 0;
    int earlier = 0;
    int number = 0;
    matrix_push(0);
    for (int i = 0; i < count; i++) {
        if (i > earlier + counts[box] - 1) {
            earlier += counts[box];
            box++;
            number = 0;
        }
        number++;
        particle.mesh = rand() % mesh_range + first_mesh;
        ModelShape *shape = &boxes[box];
        // @hack redundant: a test of the box's address, which is never null
        if (!shape) {
            continue;
        }
        // @hack redundant: unk_1f4 set to the box's index, which neither the
        // particle's step nor its draw reads
        particle.unk_1f4 = (float)box;
        float size = (random_fraction() * 0.3F + 0.7F) * sizes[box];
        vector_set(&particle.size, size, size, size, 1.0F);
        // @hack spelling: the loop sets life on each pass. the assignment could
        // move above the loop
        particle.life = PARTICLE_LIFE_UNTIL_REMOVED;
        // @hack redundant: the sphere and capsule cases, which no box takes
        switch (model_shape_class(shape->kind)) {
        case MODEL_SHAPE_CLASS_SPHERE:
            vector_random_sphere(&offset, shape->sphere.radius);
            break;
        case MODEL_SHAPE_CLASS_CAPSULE:
            vector_random_axis_capsule(&offset, &shape->capsule, 1);
            break;
        case MODEL_SHAPE_CLASS_BOX: {
            Vector corner;
            vector_set_xyz(&corner, shape->box.x.low, shape->box.y.low,
                           shape->box.z.low);
            Vector high;
            vector_set_xyz(&high, shape->box.x.high, shape->box.y.high,
                           shape->box.z.high);
            Vector extent;
            vector_subtract(&extent, &high, &corner);
            offset.x = random_fraction() * extent.x + corner.x;
            offset.y = random_fraction() * extent.y + corner.y;
            offset.z = (extent.z / counts[box]) * number + corner.z;
            break;
        }
        }
        if (unit->kind == ITEM_SKATA || unit->kind == ITEM_E_SKATA) {
            particle.angles.z = random_fraction() * TURN_RADIANS;
            particle.spin.z =
                (random_fraction() - 0.5F) * EFFECT_WEAPON_OVERLAY_SPIN_SPAN;
        }
        vector_copy(&particle.velocity_scale, &offset);
        matrix_current_transform_point(&particle.position.x, &offset.x);
        particle_emit(list, &particle, &spread.x);
        if (unit->kind == ITEM_BOKU || unit->kind == ITEM_E_BOKU) {
            particle.mesh = 0x12;
            // @hack redundant: here and in the arm below, the code works out
            // the position again and gets the same value
            matrix_current_transform_point(&particle.position.x, &offset.x);
            particle_emit(list, &particle, &spread.x);
        } else if (unit->kind == ITEM_BOKUX || unit->kind == ITEM_E_BOKUX) {
            particle.mesh = 0x12;
            matrix_current_transform_point(&particle.position.x, &offset.x);
            particle_emit(list, &particle, &spread.x);
        }
    }
    matrix_pop(1);
}
