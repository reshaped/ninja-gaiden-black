#include <math.h>
#include <string.h>
#include "lighting/effect_light.h"
#include "lighting/light_fade.h"
#include "lighting/light_group.h"
#include "lighting/light_kinds.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float_cast.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "object/info.h"
#include "render/draw_queue.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/unit.h"

#define NODE_LIGHTS_KEPT 0x200 // the copies a frame's nodes share

// compare squared distances. skip units at LIGHT_UNIT_FAR or farther and mark
// each selected distance LIGHT_UNIT_TAKEN
#define LIGHT_UNIT_FAR 999999.0F
#define LIGHT_UNIT_TAKEN 1000000.0F

void unit_node_light(Unit *unit, LightingFile *file, ModelNode *node,
                     LightingSet *set, int mesh_index, int index, float radius);
void node_light_from_unit(int index, int unit_index);
int node_lights_keep(ModelNode *node);
void light_list_add(GroupLight *list, const Vector *point, LightingFile *file,
                    const int *path, int ignore_distance, int *count,
                    int unread, float scale);
void light_fade_start(LightGroup *groups, int group, const int *path, int other,
                      int steps);

unsigned char node_lights_used[NODE_LIGHTS];

NodeLight node_lights[NODE_LIGHTS];

float lighting_box_share;

Vector *lit_directions[LIGHTING_SET_LIGHTS];

float point_light_weights[POINT_LIGHT_WEIGHTS];

NodeLight node_lights_kept[NODE_LIGHTS_KEPT];

float *lit_ambient;

float *lit_colors[LIGHTING_SET_LIGHTS];

// make to a unit vector turned from +z toward +x by turn and tilted down by
// tilt, with both angles in radians
//
// @hack type: a helper in doubles rather than float sines and cosines in line
static inline void direction_from_radians(float *to, double tilt, double turn)
{
    float c = (float)cos(tilt);
    to[0] = (float)(sin(turn) * c);
    to[1] = (float)-sin(tilt);
    to[2] = (float)(cos(turn) * c);
}

static inline bool room_listed(const signed char *rooms, unsigned char room)
{
    if (!rooms) {
        return true;
    }
    for (; *rooms != -1; rooms++) {
        if (*rooms == room) {
            return true;
        }
    }
    return false;
}

static inline NodeLight *node_light_take(void)
{
    unsigned int at = node_lights_kept_count;
    node_lights_kept_count++;
    return &node_lights_kept[at];
}

static inline bool light_path_matches(const signed char *path,
                                      const int *wanted)
{
    while (*path != LIGHT_PATH_END) {
        if (*wanted++ != *path++) {
            return false;
        }
    }
    if (*wanted != LIGHT_PATH_END) {
        return false;
    }
    return true;
}

void unit_model_light(int index)
{
    if (steps_left().count) {
        return;
    }
    Unit *unit = &units[index];
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    Model *model = unit->model;
    ModelNode *node = model->nodes.first;
    LightingSet *set = unit->family == UNIT_OBJECT ? &lighting.current
                                                   : &lighting.unit_current;
    unsigned int each_mesh = model_file_info(model->file)->light_each_mesh;
    unsigned int count = unit->family == UNIT_OBJECT
                             ? object_infos[unit->record].part_count
                             : model_file_info(model->file)->mesh_count;
    if (!count) {
        return;
    }
    if (each_mesh) {
        for (unsigned int i = 0; i < count; i++) {
            if (unit->family == UNIT_OBJECT) {
                node = unit->part_nodes[i];
            }
            unit_node_light(
                unit, file, node, set, i, index,
                model_file_mesh(unit->model->file, node->mesh_index)->sphere.w);
            node = node->first_of_next_mesh;
        }
    } else {
        int mesh_index =
            unit->family == UNIT_CHARACTER
                ? model_tree_entry_inline(model, PART_TREE_FOCUS)->children[0]
                : unit->part_entries[0];
        ModelNode *lit = node_find(&model->nodes, mesh_index);
        unit_node_light(
            unit, file, lit, set, mesh_index, index,
            model_file_mesh(model->file, lit->mesh_index)->sphere.w);
        for (unsigned int i = 0; i < count; i++) {
            if (unit->family == UNIT_OBJECT) {
                node = unit->part_nodes[i];
            }
            node->lighting = lit->lighting;
            node = node->first_of_next_mesh;
        }
    }
}

