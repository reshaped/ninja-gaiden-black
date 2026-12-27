#include <math.h>
#include "game/play.h"
#include "lighting/light_group.h"
#include "lighting/light_kinds.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/float_cast.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"

// fraction of the light's range with full weight
#define POINT_LIGHT_WEIGHT_START 0.7F

// the square of each point node light's distance from the node
float point_light_distances_squared[NODE_LIGHT_POINTS];

// only the first NODE_LIGHT_POINTS are ever written
#define POINT_LIGHT_DIRECTIONS 4

// the unit vector from each point light to its node. nothing reads it
Vector point_light_directions[POINT_LIGHT_DIRECTIONS];

void point_clip_code(const float *point, unsigned int *code)
{
    Vector taken;
    unsigned int faces = 0;
    matrix_current_transform_point(&taken.x, point);
    if (taken.x > 1.0F) {
        faces |= CLIP_X_ABOVE;
    }
    if (taken.x < -1.0F) {
        faces |= CLIP_X_BELOW;
    }
    if (taken.y > 1.0F) {
        faces |= CLIP_Y_ABOVE;
    }
    if (taken.y < -1.0F) {
        faces |= CLIP_Y_BELOW;
    }
    if (taken.z > 1.0F) {
        faces |= CLIP_Z_ABOVE;
    }
    if (taken.z < -1.0F) {
        faces |= CLIP_Z_BELOW;
    }
    *code = faces;
}

void point_outside_unit_cube(const float *point, int *outside)
{
    Vector taken;
    int result = 0;
    matrix_current_transform_point(&taken.x, point);
    if (taken.x > 1.0F || taken.x < -1.0F || taken.y > 1.0F ||
        taken.y < -1.0F || taken.z > 1.0F || taken.z < -1.0F) {
        result = 1;
    }
    *outside = result;
}

void matrix_rotate_degrees_copy(Matrix *to, const float *angles)
{
    matrix_rotate_x_radians((angles[0] * TURN_RADIANS) * (1.0F / TURN_DEGREES));
    matrix_rotate_y_radians((angles[1] * TURN_RADIANS) * (1.0F / TURN_DEGREES));
    matrix_rotate_z_radians((angles[2] * TURN_RADIANS) * (1.0F / TURN_DEGREES));
    matrix_current_get(to);
}

// return whether a light at position with that reach meets a node centred at
// point with that radius. *distance_squared takes the square of the distance
// between the two points
int point_within_reach(const Vector *position, const Vector *point, float reach,
                       float radius, float *distance_squared)
{
    int result = 1;
    float squared = vector_distance_squared_inline(position, point);
    float outer = reach + radius;
    if (squared >= radius * radius && squared >= outer * outer) {
        result = 0;
    }
    *distance_squared = squared;
    return result;
}

static inline void point_light_weight_set(int index, float distance,
                                          float reach)
{
    point_light_weights[index] = distance / reach;
    if (point_light_weights[index] > 1.0F) {
        point_light_weights[index] = 1.0F;
    }
    point_light_weights[index] =
        point_light_weights[index] < POINT_LIGHT_WEIGHT_START
            ? 1.0F
            : (1.0F - point_light_weights[index]) *
                  (1.0F / (1.0F - POINT_LIGHT_WEIGHT_START));
}

static inline void point_light_direction_set(int index, const Vector *point,
                                             const Vector *position)
{
    point_light_directions[index].x = point->x - position->x;
    point_light_directions[index].y = point->y - position->y;
    point_light_directions[index].z = point->z - position->z;
    vector_normalize(&point_light_directions[index],
                     &point_light_directions[index]);
}

