// the decals, and unit_used_by_effects, in which effects mark their units

#include <math.h>
#include "effect/kinds.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "unit/unit.h"
#include "effect/decal/values.inc"

#define DECALS 50

// advance the mesh whenever age is a multiple of DECAL_MESH_STEPS, including
// age zero. a decal that starts at age zero shows its first mesh for one step
// at most
#define DECAL_MESH_FIRST 0x49
#define DECAL_MESH_LAST 0x4b
#define DECAL_CC_MESH_FIRST 0x25
#define DECAL_CD_MESH_FIRST 0x28
#define DECAL_CC_CD_MESH_LAST 0x27
#define DECAL_MESH_STEPS 4

// in steps. DECAL_LONG_LIFE is for while scene DECAL_LONG_LIFE_SCENE plays
#define DECAL_LIFE 120
#define DECAL_LONG_LIFE 240
#define DECAL_LONG_LIFE_SCENE 0xb

struct Decal {
    // in the world, or in unit's space while unit is set
    Matrix matrix;
    Model *model;
    Unit *source; // marked in unit_used_by_effects at each step
    Unit *unit; // the unit it lies on, or null
    float alpha;
    float unk_50; // nothing reads it
    int kind;
    short place; // its index in DecalPool.list
    short used;
    unsigned short age; // in steps
    unsigned short mesh; // of model
};

struct DecalPool {
    Decal entries[DECALS];
    Decal *list[DECALS]; // the decals in use, to list[last]
    int last; // -1 while none is in use
};

int decals_age = DECALS_AGE_INITIAL;

DecalPool decals;

int unit_used_by_effects[UNITS];

static inline void decal_mesh_queue(Decal *decal, const Matrix *matrix)
{
    mesh_queue(decal->model, 0, decal->mesh, matrix, decal->alpha,
               DRAW_GROUP_FRAME);
}

static inline void decal_clear(Decal *decal)
{
    // @hack spelling: decal_clear writes fields out of Decal declaration order
    decal->used = 0;
    decal->age = 0;
    decal->mesh = 0;
    decal->unk_50 = 1.0F;
    decal->kind = 0;
    decal->source = 0;
    decal->unit = 0;
}

void decals_reset(void)
{
    Decal *decal = decals.entries;
    for (int i = 0; i < DECALS; i++, decal++) {
        decal_clear(decal);
    }
    decals.last = -1;
}

// return a free decal, put last in pool's list, or null when none is free
Decal *decal_take(DecalPool *pool)
{
    Decal *decal = pool->entries;
    int left = DECALS;
    do {
        if (!decal->used) {
            break;
        }
        left--;
        decal++;
    } while (left > 0);
    if (left > 0) {
        pool->last++;
        pool->list[pool->last] = decal;
        decal->place = pool->last;
        decal->used = 1;
        return decal;
    }
    return 0;
}

// free decal, and move the last of pool's list into its place. it returns 0 for
// a null decal, a place outside the list or an empty pool, else 1
int decal_remove(Decal *decal, DecalPool *pool)
{
    int removed = 0;
    if (decal) {
        short place = decal->place;
        if (place >= 0 && place < DECALS) {
            int last = pool->last;
            if (last >= 0 && last < DECALS) {
                decal->used = 0;
                pool->list[pool->last]->place = place;
                pool->list[decal->place] = pool->list[pool->last];
                pool->last--;
                removed = 1;
            }
        }
    }
    return removed;
}

// the most a decal stands off its surface
#define DECAL_PUSH 0.05F