// sample lighting at a character's PART_TREE_FOCUS point, or at another unit's
// position, and keep it for node. mesh_index is the mesh that mesh_is_lit tests
void unit_node_light(Unit *unit, LightingFile *file, ModelNode *node,
                     LightingSet *set, int mesh_index, int index, float radius)
{
    int count = 0;
    const Vector *at;
    if (unit->family != UNIT_CHARACTER) {
        at = &unit->positions[0];
    } else {
        int focus = model_tree_entry(unit->model, PART_TREE_FOCUS)->children[0];
        at = &unit->points[focus];
    }
    Vector point;
    floats3_copy(&point.x, &at->x);
    point.w = radius;
    memset(node_lights_used, 0, sizeof(node_lights_used));
    for (unsigned int i = 0; i < POINT_LIGHT_WEIGHTS; i++) {
        point_light_weights[i] = 0.0F;
    }
    memset(node_lights, 0, sizeof(node_lights));
    lighting_box_share = 0.0F;
    // @hack redundant: point_copy duplicates point
    Vector point_copy;
    floats3_copy(&point_copy.x, &at->x);
    point_copy.w = radius;
    int effect_light;
    if (effect_light_find(&point_copy, &effect_light, 1) == 1) {
        node_light_from_effect_light(effect_light);
    }
    if (effect_light_find(&point_copy, &effect_light, 0) == 1) {
        node_light_from_effect_light(effect_light);
    }
    Vector directions[LIGHTING_SET_LIGHTS];
    if (mesh_is_lit(unit->model->file, mesh_index)) {
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            // @hack type: long double angles and double sines, narrowed, rather
            // than floats throughout
            long double turn =
                ANGLE_RADIANS(set->lights[i].turn - ANGLE_HALF_TURN);
            long double tilt = ANGLE_RADIANS(set->lights[i].tilt);
            float c = (float)cos((double)tilt);
            directions[i].x = FLOAT_UNROUNDED(sin((double)turn)) * c;
            directions[i].y = -(float)sin((double)tilt);
            directions[i].z = FLOAT_UNROUNDED(cos((double)turn)) * c;
            lit_directions[i] = &directions[i];
            lit_colors[i] = set->lights[i].color;
        }
        lit_ambient = set->ambient;
        LightGroup *groups =
            unit->family != UNIT_OBJECT ? file->unit_groups : file->groups;
        if (groups) {
            int i = 0;
            int added_linked = 0;
            for (LightGroup *group = groups; group->lights; group++, i++) {
                if (!turned_bounds_contain(&group->bounds, &at->x) ||
                    !room_listed(group->rooms, unit->room)) {
                    continue;
                }
                float scale = 1.0F;
                int path = LIGHT_PATH_END;
                if (unit_light_group_state[index] ==
                    UNIT_LIGHT_GROUP_ENTERING) {
                    if (i == unit_light_group[index]) {
                        scale = 1.0F - unit_light_group_fade[index] *
                                           (1.0F / UNIT_LIGHT_GROUP_FADE_STEPS);
                    }
                } else if (unit_light_group_unlinked[index]) {
                    scale = 1.0F - unit_light_group_fade[index] *
                                       (1.0F / UNIT_LIGHT_GROUP_FADE_STEPS);
                }
                light_list_add(group->lights, &point, file, &path, 0, &count, 2,
                               scale);
                if (group->linked) {
                    for (signed char *linked = group->linked; *linked != -1;
                         linked++) {
                        float linked_scale = 1.0F;
                        int linked_path = LIGHT_PATH_END;
                        if (unit_light_group_state[index] ==
                            UNIT_LIGHT_GROUP_LEAVING) {
                            if (*linked == unit_light_group[index]) {
                                linked_scale =
                                    unit_light_group_fade[index] *
                                    (1.0F / UNIT_LIGHT_GROUP_FADE_STEPS);
                            }
                        } else if (unit_light_group_state[index] ==
                                   UNIT_LIGHT_GROUP_ENTERING) {
                            if (*linked == unit_light_group[index]) {
                                linked_scale =
                                    1.0F -
                                    unit_light_group_fade[index] *
                                        (1.0F / UNIT_LIGHT_GROUP_FADE_STEPS);
                            }
                        }
                        light_list_add(groups[*linked].lights, &point, file,
                                       &linked_path, 0, &count, 2,
                                       linked_scale);
                    }
                    added_linked = 1;
                }
                break;
            }
            if (!added_linked &&
                unit_light_group_state[index] == UNIT_LIGHT_GROUP_LEAVING &&
                unit_light_group[index] != -1) {
                int path = LIGHT_PATH_END;
                light_list_add(groups[unit_light_group[index]].lights, &point,
                               file, &path, 0, &count, 2,
                               unit_light_group_fade[index] *
                                   (1.0F / UNIT_LIGHT_GROUP_FADE_STEPS));
            }
        }
        // slot 0 carries ambient colour even when its light is off
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
            if (set->lights[i].on) {
                node_lights[i].kind = NODE_LIGHT_DIRECTIONAL;
                Vector direction;
                floats3_copy(&direction.x, &lit_directions[i]->x);
                direction_transform(&direction.x, &direction.x,
                                    &map_frames[map_frame_current].to_world);
                float turn;
                float tilt;
                vector_turn_and_tilt(&x_axis, &direction, &tilt, &turn);
                node_lights[i].tilt = angle_from_radians(tilt);
                // @bug logic: vector_turn_and_tilt and game_light_set differ by
                // a quarter turn about y
                node_lights[i].turn = angle_from_radians(turn);
                node_lights[i].attenuation.constant = 1.0F;
                floats3_copy(node_lights[i].color, lit_colors[i]);
                node_lights_used[i] = 1;
            } else if (i != 0) {
                node_lights[i].kind = NODE_LIGHT_OFF;
                node_lights_used[i] = 0;
            } else {
                node_lights[0].kind = NODE_LIGHT_OFF;
                node_lights_used[0] = 1;
            }
        }
        floats3_copy(node_lights[0].ambient, lit_ambient);
    } else {
        node_lights[0].kind = NODE_LIGHT_OFF;
        node_lights_used[0] = 1;
        node_lights[0].ambient[0] = 1.0F;
        node_lights[0].ambient[1] = 1.0F;
        node_lights[0].ambient[2] = 1.0F;
    }
    // fill free point slots with emitting units in range, nearest first if
    // necessary
    //
    // @hack redundant: selections beyond NODE_LIGHT_POINTS are unused
    int picks[NODE_LIGHTS - NODE_LIGHT_FIRST_POINT];
    unsigned int n;
    float distances[UNITS];
    if (light_unit_count <= (unsigned int)(NODE_LIGHT_POINTS - count)) {
        n = 0;
        for (unsigned int i = 0; i < light_unit_count; i++) {
            Unit *giver = &units[light_units[i]];
            float reach_squared = giver->light.range * giver->light.range;
            if (giver->family == UNIT_CHARACTER) {
                if (reach_squared >
                    vector_distance_squared_inline(
                        at, &giver->points[giver->light.part])) {
                    picks[n] = light_units[i];
                    n++;
                }
            } else if (reach_squared > vector_distance_squared_inline(
                                           at, &giver->positions[0])) {
                picks[n] = light_units[i];
                n++;
            }
        }
    } else {
        unsigned int nearest_count = 0;
#ifdef NGB_ARM64
        // what the xbox stack holds past the distances added is unknown.
        // choose no unit by it
        for (int i = 0; i < UNITS; i++) {
            distances[i] = LIGHT_UNIT_TAKEN;
        }
#endif
        float *distance = distances;
        for (short *id = light_units; *id >= 0; id++) {
            Unit *giver = &units[*id];
            float reach_squared = giver->light.range * giver->light.range;
            float apart_squared;
            if (giver->family == UNIT_CHARACTER) {
                apart_squared = vector_distance_squared_inline(
                    at, &giver->points[giver->light.part]);
            } else {
                apart_squared =
                    vector_distance_squared_inline(at, &giver->positions[0]);
            }
            // @bug logic: distances skip out-of-range units but light_units
            // keeps them. after the first skip the search can choose an
            // out-of-range unit using a later unit's distance
            if (reach_squared > apart_squared) {
                *distance = apart_squared;
                distance++;
            }
        }
        while (nearest_count < (unsigned int)(NODE_LIGHT_POINTS - count)) {
            int best = -1;
            float nearest = LIGHT_UNIT_FAR;
            int j = 0;
            float *d = distances;
            for (short *id = light_units; *id >= 0; j++, d++, id++) {
                // @bug uninitialized: past the distances added, *d is
                // whatever the entry held
                if (nearest > *d) {
                    nearest = *d;
                    best = j;
                }
            }
            if (best == -1) {
                break;
            }
            picks[nearest_count] = light_units[best];
            distances[best] = LIGHT_UNIT_TAKEN;
            nearest_count++;
        }
        n = nearest_count;
    }
    for (unsigned int i = 0; i < n; i++) {
        node_light_from_unit(NODE_LIGHT_FIRST_POINT + count + i, picks[i]);
        node_lights_used[NODE_LIGHT_FIRST_POINT + count + i] = 1;
    }
    node_lights_keep(node);
}

