// springs adjust morph weights as the unit's parts move

#include <math.h>
#include "game/play.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/morph.h"
#include "model/node.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// 0.6 times level plus 0.4 times its square root, where the root takes the
// sign of level
//
// @hack spelling: SPRING_CURVE is a macro that casts each root product to float
// inside separate parentheses and adds in double. an inline function in float
// can replace it
#define SPRING_CURVE(level)                                                    \
    ((double)((level) < 0.0F ? ((float)(sqrt(-(level)) * -0.4F))               \
                             : ((float)(sqrt(level) * 0.4F))) +                \
     (level) * 0.6F)

#define FADE_STEPS 16

#define MORPH_SPRINGS 32

// choose the weight by the sign of the curved level
#define SPRING_WEIGHT_POSITIVE 1
#define SPRING_WEIGHT_NEGATIVE 0

#define SPRING_STIFFNESS 0.096F
#define SPRING_SPEED_KEPT 0.95F
#define SPRING_AYANE_STIFFNESS 0.128F
#define SPRING_AYANE_SPEED_KEPT 0.85F
#define SPRING_INERTIA 30.0F
#define SPRING_REST_UPRIGHT 0.25F
#define SPRING_REST_STEPS 2

// the point of the part whose moves drive its spring
#define SPRING_POINT_Y 0.2F
#define SPRING_POINT_Z 0.3F

// a level that a part's moves push off its rest, and that springs back
struct MorphSpring {
    // the first three fields form the MorphClearCall that frees this entry
    MorphSpring *next;
    MorphSpring *self;
    void (*release)(MorphSpring *spring);
    int kind; // MORPH_KIND_SPRING, to tell it from other clear calls
    Morph *morph;
    float stiffness; // speed lost per step per unit above rest
    float speed_kept; // the share of its speed kept each step
    float inertia; // how hard the point's acceleration pushes it
    float rest_upright; // resting level when upright. 0 upside down
    char pad_24[0xc];
    float point[4]; // in the world
    float previous[3]; // the point a step ago
    char pad_4c[4];
    float move[4]; // last step's displacement in part space
    float move_before[4]; // and in the step before
    float move_change[4];
    float up_y; // the y, in the world, of the part's y axis
    float speed; // level change per step
    float level; // -1 to 1
    float curved; // the level by SPRING_CURVE
    unsigned short part; // the morph's mesh_index
    signed char rest_steps; // the steps that it still stays at rest
    bool used;
    char pad_94[0xc];
};

MorphSpring morph_springs[MORPH_SPRINGS];

int node_morphs_fade(ModelNode *node)
{
    if (!node) {
        return 0;
    }
    for (Morph *morph = node->morphs; morph; morph = morph->next) {
        if ((morph->kind != MORPH_KIND_KEPT || world_paused) && !morph->aimed) {
            node_morph_select(node, morph->key, 0, 0.0F, FADE_STEPS);
        }
    }
    return 1;
}