int decal_add(const Vector *normal, const Vector *toward, Model *model,
              unsigned short kind, Unit *source, Unit *unit, Vector *position)
{
    Decal *decal = decal_take(&decals);
    if (!decal) {
        return 0;
    }
    // @bug uninitialized: freeing a decal when its model or mesh goes away
    // leaves age intact. the next decal in that slot inherits the old age and
    // expires early with alpha above 0
    //
    // @hack spelling: write model last rather than in Decal declaration order
    decal->source = source;
    decal->unit = unit;
    decal->alpha = 1.0F;
    decal->kind = kind;
    decal->model = model;
    Vector along;
    floats3_copy_stepped(&along.x, &normal->x);
    Vector toward_copy;
    floats3_copy_stepped(&toward_copy.x, &toward->x);
    vector_set_length(&along, &along, random_fraction() * DECAL_PUSH);
    floats3_add_stepped(&position->x, &position->x, &along.x);
    Vector z_to_normal_axis;
    vector_cross_inline(&z_to_normal_axis, &axis_z, normal);
    vector_normalize(&z_to_normal_axis, &z_to_normal_axis);
    vector_normalize(&along, normal);
    float tilt;
    float turn;
    vector_turn_and_tilt(&along, &toward_copy, &tilt, &turn);
    tilt -= random_fraction() * QUARTER_TURN_RADIANS;
    float scale;
    // @bug uninitialized: an unhandled kind such as EFFECT_PART_SPURT, which
    // shares the blood's list, keeps the old mesh and leaves scale unset. scale
    // shares a stack slot with turn, so it ranges from -pi to pi. negative
    // scale turns the decal inside out
    switch (decal->kind) {
    case 0:
        scale = random_fraction() * 0.8F;
        decal->mesh = DECAL_MESH_FIRST;
        break;
    case EFFECT_DECAL_CD:
        scale = random_fraction() * 0.8F;
        // @bug logic: the first mesh already exceeds DECAL_CC_CD_MESH_LAST.
        // decals_step misses the end test and keeps advancing until expiry
        decal->mesh = DECAL_CD_MESH_FIRST;
        break;
    case EFFECT_BLOOD_CC:
        scale = random_fraction() * 0.2F + 0.7F;
        decal->mesh = DECAL_CC_MESH_FIRST;
        break;
    case EFFECT_BLOOD:
    case EFFECT_DEFEAT:
        scale = random_fraction() * 0.2F + 0.7F;
        decal->mesh = DECAL_MESH_FIRST;
        break;
#ifdef NGB_ARM64
    default:
        scale = turn;
        break;
#endif
    }
    // @hack spelling: each arm builds the matrix. a single build could move
    // above the test
    float sine;
    float cosine;
    if (!decal->unit) {
        matrix_push_base();
        matrix_translate(&position->x);
        matrix_rotate_axis_in(&matrix_current, &along.x, sin(tilt), cos(tilt));
        angle_sin_cos(vector_angle_units(&axis_z, normal), &sine, &cosine);
        matrix_rotate_axis_in(&matrix_current, &z_to_normal_axis.x, sine,
                              cosine);
        matrix_scale(scale, scale, scale);
        matrix_copy_inline(&decal->matrix, &matrix_current);
        matrix_pop(1);
    } else {
        __declspec(align(16)) Matrix in_world;
        matrix_push_base();
        matrix_translate(&position->x);
        matrix_rotate_axis_in(&matrix_current, &along.x, sin(tilt), cos(tilt));
        angle_sin_cos(vector_angle_units(&axis_z, normal), &sine, &cosine);
        matrix_rotate_axis_in(&matrix_current, &z_to_normal_axis.x, sine,
                              cosine);
        matrix_scale(scale, scale, scale);
        matrix_copy_inline(&in_world, &matrix_current);
        matrix_pop(1);
        // from the world to the unit's space
        matrix_load_at(decal->unit->matrices, decal->unit->position);
        matrix_invert_rigid();
        matrix_translate(&position->x);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 in_world.m);
        matrix_copy_inline(&decal->matrix, &matrix_current);
    }
    return 1;
}

int decals_step(void)
{
    Decal **at = decals.list;
    int last = decals.last;
    if (last < 0) {
        return 0;
    }
    unsigned short life =
        scene_current != DECAL_LONG_LIFE_SCENE ? DECAL_LIFE : DECAL_LONG_LIFE;
    float fade = 1.0F / life;
    // scan through the original last index. when decal_remove moves a decal to
    // an index already visited, the old copy is still in reach
    for (int i = 0; i <= last; i++, at++) {
        Decal *decal = *at;
        if (decal->model->nodes.made != 1) {
            decal_remove(decal, &decals);
            continue;
        }
#ifdef NGB_ARM64
        // blood particles can leave a decal without an owning unit. the
        // Xbox subtracts units from null and writes outside the mark array
        if (decal->source) {
#endif
            unit_used_by_effects[decal->source - units] = 1;
#ifdef NGB_ARM64
        }
#endif
        unsigned short mesh_last =
            decal->kind >= EFFECT_BLOOD_CC && decal->kind <= EFFECT_DECAL_CD
                ? DECAL_CC_CD_MESH_LAST
                : DECAL_MESH_LAST;
        if (decal->mesh != mesh_last && decal->age % DECAL_MESH_STEPS == 0) {
            decal->mesh++;
        }
        if (decals_age) {
            decal->alpha -= fade;
            decal->age++;
            if (decal->age > life) {
                decal_remove(decal, &decals);
                decal_clear(decal);
            }
        }
    }
    return 1;
}

int decals_queue(void)
{
    int last = decals.last;
    Decal **at = decals.list;
    if (last < 0) {
        return 0;
    }
    int left = last + 1;
    do {
        Decal *decal = *at;
        if (decal->used == 1) {
            Model *model = decal->model;
            if (model_file_info(model->file)->mesh_count > decal->mesh) {
                if (!decal->unit) {
                    decal_mesh_queue(decal, &decal->matrix);
                } else {
                    matrix_load_at(decal->unit->matrices,
                                   decal->unit->position);
                    matrix_translate_xyz(decal->matrix.m[12],
                                         decal->matrix.m[13],
                                         decal->matrix.m[14]);
                    // @bug logic: the point moves into world space but the
                    // rotation stays local. the decal misses both the initial
                    // unit rotation and all later turns
                    __declspec(align(16)) Matrix drawn;
                    matrix_copy_inline(&drawn, &decal->matrix);
                    drawn.m[12] = matrix_current.m[12];
                    drawn.m[13] = matrix_current.m[13];
                    drawn.m[14] = matrix_current.m[14];
                    decal_mesh_queue(decal, &drawn);
                }
            } else {
                decal_remove(decal, &decals);
            }
        }
        at++;
    } while (--left);
    return 1;
}