// spotlight angles follow the NodeLight convention
#define UNIT_SPOT_THETA 0.5235988F
#define UNIT_SPOT_PHI 0.7853982F

// copy a unit light in world space. ignore invalid unit and light indices
void node_light_from_unit(int index, int unit_index)
{
    if (unit_index < 0 || unit_index >= UNITS || index < 0 ||
        index >= NODE_LIGHTS) {
        return;
    }
    Unit *unit = &units[unit_index];
    UnitLight *from = &unit->light;
    NodeLight *to = &node_lights[index];
    float reach = from->range;
    to->kind = from->kind;
    to->color[0] = from->color[0];
    to->color[1] = from->color[1];
    to->color[2] = from->color[2];
    to->range = reach;
    to->attenuation.constant = 0.0F;
    to->attenuation.quadratic = 0.0F;
    if (reach != 0.0F) {
        to->attenuation.linear = (from->falloff + 0.01F) / reach * 3.0F;
    } else {
        to->attenuation.linear = 1.0F;
    }
    matrix_stack_push();
    Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
    matrix_load_at(&unit->matrices[0], unit->position);
    if (unit->family == UNIT_CHARACTER) {
        matrix_multiply(&unit->matrices[UNIT_OWN_MATRICES + from->part]);
    }
    Vector direction;
    direction_from_radians(&direction.x, angle_radians(from->tilt),
                           angle_radians(from->turn - ANGLE_HALF_TURN));
    matrix_current_transform_direction_in_place(&direction.x);
    float turn;
    float tilt;
    vector_turn_and_tilt(&x_axis, &direction, &tilt, &turn);
    to->tilt = angle_from_radians(tilt);
    // @bug logic: the yaw convention differs from game_light_set by a quarter
    // turn for spot and directional lights
    to->turn = angle_from_radians(turn);
    Vector position;
    if (unit->family == UNIT_CHARACTER) {
        matrix_current_transform_direction(&position.x, from->offset);
        // @hack redundant: write to->position twice even though the final sums
        // are enough
        to->position[0] = position.x;
        to->position[1] = position.y;
        to->position[2] = position.z;
        to->position[0] = unit->points[from->part].x + position.x;
        to->position[1] = unit->points[from->part].y + position.y;
        to->position[2] = unit->points[from->part].z + position.z;
    } else {
        from->offset[3] = 1.0F;
        matrix_current_transform_point(&position.x, from->offset);
        floats3_copy(to->position, &position.x);
    }
    matrix_pop(1);
    to->theta = UNIT_SPOT_THETA;
    to->phi = UNIT_SPOT_PHI;
}