int unit_morphs_fade(Unit *unit)
{
    if (unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    Model *model = unit->model;
    if (!model) {
        return 0;
    }
    ModelNode *node = model_node_first(model, 0);
    while (node) {
        ModelNode *first = node;
        for (; node; node = node->next_of_mesh) {
            node_morphs_fade(node);
        }
        node = first->first_of_next_mesh;
    }
    return 1;
}

int unit_morph_select(Unit *unit, unsigned int mesh_index, int key,
                      unsigned int weight, float value, int time)
{
    int result = 0;
    if (unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    if (!unit->model) {
        return 0;
    }
    for (ModelNode *node = model_node_first(unit->model, mesh_index); node;
         node = node->next_of_mesh) {
        result |= node_morph_select(node, key, weight, value, time);
    }
    return result;
}

int unit_morph_pulse(Unit *unit, unsigned int mesh_index, int key, int weight,
                     int rise, int fall)
{
    int result = 0;
    if (unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    if (!unit->model) {
        return 0;
    }
    for (ModelNode *node = model_node_first(unit->model, mesh_index); node;
         node = node->next_of_mesh) {
        result |= node_morph_pulse(node, key, weight, rise, fall);
    }
    return result;
}

int unit_morph_script_add(Unit *unit, MorphScript *script)
{
    if (unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    if (!script) {
        return 0;
    }
    if (!morph_script_is_valid(script)) {
        return 0;
    }
    for (int i = 0; i < unit->part_count && i < UNIT_PARTS; i++) {
        if (unit->part_used[i] && script->mesh_index == unit->part_entries[i]) {
            return node_morph_script_add(unit->part_nodes[i], script, true,
                                         false);
        }
    }
    return 0;
}

int unit_morph_scripts_remove(Unit *unit)
{
    if (unit->family == UNIT_NO_FAMILY) {
        return 0;
    }
    for (int i = 0; i < unit->part_count && i < UNIT_PARTS; i++) {
        if (unit->part_used[i]) {
            node_morph_scripts_remove(unit->part_nodes[i]);
        }
    }
    return 1;
}

MorphSpring *morph_spring_unused(void)
{
    MorphSpring *result = 0;
    for (unsigned int i = 0; i < MORPH_SPRINGS; i++) {
        if (!morph_springs[i].used) {
            result = &morph_springs[i];
            break;
        }
    }
    return result;
}

void morph_spring_release(MorphSpring *spring)
{
    if (spring) {
        spring->used = false;
    }
}

// put the morph's spring at rest, as its part now stands. a morph without a
// spring takes one. it returns 0 if none is free
int morph_spring_start(Unit *unit, Morph *morph)
{
    MorphSpring *spring = morph->springs;
    while (spring) {
        if (spring->kind == MORPH_KIND_SPRING && spring->morph == morph &&
            spring->used) {
            break;
        }
        spring = spring->next;
    }
    if (!spring) {
        spring = morph_spring_unused();
        if (!spring) {
            return 0;
        }
        spring->used = true;
        spring->self = spring;
        spring->next = 0;
        spring->release = morph_spring_release;
        spring->kind = MORPH_KIND_SPRING;
        spring->morph = morph;
        if (!morph->springs) {
            morph->springs = spring;
        } else {
            MorphSpring *last = morph->springs;
            while (last->next) {
                last = last->next;
            }
            last->next = spring;
        }
    }
    spring->part = morph->mesh_index;
    // @bug logic: the family isn't tested, here or in morph_spring_step, so an
    // ITEM_G_FL's spring takes CHAR_AYANE's stiffness and speed_kept
    if (unit->kind == CHAR_AYANE) {
        spring->stiffness = SPRING_AYANE_STIFFNESS;
        spring->speed_kept = SPRING_AYANE_SPEED_KEPT;
    } else {
        spring->stiffness = SPRING_STIFFNESS;
        spring->speed_kept = SPRING_SPEED_KEPT;
    }
    spring->inertia = SPRING_INERTIA;
    spring->rest_upright = SPRING_REST_UPRIGHT;
    floats4_clear(spring->move);
    floats4_clear(spring->move_before);
    floats4_clear(spring->move_change);
    spring->speed = 0.0F;
    // @hack redundant: level cleared, though stored again before it is read
    spring->level = 0.0F;
    spring->rest_steps = SPRING_REST_STEPS;
    matrix_push(0);
    matrix_load_at(unit->matrices, unit->position);
    matrix_product(&matrix_current,
                   &unit->matrices[UNIT_OWN_MATRICES + spring->part],
                   &matrix_current);
    Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
    matrix_current_transform_direction_in_place(&up.x);
    spring->up_y = up.y;
    Vector on_part = {0.0F, SPRING_POINT_Y, SPRING_POINT_Z};
    matrix_transform_point_from_to(&matrix_current, &on_part.x, spring->point);
    floats3_copy(spring->previous, spring->point);
    matrix_pop(1);
    float half = spring->rest_upright * 0.5F;
    spring->level = (spring->up_y + 1.0F) * half;
    spring->curved = (spring->up_y + 1.0F) * half;
    spring->curved = SPRING_CURVE(spring->curved);
    return 1;
}

// move the morph's spring a step, or start it, and select the weight for its
// level. it returns 0 if the morph has no spring and none is free
int morph_spring_step(Morph *morph, Unit *unit, ModelNode *node)
{
    MorphSpring *spring = morph->springs;
    while (spring) {
        if (spring->kind == MORPH_KIND_SPRING && spring->morph == morph &&
            spring->used) {
            break;
        }
        spring = spring->next;
    }
    if (!spring) {
        spring = morph_spring_unused();
        if (!spring) {
            return 0;
        }
        spring->used = true;
        spring->self = spring;
        spring->next = 0;
        spring->release = morph_spring_release;
        spring->kind = MORPH_KIND_SPRING;
        spring->morph = morph;
        if (!morph->springs) {
            morph->springs = spring;
        } else {
            MorphSpring *last = morph->springs;
            while (last->next) {
                last = last->next;
            }
            last->next = spring;
        }
        spring->part = morph->mesh_index;
        if (unit->kind == CHAR_AYANE) {
            spring->stiffness = SPRING_AYANE_STIFFNESS;
            spring->speed_kept = SPRING_AYANE_SPEED_KEPT;
        } else {
            spring->stiffness = SPRING_STIFFNESS;
            spring->speed_kept = SPRING_SPEED_KEPT;
        }
        spring->inertia = SPRING_INERTIA;
        spring->rest_upright = SPRING_REST_UPRIGHT;
        floats4_clear(spring->move);
        floats4_clear(spring->move_before);
        floats4_clear(spring->move_change);
        spring->speed = 0.0F;
        spring->level = 0.0F;
        spring->rest_steps = SPRING_REST_STEPS;
        matrix_push(0);
        matrix_load_at(unit->matrices, unit->position);
        matrix_product(&matrix_current,
                       &unit->matrices[UNIT_OWN_MATRICES + spring->part],
                       &matrix_current);
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_current_transform_direction_in_place(&up.x);
        spring->up_y = up.y;
        Vector on_part = {0.0F, SPRING_POINT_Y, SPRING_POINT_Z};
        matrix_transform_point_from_to(&matrix_current, &on_part.x,
                                       spring->point);
        floats3_copy(spring->previous, spring->point);
        matrix_pop(1);
        float half = spring->rest_upright * 0.5F;
        spring->level = (spring->up_y + 1.0F) * half;
        spring->curved = (spring->up_y + 1.0F) * half;
        spring->curved = SPRING_CURVE(spring->curved);
    } else {
        matrix_push(0);
        floats3_copy(spring->previous, spring->point);
        floats3_copy(spring->move_before, spring->move);
        matrix_load_at(unit->matrices, unit->position);
        matrix_product(&matrix_current,
                       &unit->matrices[UNIT_OWN_MATRICES + spring->part],
                       &matrix_current);
        Vector on_part = {0.0F, SPRING_POINT_Y, SPRING_POINT_Z};
        matrix_transform_point_from_to(&matrix_current, &on_part.x,
                                       spring->point);
        Vector up = {0.0F, 1.0F, 0.0F, 0.0F};
        matrix_current_transform_direction_in_place(&up.x);
        spring->up_y = up.y;
        // @hack redundant: copy the current matrix before loading the inverse.
        // matrix_load_inverse(&matrix_current) needs no copy
        __declspec(align(16)) Matrix placed;
        matrix_current_get(&placed);
        matrix_load_inverse(&placed);
        Vector previous; // last point in the current part frame
        matrix_current_transform_point(&previous.x, spring->previous);
        floats3_subtract(spring->move, &on_part.x, &previous.x);
        floats3_subtract(spring->move_change, spring->move,
                         spring->move_before);
        float rest = ((spring->rest_upright * 0.5F) * spring->up_y) +
                     (spring->rest_upright * 0.5F);
        if (spring->rest_steps > 0) {
            spring->speed = 0.0F;
            spring->level = rest;
        } else {
            float speed = spring->speed_kept * spring->speed -
                          (spring->level - rest) * spring->stiffness -
                          spring->move_change[AXIS_Y] * spring->inertia;
            spring->speed = speed;
            spring->level += speed;
        }
        if (spring->level > 1.0F) {
            spring->level = 1.0F;
            if (spring->speed > 0.0F) {
                spring->speed = 0.0F;
            }
        } else if (spring->level < -1.0F) {
            spring->level = -1.0F;
            if (spring->speed < 0.0F) {
                spring->speed = 0.0F;
            }
        }
        spring->curved = spring->level;
        spring->curved = SPRING_CURVE(spring->curved);
        matrix_pop(1);
        if (spring->rest_steps > 0) {
            spring->rest_steps--;
        }
    }
    if (spring->curved >= 0.0F) {
        node_morph_select(node, morph->key, SPRING_WEIGHT_POSITIVE,
                          spring->curved, 1);
    } else if (spring->curved < 0.0F) {
        node_morph_select(node, morph->key, SPRING_WEIGHT_NEGATIVE,
                          -spring->curved, 1);
    }
    return 1;
}

void unit_morph_springs_start(Unit *unit)
{
    int count = unit->part_count;
    if (unit->family == UNIT_OBJECT) {
        count = UNIT_PARTS;
    }
    for (int i = 0; i < count && i < UNIT_PARTS; i++) {
        if (unit->part_used[i]) {
            ModelNode *node = unit->part_nodes[i];
            if (node) {
                Morph *morph = node->morphs;
                if (morph) {
                    switch (morph->kind) {
                    case MORPH_KIND_SPRING:
                        morph_spring_start(unit, morph);
                        break;
                    }
                }
            }
        }
    }
}

void units_morph_springs_start(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_NO_FAMILY) {
            unit_morph_springs_start(unit);
        }
    }
}

void units_morph_springs_step(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_NO_FAMILY) {
            int count = unit->part_count;
            if (unit->family == UNIT_OBJECT) {
                count = UNIT_PARTS;
            }
            for (int j = 0; j < count && j < UNIT_PARTS; j++) {
                if (unit->part_used[j]) {
                    ModelNode *node = unit->part_nodes[j];
                    if (node) {
                        Morph *morph = node->morphs;
                        if (morph) {
                            switch (morph->kind) {
                            case MORPH_KIND_SPRING:
                                morph_spring_step(morph, unit, node);
                                break;
                            }
                        }
                    }
                }
            }
        }
    }
}