int light_point_add(const Vector *point, LightSource *source,
                    int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightPoint *light = source->point;
    if (light->color[0] == 0.0F && light->color[1] == 0.0F &&
        light->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, light->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (point_within_reach(&position, point, source->reach, point->w,
                           &distance_squared)) {
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind = NODE_LIGHT_POINT;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            light->color[0] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            light->color[1] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            light->color[2] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[0] = position.x;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[1] = position.y;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[2] = position.z;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation =
            light->attenuation;
        node_lights[NODE_LIGHT_FIRST_POINT + index].range = source->reach;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        point_light_weight_set(index, vector_distance_inline(&position, point),
                               source->reach);
        point_light_direction_set(index, point, &position);
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}

int light_attenuated_add(const Vector *point, LightSource *source,
                         int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightPoint *light = source->point;
    if (light->color[0] == 0.0F && light->color[1] == 0.0F &&
        light->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, light->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    Vector apart;
    vector_subtract(&apart, &position, point);
    float distance;
    if (!ignore_distance) {
        distance = vector_length(&apart);
    } else {
        distance = 0.0F;
    }
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (point_within_reach(&position, point, source->reach, point->w,
                           &distance_squared)) {
        // @bug logic: a node whose centre is past the reach still meets the
        // light by its radius. with ignore_distance 0 its level is then below
        // 0, and so is the node light's colour
        float level = 0.0F;
        if (source->reach != 0.0F) {
            level = (1.0F - distance / source->reach) /
                    ((light->attenuation.quadratic * distance +
                      light->attenuation.linear) *
                         distance +
                     light->attenuation.constant);
        }
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind = NODE_LIGHT_POINT;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            light->color[0] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            light->color[1] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            light->color[2] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[0] = position.x;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[1] = position.y;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[2] = position.z;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.constant = 1.0F;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.linear = 0.0F;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.quadratic =
            0.0F;
        node_lights[NODE_LIGHT_FIRST_POINT + index].range = source->reach;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        point_light_weight_set(index, vector_distance_inline(&position, point),
                               source->reach);
        point_light_direction_set(index, point, &position);
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}

int light_aimed_add(const Vector *point, LightSource *source,
                    int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightPoint *light = source->point;
    if (light->color[0] == 0.0F && light->color[1] == 0.0F &&
        light->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, light->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    Vector way;
    vector_subtract(&way, point, &position);
    float distance;
    if (!ignore_distance) {
        distance = vector_length(&way);
    } else {
        distance = 0.0F;
    }
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (point_within_reach(&position, point, source->reach, point->w,
                           &distance_squared)) {
        Vector x_axis = {1.0F, 0.0F, 0.0F, 0.0F};
        // @bug logic: a node whose centre is past the reach still meets the
        // light by its radius. with ignore_distance 0 its level is then below
        // 0, and so is the node light's colour
        float level = 0.0F;
        if (source->reach != 0.0F) {
            level = (1.0F - distance / source->reach) /
                    ((light->attenuation.quadratic * distance +
                      light->attenuation.linear) *
                         distance +
                     light->attenuation.constant);
        }
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind =
            NODE_LIGHT_DIRECTIONAL;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            light->color[0] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            light->color[1] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            light->color[2] * level * scale;
        float tilt;
        float turn;
        vector_turn_and_tilt(&x_axis, &way, &tilt, &turn);
        node_lights[NODE_LIGHT_FIRST_POINT + index].tilt =
            angle_from_radians_unwrapped(tilt) & (ANGLE_TURN - 1);
        // @bug logic: yaw conventions differ by 90 degrees. correcting by 180
        // leaves the light a quarter turn off
        node_lights[NODE_LIGHT_FIRST_POINT + index].turn =
            (angle_from_radians_unwrapped(turn) - ANGLE_HALF_TURN) &
            (ANGLE_TURN - 1);
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.constant = 1.0F;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        point_light_weight_set(index, vector_distance_inline(&position, point),
                               source->reach);
        // @hack redundant: way is computed again rather than just normalized
        point_light_direction_set(index, point, &position);
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}

int light_pulsing_add(const Vector *point, LightSource *source,
                      int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightPoint *light = source->point;
    if (light->color[0] == 0.0F && light->color[1] == 0.0F &&
        light->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, light->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    // @hack spelling: the flicker is tested after the transform, not before it
    if (light->flicker.blinks == 1 && light->flicker.off == 1) {
        return 0;
    }
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (point_within_reach(&position, point, source->reach, point->w,
                           &distance_squared)) {
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind = NODE_LIGHT_POINT;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            light->color[0] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            light->color[1] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            light->color[2] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[0] = position.x;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[1] = position.y;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[2] = position.z;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation =
            light->attenuation;
        if (!world_paused) {
            int phase = light->flicker.left * ANGLE_TURN / light->flicker.span;
            node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.constant +=
                (sin(angle_radians(phase)) + 1.0F) * light->flicker.depth *
                0.5F;
        }
        node_lights[NODE_LIGHT_FIRST_POINT + index].range = source->reach;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        point_light_weights[index] =
            vector_distance(&position, point) / source->reach;
        if (point_light_weights[index] > 1.0F) {
            point_light_weights[index] = 1.0F;
        }
        point_light_weights[index] =
            point_light_weights[index] < POINT_LIGHT_WEIGHT_START
                ? 1.0F
                : (1.0F - point_light_weights[index]) *
                      (1.0F / (1.0F - POINT_LIGHT_WEIGHT_START));
        point_light_direction_set(index, point, &position);
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}

int light_cone_add(const Vector *point, LightSource *source,
                   int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightCone *cone = source->cone;
    Vector end = {0.0F, 0.0F, -1.0F, 0.0F};
    if (cone->color[0] == 0.0F && cone->color[1] == 0.0F &&
        cone->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, cone->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    matrix_push_base();
    matrix_rotate_y(cone->turn);
    matrix_rotate_x(-cone->tilt);
    matrix_current_transform_direction_in_place(&end.x);
    matrix_pop(1);
    vector_scale(&end, &end, source->reach);
    vector_add(&end, &position, &end);
    Vector nearest;
    float from_axis;
    if (!ignore_distance) {
        from_axis = vector_distance_to_line(&nearest, &position, &end, point);
    } else {
        from_axis = 0.0F;
    }
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (!point_within_reach(&position, point, source->reach, point->w,
                            &distance_squared)) {
        return 0;
    }
    // @bug uninitialized: ignore_distance leaves nearest unset. this test reads
    // stale stack data
    //
    // @bug logic: unsigned distance treats a point behind the light just like
    // its reflection in front
    if (vector_distance_inline(&nearest, &position) * tan(cone->theta) >
        from_axis) {
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind = NODE_LIGHT_SPOT;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            cone->color[0] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            cone->color[1] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            cone->color[2] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].tilt = cone->tilt;
        node_lights[NODE_LIGHT_FIRST_POINT + index].turn = cone->turn;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[0] = position.x;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[1] = position.y;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[2] = position.z;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation =
            cone->attenuation;
        node_lights[NODE_LIGHT_FIRST_POINT + index].range = source->reach;
        node_lights[NODE_LIGHT_FIRST_POINT + index].theta = cone->theta;
        node_lights[NODE_LIGHT_FIRST_POINT + index].phi = cone->phi;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}

int light_cone_faded_add(const Vector *point, LightSource *source,
                         int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightFadedCone *cone = source->faded_cone;
    Vector end = {0.0F, 0.0F, -1.0F, 0.0F};
    if (cone->color[0] == 0.0F && cone->color[1] == 0.0F &&
        cone->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, cone->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    matrix_push_base();
    matrix_rotate_y(cone->turn);
    matrix_rotate_x(-cone->tilt);
    matrix_current_transform_direction_in_place(&end.x);
    matrix_pop(1);
    vector_scale(&end, &end, source->reach);
    vector_add(&end, &position, &end);
    Vector nearest;
    float from_axis;
    if (!ignore_distance) {
        from_axis = vector_distance_to_line(&nearest, &position, &end, point);
    } else {
        from_axis = 0.0F;
    }
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (!point_within_reach(&position, point, source->reach, point->w,
                            &distance_squared)) {
        return 0;
    }
    // @bug uninitialized: ignore_distance leaves nearest unset. this test reads
    // stale stack data
    //
    // @bug logic: unsigned distance treats a point behind the light just like
    // its reflection in front
    if (vector_distance_inline(&nearest, &position) * tan(cone->theta) >
        from_axis) {
        // @bug logic: a node in the cone can be farther from its axis than
        // the reach. its level and its colour are then below 0
        float level = 0.0F;
        if (source->reach != 0.0F) {
            level = 1.0F - from_axis / source->reach;
        }
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind = NODE_LIGHT_SPOT;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            cone->color[0] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            cone->color[1] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            cone->color[2] * level * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].tilt = cone->tilt;
        node_lights[NODE_LIGHT_FIRST_POINT + index].turn = cone->turn;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[0] = position.x;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[1] = position.y;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[2] = position.z;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.constant = 1.0F;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.linear = 0.0F;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.quadratic =
            0.0F;
        node_lights[NODE_LIGHT_FIRST_POINT + index].range = source->reach;
        node_lights[NODE_LIGHT_FIRST_POINT + index].theta = cone->theta;
        node_lights[NODE_LIGHT_FIRST_POINT + index].phi = cone->phi;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}

int light_cone_flickering_add(const Vector *point, LightSource *source,
                              int ignore_distance, int *count, float scale)
{
    int index = *count;
    int empty = 1;
    LightFlickeringCone *cone = source->flickering_cone;
    Vector end = {0.0F, 0.0F, -1.0F, 0.0F};
    if (cone->color[0] == 0.0F && cone->color[1] == 0.0F &&
        cone->color[2] == 0.0F) {
        return 0;
    }
    Vector position;
    floats3_copy(&position.x, cone->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    // @hack spelling: the flicker is tested after the transform, not before it
    if (cone->flicker.blinks == 1 && cone->flicker.off == 1) {
        return 0;
    }
    matrix_push_base();
    matrix_rotate_y(cone->turn);
    matrix_rotate_x(-cone->tilt);
    matrix_current_transform_direction_in_place(&end.x);
    matrix_pop(1);
    vector_scale(&end, &end, source->reach);
    vector_add(&end, &position, &end);
    Vector nearest;
    float from_axis;
    if (!ignore_distance) {
        from_axis = vector_distance_to_line(&nearest, &position, &end, point);
    } else {
        from_axis = 0.0F;
    }
    if (*count == NODE_LIGHT_POINTS) {
        int farthest = -1;
        float farthest_squared = 0.0F;
        float squared = vector_distance_squared(&position, point);
        for (int i = 0; i < NODE_LIGHT_POINTS; i++) {
            if (point_light_distances_squared[i] > squared &&
                point_light_distances_squared[i] > farthest_squared) {
                farthest = i;
                farthest_squared = point_light_distances_squared[i];
            }
        }
        if (farthest < 0) {
            return 0;
        }
        index = farthest;
        empty = 0;
    }
    float distance_squared;
    if (!point_within_reach(&position, point, source->reach, point->w,
                            &distance_squared)) {
        return 0;
    }
    // @bug uninitialized: ignore_distance leaves nearest unset. this test reads
    // stale stack data
    //
    // @bug logic: unsigned distance treats a point behind the light just like
    // its reflection in front
    //
    // @hack type: compute the tangent in double, then narrow to float
    if (vector_distance(&nearest, &position) *
            FLOAT_UNROUNDED(tan((double)cone->theta)) >
        from_axis) {
        point_light_distances_squared[index] = distance_squared;
        node_lights[NODE_LIGHT_FIRST_POINT + index].kind = NODE_LIGHT_SPOT;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[0] =
            cone->color[0] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[1] =
            cone->color[1] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].color[2] =
            cone->color[2] * scale;
        node_lights[NODE_LIGHT_FIRST_POINT + index].tilt = cone->tilt;
        node_lights[NODE_LIGHT_FIRST_POINT + index].turn = cone->turn;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[0] = position.x;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[1] = position.y;
        node_lights[NODE_LIGHT_FIRST_POINT + index].position[2] = position.z;
        node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation =
            cone->attenuation;
        if (!world_paused) {
            int phase = cone->flicker.left * ANGLE_TURN / cone->flicker.span;
            node_lights[NODE_LIGHT_FIRST_POINT + index].attenuation.constant +=
                (sin(angle_radians(phase)) + 1.0F) * cone->flicker.depth * 0.5F;
        }
        node_lights[NODE_LIGHT_FIRST_POINT + index].range = source->reach;
        node_lights[NODE_LIGHT_FIRST_POINT + index].theta = cone->theta;
        node_lights[NODE_LIGHT_FIRST_POINT + index].phi = cone->phi;
        node_lights_used[NODE_LIGHT_FIRST_POINT + index] = 1;
        if (empty) {
            (*count)++;
        }
        return 1;
    }
    return 0;
}