// copy active lights to the frame pool. if the copies would fill or exceed the
// pool, clear node lighting and return 0
int node_lights_keep(ModelNode *node)
{
    int used = 0;
    for (int i = 0; i < NODE_LIGHTS; i++) {
        if (node_lights_used[i] == 1) {
            used++;
        }
    }
    if (node_lights_kept_frame != system_state.frame_count) {
        node_lights_kept_count = 0;
        unread_8b50b0 = 0;
        node_lights_kept_frame = system_state.frame_count;
    }
    if (node_lights_kept_count + used < NODE_LIGHTS_KEPT) {
        NodeLight *first = &node_lights_kept[node_lights_kept_count];
        for (int i = 0; i < NODE_LIGHTS; i++) {
            if (node_lights_used[i] == 1) {
                *node_light_take() = node_lights[i];
            }
        }
        node->lighting.count = used;
        node->lighting.lights = first;
        return 1;
    }
    node->lighting.count = 0;
    node->lighting.lights = 0;
    return 0;
}

// replace the light with its active blend, if any, at path and index
LightSource *light_fade_source(LightSource *light, const int *path, int index)
{
    for (unsigned int i = 0; i < LIGHT_FADES; i++) {
        // @bug logic: a fade is matched by its path and index, not by its
        // light. its blend stands in for the light at that place in every
        // group
        if (light_fades[i].sibling_index != -1 &&
            light_path_matches(light_fades[i].path, path) &&
            index == light_fades[i].index) {
            return &light_fades[i].blend;
        }
    }
    return light;
}

// visit enabled lights and their children in order, substituting active fades.
// path records the indices from the group's root list. file and unread are
// unused
void light_list_add(GroupLight *list, const Vector *point, LightingFile *file,
                    const int *path, int ignore_distance, int *count,
                    int unread, float scale)
{
    if (!list) {
        return;
    }
    int index = 0;
    while (list->kind != LIGHT_END) {
        if (!list->on) {
            list++;
            index++;
            continue;
        }
        LightSource *light = light_fade_source(list, path, index);
        switch (light->kind) {
        case LIGHT_POINT:
            light_point_add(point, light, ignore_distance, count, scale);
            break;
        case LIGHT_CONE:
            light_cone_add(point, light, ignore_distance, count, scale);
            break;
        case LIGHT_ATTENUATED_POINT:
            light_attenuated_add(point, light, ignore_distance, count, scale);
            break;
        case LIGHT_AIMED_POINT:
            light_aimed_add(point, light, ignore_distance, count, scale);
            break;
        case LIGHT_FADED_CONE:
            light_cone_faded_add(point, light, ignore_distance, count, scale);
            break;
        case LIGHT_PULSING_POINT:
            light_pulsing_add(point, light, ignore_distance, count, scale);
            break;
        case LIGHT_FLICKERING_CONE:
            light_cone_flickering_add(point, light, ignore_distance, count,
                                      scale);
            break;
        case LIGHT_BOX:
            lighting_box_add(point, light);
            break;
        case LIGHT_BOX_OPEN:
            lighting_box_open_add(point, light);
            break;
        }
        int child_path[LIGHT_PATH_LENGTH];
        int *to = child_path;
        const int *from = path;
        while (*from != LIGHT_PATH_END) {
            *to++ = *from++;
        }
        *to++ = index;
        *to = LIGHT_PATH_END;
        light_list_add(list->children, point, file, child_path, ignore_distance,
                       count, unread, scale);
        list++;
        index++;
    }
}

void stage_node_light(Stage *stage, ModelNode *node)
{
    Model *model = stage->model;
    int count = 0;
    if (steps_left().count) {
        return;
    }
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    int mesh_index;
    if (!model_file_info(model->file)->light_each_mesh) {
        mesh_index = 0;
    } else {
        mesh_index = node->mesh_index;
    }
    Mesh *mesh = model_file_mesh(model->file, mesh_index);
    Vector point;
    floats3_copy(&point.x, &mesh->sphere.x);
    // @hack redundant: a w of 1 that the transform writes over
    point.w = 1.0F;
    if (!node->matrix) {
        return;
    }
    point_transform(&point.x, &point.x, node->matrix);
    point.w = mesh->sphere.w;
    memset(node_lights_used, 0, sizeof(node_lights_used));
    memset(node_lights, 0, sizeof(node_lights));
    int effect_light;
    if (effect_light_find(&point, &effect_light, 1) == 1) {
        node_light_from_effect_light(effect_light);
    }
    if (effect_light_find(&point, &effect_light, 0) == 1) {
        node_light_from_effect_light(effect_light);
    }
    if (mesh_is_lit(model->file, mesh_index)) {
        Vector directions[LIGHTING_SET_LIGHTS];
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            float turn = angle_radians(lighting.current.lights[i].turn -
                                       ANGLE_HALF_TURN);
            float tilt = angle_radians(lighting.current.lights[i].tilt);
            float c = cos(tilt);
            directions[i].x = sin(turn) * c;
            directions[i].y = -sin(tilt);
            directions[i].z = cos(turn) * c;
            lit_directions[i] = &directions[i];
            lit_colors[i] = lighting.current.lights[i].color;
        }
        lit_ambient = lighting.current.ambient;
        LightGroup *group = file->groups;
        if (group) {
            for (; group->lights; group++) {
                if (turned_bounds_contain(&group->bounds, &point.x)) {
                    int path = LIGHT_PATH_END;
                    light_list_add(group->lights, &point, file, &path, 1,
                                   &count, 2, 1.0F);
                    break;
                }
            }
        }
        // slot 0 carries ambient colour even when its light is off
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
            if (lighting.current.lights[i].on) {
                node_lights[i].kind = NODE_LIGHT_DIRECTIONAL;
                Vector direction;
                floats3_copy(&direction.x, &lit_directions[i]->x);
                direction_transform(&direction.x, &direction.x,
                                    &map_frames[map_frame_current].to_world);
                float turn;
                float tilt;
                vector_turn_and_tilt(&x_axis, &direction, &tilt, &turn);
                node_lights[i].tilt = angle_from_radians(tilt);
                // @bug logic: as in unit_node_light, turn is a quarter turn
                // past what game_light_set reads
                node_lights[i].turn = angle_from_radians(turn);
                node_lights[i].attenuation.constant = 1.0F;
                floats3_copy(node_lights[i].color, lit_colors[i]);
                node_lights_used[i] = 1;
            } else if (i != 0) {
                node_lights[i].kind = NODE_LIGHT_OFF;
                node_lights_used[i] = 0;
            } else {
                node_lights[0].kind = NODE_LIGHT_OFF;
                node_lights_used[0] = 1;
            }
        }
        floats3_copy(node_lights[0].ambient, lit_ambient);
    } else {
        node_lights[0].kind = NODE_LIGHT_OFF;
        node_lights_used[0] = 1;
        node_lights[0].ambient[0] = 1.0F;
        node_lights[0].ambient[1] = 1.0F;
        node_lights[0].ambient[2] = 1.0F;
    }
    // apply unit rules to the remaining point slots. when space runs out,
    // favour nearer units
    //
    // @hack redundant: call mesh_is_lit again instead of reusing the first
    // result
    if (mesh_is_lit(model->file, mesh_index)) {
        // @hack redundant: only NODE_LIGHT_POINTS entries are used
        int picks[NODE_LIGHTS];
        unsigned int n;
        float distances[UNITS];
        if (light_unit_count <= (unsigned int)(NODE_LIGHT_POINTS - count)) {
            n = 0;
            for (unsigned int i = 0; i < light_unit_count; i++) {
                if (unit_light_rule_allows(light_units[i], stage->id,
                                           node->mesh_index)) {
                    picks[n] = light_units[i];
                    n++;
                }
            }
        } else {
            unsigned int nearest_count = 0;
#ifdef NGB_ARM64
            // what the xbox stack holds past the distances added is unknown.
            // choose no unit by it
            for (int i = 0; i < UNITS; i++) {
                distances[i] = LIGHT_UNIT_TAKEN;
            }
#endif
            float *distance = distances;
            for (short *id = light_units; *id >= 0; id++) {
                Unit *unit = &units[*id];
                float reach_squared = unit->light.range * unit->light.range;
                float apart_squared;
                if (unit_light_rule_allows(*id, stage->id, node->mesh_index)) {
                    if (unit->family == UNIT_CHARACTER) {
                        apart_squared = vector_distance_squared_inline(
                            &point, &unit->points[unit->light.part]);
                    } else {
                        apart_squared = vector_distance_squared_inline(
                            &point, &unit->positions[0]);
                    }
                } else {
                    apart_squared = LIGHT_UNIT_FAR;
                }
                // @bug logic: distances skip out-of-range units but light_units
                // keeps them. after the first skip the search can choose an
                // out-of-range or forbidden unit using a later unit's distance
                if (reach_squared > apart_squared) {
                    *distance = apart_squared;
                    distance++;
                }
            }
            while (nearest_count < (unsigned int)(NODE_LIGHT_POINTS - count)) {
                int best = -1;
                float nearest = LIGHT_UNIT_FAR;
                int j = 0;
                float *d = distances;
                for (short *id = light_units; *id >= 0; j++, d++, id++) {
                    // @bug uninitialized: past the distances added, *d is
                    // whatever the entry held
                    if (nearest > *d) {
                        nearest = *d;
                        best = j;
                    }
                }
                if (best == -1) {
                    break;
                }
                picks[nearest_count] = light_units[best];
                distances[best] = LIGHT_UNIT_TAKEN;
                nearest_count++;
            }
            n = nearest_count;
        }
        for (unsigned int i = 0; i < n; i++) {
            node_light_from_unit(NODE_LIGHT_FIRST_POINT + count + i, picks[i]);
            node_lights_used[NODE_LIGHT_FIRST_POINT + count + i] = 1;
        }
    }
    node_lights_keep(node);
}

void model_node_light(Model *model, ModelNode *node)
{
    int count = 0;
    if (steps_left().count) {
        return;
    }
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    int mesh_index;
    if (!model_file_info(model->file)->light_each_mesh) {
        mesh_index = 0;
    } else {
        mesh_index = node->mesh_index;
    }
    Mesh *mesh = model_file_mesh(model->file, mesh_index);
    Vector point;
    floats3_copy(&point.x, &mesh->sphere.x);
    // @hack redundant: a w of 1 that the transform writes over
    point.w = 1.0F;
    point_transform_inline(&point.x, &point.x, node->matrix);
    point.w = mesh->sphere.w;
    memset(node_lights_used, 0, sizeof(node_lights_used));
    memset(node_lights, 0, sizeof(node_lights));
    int effect_light;
    if (effect_light_find(&point, &effect_light, 1) == 1) {
        node_light_from_effect_light(effect_light);
    }
    if (effect_light_find(&point, &effect_light, 0) == 1) {
        node_light_from_effect_light(effect_light);
    }
    if (mesh_is_lit(model->file, mesh_index)) {
        Vector directions[LIGHTING_SET_LIGHTS];
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            float turn = angle_radians(lighting.current.lights[i].turn -
                                       ANGLE_HALF_TURN);
            float tilt = angle_radians(lighting.current.lights[i].tilt);
            float c = cos(tilt);
            directions[i].x = sin(turn) * c;
            directions[i].y = -sin(tilt);
            directions[i].z = cos(turn) * c;
            lit_directions[i] = &directions[i];
            lit_colors[i] = lighting.current.lights[i].color;
        }
        lit_ambient = lighting.current.ambient;
        LightGroup *group = file->groups;
        if (group) {
            for (; group->lights; group++) {
                if (turned_bounds_contain(&group->bounds, &point.x)) {
                    int path = LIGHT_PATH_END;
                    light_list_add(group->lights, &point, file, &path, 1,
                                   &count, 2, 1.0F);
                    break;
                }
            }
        }
        // slot 0 carries ambient colour even when its light is off
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
            if (lighting.current.lights[i].on) {
                node_lights[i].kind = NODE_LIGHT_DIRECTIONAL;
                Vector direction;
                floats3_copy(&direction.x, &lit_directions[i]->x);
                direction_transform(&direction.x, &direction.x,
                                    &map_frames[map_frame_current].to_world);
                float turn;
                float tilt;
                vector_turn_and_tilt(&x_axis, &direction, &tilt, &turn);
                node_lights[i].tilt = angle_from_radians(tilt);
                // @bug logic: as in unit_node_light, turn is a quarter turn
                // past what game_light_set reads
                node_lights[i].turn = angle_from_radians(turn);
                node_lights[i].attenuation.constant = 1.0F;
                floats3_copy(node_lights[i].color, lit_colors[i]);
                node_lights_used[i] = 1;
            } else if (i != 0) {
                node_lights[i].kind = NODE_LIGHT_OFF;
                node_lights_used[i] = 0;
            } else {
                node_lights[0].kind = NODE_LIGHT_OFF;
                node_lights_used[0] = 1;
            }
        }
        floats3_copy(node_lights[0].ambient, lit_ambient);
    } else {
        node_lights[0].kind = NODE_LIGHT_OFF;
        node_lights_used[0] = 1;
        node_lights[0].ambient[0] = 1.0F;
        node_lights[0].ambient[1] = 1.0F;
        node_lights[0].ambient[2] = 1.0F;
    }
    // units that give light take the remaining point node lights. if there are
    // enough lights for all of them, each takes one, else the nearest do
    //
    // @hack redundant: mesh_is_lit is asked again instead of reusing its
    // first answer
    if (mesh_is_lit(model->file, mesh_index)) {
        // @hack redundant: only NODE_LIGHT_POINTS entries are used
        int picks[NODE_LIGHTS];
        unsigned int n;
        float distances[UNITS];
        if (light_unit_count <= (unsigned int)(NODE_LIGHT_POINTS - count)) {
            for (unsigned int i = 0; i < light_unit_count; i++) {
                picks[i] = light_units[i];
            }
            n = light_unit_count;
        } else {
            unsigned int nearest_count = 0;
#ifdef NGB_ARM64
            // what the xbox stack holds past the distances added is unknown.
            // choose no unit by it
            for (int i = 0; i < UNITS; i++) {
                distances[i] = LIGHT_UNIT_TAKEN;
            }
#endif
            float *distance = distances;
            for (short *id = light_units; *id >= 0; id++) {
                Unit *unit = &units[*id];
                float reach_squared = unit->light.range * unit->light.range;
                float apart_squared;
                if (unit->family == UNIT_CHARACTER) {
                    apart_squared = vector_distance_squared_inline(
                        &point, &unit->points[unit->light.part]);
                } else {
                    apart_squared = vector_distance_squared_inline(
                        &point, &unit->positions[0]);
                }
                // @bug logic: distances skip out-of-range units but light_units
                // keeps them. after the first skip the search can choose an
                // out-of-range unit using a later unit's distance
                if (reach_squared > apart_squared) {
                    *distance = apart_squared;
                    distance++;
                }
            }
            while (nearest_count < (unsigned int)(NODE_LIGHT_POINTS - count)) {
                int best = -1;
                float nearest = LIGHT_UNIT_FAR;
                int j = 0;
                float *d = distances;
                for (short *id = light_units; *id >= 0; j++, d++, id++) {
                    // @bug uninitialized: past the distances added, *d is
                    // whatever the entry held
                    if (nearest > *d) {
                        nearest = *d;
                        best = j;
                    }
                }
                if (best == -1) {
                    break;
                }
                picks[nearest_count] = light_units[best];
                distances[best] = LIGHT_UNIT_TAKEN;
                nearest_count++;
            }
            n = nearest_count;
        }
        for (unsigned int i = 0; i < n; i++) {
            node_light_from_unit(NODE_LIGHT_FIRST_POINT + count + i, picks[i]);
            node_lights_used[NODE_LIGHT_FIRST_POINT + count + i] = 1;
        }
    }
    node_lights_keep(node);
}

void model_node_light_at_mesh(Model *model, ModelNode *node)
{
    int count = 0;
    if (steps_left().count) {
        return;
    }
    LightingFile *file = lighting_file();
    if (!file) {
        return;
    }
    int mesh_index = node->mesh_index;
    Mesh *mesh = model_file_mesh(model->file, mesh_index);
    Vector point;
    floats3_copy(&point.x, &mesh->sphere.x);
    // @hack redundant: a w of 1 that the transform writes over
    point.w = 1.0F;
    point_transform_inline(&point.x, &point.x, node->matrix);
    point.w = mesh->sphere.w;
    memset(node_lights_used, 0, sizeof(node_lights_used));
    memset(node_lights, 0, sizeof(node_lights));
    int effect_light;
    if (effect_light_find(&point, &effect_light, 1) == 1) {
        node_light_from_effect_light(effect_light);
    }
    if (effect_light_find(&point, &effect_light, 0) == 1) {
        node_light_from_effect_light(effect_light);
    }
    Vector work[1 + LIGHTING_SET_LIGHTS];
    if (mesh_is_lit(model->file, mesh_index)) {
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            float turn = angle_radians(lighting.current.lights[i].turn -
                                       ANGLE_HALF_TURN);
            float tilt = angle_radians(lighting.current.lights[i].tilt);
            float c = cos(tilt);
            work[i + 1].x = sin(turn) * c;
            work[i + 1].y = -sin(tilt);
            work[i + 1].z = cos(turn) * c;
            lit_directions[i] = &work[i + 1];
            lit_colors[i] = lighting.current.lights[i].color;
        }
        lit_ambient = lighting.current.ambient;
        LightGroup *group = file->groups;
        if (group) {
            for (; group->lights; group++) {
                if (turned_bounds_contain(&group->bounds, &point.x)) {
                    int path = LIGHT_PATH_END;
                    light_list_add(group->lights, &point, file, &path, 1,
                                   &count, 2, 1.0F);
                    break;
                }
            }
        }
        // slot 0 carries ambient colour even when its light is off
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
            if (lighting.current.lights[i].on) {
                node_lights[i].kind = NODE_LIGHT_DIRECTIONAL;
                floats3_copy(&work[0].x, &lit_directions[i]->x);
                float turn;
                float tilt;
                vector_turn_and_tilt(&x_axis, &work[0], &tilt, &turn);
                node_lights[i].tilt = angle_from_radians(tilt);
                // @bug logic: as in unit_node_light, turn is a quarter turn
                // past what game_light_set reads
                node_lights[i].turn = angle_from_radians(turn);
                node_lights[i].attenuation.constant = 1.0F;
                floats3_copy(node_lights[i].color, lit_colors[i]);
                node_lights_used[i] = 1;
            } else if (i != 0) {
                node_lights[i].kind = NODE_LIGHT_OFF;
                node_lights_used[i] = 0;
            } else {
                node_lights[0].kind = NODE_LIGHT_OFF;
                node_lights_used[0] = 1;
            }
        }
        floats3_copy(node_lights[0].ambient, lit_ambient);
    } else {
        node_lights[0].kind = NODE_LIGHT_OFF;
        node_lights_used[0] = 1;
        node_lights[0].ambient[0] = 1.0F;
        node_lights[0].ambient[1] = 1.0F;
        node_lights[0].ambient[2] = 1.0F;
    }
    // use the free point slots for emitting units. pick the nearest when slots
    // run short
    //
    // @hack redundant: only NODE_LIGHT_POINTS entries are used
    int picks[NODE_LIGHTS];
    unsigned int n;
    float distances[UNITS];
    if (light_unit_count <= (unsigned int)(NODE_LIGHT_POINTS - count)) {
        for (unsigned int i = 0; i < light_unit_count; i++) {
            picks[i] = light_units[i];
        }
        n = light_unit_count;
    } else {
        unsigned int nearest_count = 0;
#ifdef NGB_ARM64
        // what the xbox stack holds past the distances added is unknown.
        // choose no unit by it
        for (int i = 0; i < UNITS; i++) {
            distances[i] = LIGHT_UNIT_TAKEN;
        }
#endif
        float *distance = distances;
        for (short *id = light_units; *id >= 0; id++) {
            Unit *unit = &units[*id];
            float reach_squared = unit->light.range * unit->light.range;
            float apart_squared;
            if (unit->family == UNIT_CHARACTER) {
                vector_subtract(&work[0], &point,
                                &unit->points[unit->light.part]);
                apart_squared = vector_dot_inline(&work[0], &work[0]);
            } else {
                apart_squared =
                    vector_distance_squared_inline(&point, &unit->positions[0]);
            }
            // @bug logic: distances skip out-of-range units but light_units
            // keeps them. after the first skip the search can choose an
            // out-of-range unit using a later unit's distance
            if (reach_squared > apart_squared) {
                *distance = apart_squared;
                distance++;
            }
        }
        while (nearest_count < (unsigned int)(NODE_LIGHT_POINTS - count)) {
            int best = -1;
            float nearest = LIGHT_UNIT_FAR;
            int j = 0;
            float *d = distances;
            for (short *id = light_units; *id >= 0; j++, d++, id++) {
                // @bug uninitialized: past the distances added, *d is
                // whatever the entry held
                if (nearest > *d) {
                    nearest = *d;
                    best = j;
                }
            }
            if (best == -1) {
                break;
            }
            picks[nearest_count] = light_units[best];
            distances[best] = LIGHT_UNIT_TAKEN;
            nearest_count++;
        }
        n = nearest_count;
    }
    for (unsigned int i = 0; i < n; i++) {
        node_light_from_unit(NODE_LIGHT_FIRST_POINT + count + i, picks[i]);
        node_lights_used[NODE_LIGHT_FIRST_POINT + count + i] = 1;
    }
    node_lights_keep(node);
}

void light_fades_start(int group, const int *path, int other, int steps)
{
    LightingFile *file = lighting_file();
    if (file && file->groups) {
        light_fade_start(file->groups, group, path, other, steps);
        if (file->unit_groups) {
            light_fade_start(file->unit_groups, group, path, other, steps);
        }
    }
}

// light_fades_start for one array of groups
void light_fade_start(LightGroup *groups, int group, const int *path, int other,
                      int steps)
{
    GroupLight *lights = groups[group].lights;
    GroupLight *light = &lights[path[0]];
    GroupLight *sibling;
    const int *at = path + 1;
    if (*at == LIGHT_PATH_END) {
        sibling = &lights[other];
    } else {
        while (at[1] != LIGHT_PATH_END) {
            light = &light->children[*at++];
        }
        sibling = &light->children[other];
        light = &light->children[*at];
    }
    if (light->kind != sibling->kind || !light->on || sibling->on == 1) {
        return;
    }
    for (unsigned int i = 0; i < LIGHT_FADES; i++) {
        int found = 0;
        if (light_fades[i].sibling_index != -1) {
            const int *wanted = path;
            const signed char *key = light_fades[i].path;
            while (wanted[1] != LIGHT_PATH_END) {
                if (*wanted++ != *key++) {
                    goto next;
                }
            }
            if ((light_fades[i].index == *wanted ||
                 light_fades[i].sibling_index == *wanted) &&
                light_fades[i].light == light) {
                found = 1;
            }
            // @bug logic: both tests look for the same source light. a second
            // light can still fade into the same sibling
            if ((light_fades[i].index == other ||
                 light_fades[i].sibling_index == other) &&
                light_fades[i].light == light) {
                found = 1;
            }
        }
        if (found == 1) {
            return;
        }
    next:;
    }
    // @hack spelling: the give-up test sits inside the loop but could follow it
    LightFade *fade;
    for (unsigned int i = 0; i < LIGHT_FADES; i++) {
        if (light_fades[i].sibling_index == -1) {
            fade = &light_fades[i];
            break;
        }
        if (i == LIGHT_FADES - 1) {
            return;
        }
    }
    const int *source = path;
    fade->sibling_index = (short)other;
    fade->steps = fade->left = (short)steps;
    signed char *key = fade->path;
    while (source[1] != LIGHT_PATH_END) {
        *key++ = (signed char)*source++;
    }
    *key = LIGHT_PATH_END;
    fade->index = (short)*source;
    fade->light = light;
    fade->sibling = sibling;
    light_fade_apply(fade);
}
