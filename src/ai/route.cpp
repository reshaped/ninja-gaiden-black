#include "ai/group.h"
#include "ai/route.h"
#include "character/current.h"
#include "character/state.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/geometry.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "unit/unit.h"

struct Route {
    int count; // edge count. areas[count] is the current area
    float length; // route_search leaves it unset
    unsigned char areas[ROUTE_EDGES + 1];
    unsigned char waypoints[ROUTE_EDGES + 1]; // incoming waypoint per area
};

unsigned char route_area_at(Group *group, const float *point);
int route_waypoint(float *to, Group *group, unsigned char waypoint);
int route_search_measured(RouteEdge *edges, Route *route, unsigned char goal,
                          RouteQuery *query);
float route_length(Route *route, RouteQuery *query);
unsigned char route_first_waypoint(Group *group, unsigned char start,
                                   unsigned char goal);
int route_search(RouteEdge *edges, Route *route, unsigned char goal);

// exclude the current area when checking for a cycle
inline bool route_has_left(const Route *route, unsigned char area)
{
    for (int i = 0; i < route->count; i++) {
        if (route->areas[i] == area) {
            return true;
        }
    }
    return false;
}

// @hack link: the inline wrapper affects how the linker builds
// segment_point_distance
static inline float route_point_distance(Vector *nearest, const Vector *start,
                                         const Vector *end, const Vector *point)
{
    return segment_point_distance(nearest, start, end, point);
}

static inline RouteArea *route_graph_areas(Group *group)
{
    if (!group->state || !group->route_graph) {
        return 0;
    }
    return group->route_graph->areas;
}
static inline Vector *route_graph_waypoints(Group *group)
{
    if (!group->state || !group->route_graph) {
        return 0;
    }
    return group->route_graph->waypoints;
}
static inline RouteEdge *route_graph_edges(Group *group)
{
    if (!group->state || !group->route_graph) {
        return 0;
    }
    return group->route_graph->edges;
}

int group_route_toward(float *to, int id, float *distance, const float *from,
                       const float *goal)
{
    unsigned char waypoint = ROUTE_NONE;
    Group *group = group_for_id(id);
    if (!group) {
        return 0;
    }
    if (!group->state) {
        return 0;
    }
    RouteQuery query = {group, from, goal};
    int result = group_route_measure(&query, &waypoint, distance);
    if (!to) {
        return result;
    }
    if (result) {
        result = route_waypoint(to, group, waypoint);
        // @hack redundant: result already excludes ROUTE_NONE
        if (result && waypoint != ROUTE_NONE) {
            return result;
        }
    }
    if (current_index != 0 && character_at(0)) {
        const Vector *player = &units[0].positions[0];
        Vector nearest;
        if (route_point_distance(&nearest, (const Vector *)from,
                                 (const Vector *)goal,
                                 player) < ROUTE_PLAYER_CLEARANCE) {
            vector_subtract(&nearest, &nearest, player);
            vector_set_length(&nearest, &nearest, ROUTE_PLAYER_CLEARANCE);
            floats3_add(to, &player->x, &nearest.x);
            if (distance) {
                Vector apart;
                floats3_subtract(&apart.x, from, goal);
                *distance = vector_length(&apart);
            }
            result = 1;
        }
    }
    return result;
}

int group_route_step(int id, float *to, const float *from, const float *goal)
{
    Group *group = group_for_id(id);
    if (!group) {
        return 0;
    }
    // @hack redundant: the graph lookups also test state
    if (!group->state) {
        return 0;
    }
    unsigned char start = route_area_at(group, from);
    unsigned char end = route_area_at(group, goal);
    unsigned char waypoint = route_first_waypoint(group, start, end);
    return route_waypoint(to, group, waypoint);
}

unsigned char group_area_at(int id, const float *point)
{
    Group *group = group_for_id(id);
    if (!group) {
        return ROUTE_NONE;
    }
    // @hack redundant: route_area_at checks state too
    if (!group->state) {
        return ROUTE_NONE;
    }
    return route_area_at(group, point);
}

unsigned char route_area_at(Group *group, const float *point)
{
    unsigned char result = ROUTE_NONE;
    unsigned char index = 0;
    RouteArea *area = route_graph_areas(group);
    if (!area) {
        return ROUTE_NONE;
    }
    while (0.0F != area->scale[0]) {
        Matrix *from_world = &map_frames[map_frame_current].from_world;
        if (0.0F == area->inverse._44) {
            // @hack spelling: copy position and scale to vectors instead of
            // using the fields directly
            Vector position;
            Vector scale;
            __declspec(align(16)) Matrix placed;
            vector_set_xyz(&position, area->position[0], area->position[1],
                           area->position[2]);
            vector_set_xyz(&scale, area->scale[0], area->scale[1],
                           area->scale[2]);
            matrix_push_base();
            matrix_translate_inline(&position.x);
            matrix_rotate_y(angle_from_degrees(area->angles[1]));
            matrix_rotate_x(angle_from_degrees(area->angles[0]));
            matrix_rotate_z(angle_from_degrees(area->angles[2]));
            matrix_scale_by(&scale.x);
            matrix_copy_inline(&placed, &matrix_current);
            matrix_stack_pop();
            matrix_stack_push();
            matrix_load_inverse(&placed);
            matrix_copy_inline(&area->inverse, &matrix_current);
            matrix_stack_pop();
        }
        Vector local;
        matrix_transform_point(from_world, &local.x, point);
        matrix_transform_point(&area->inverse, &local.x, &local.x);
        if (local.x >= 0.0F && local.y >= 0.0F && local.z >= 0.0F &&
            local.x <= 1.0F && local.y <= 1.0F && local.z <= 1.0F) {
            result = index;
            break;
        }
        // @hack spelling: advance area instead of indexing the array
        area++;
        index++;
    }
    return result;
}

// write three world coordinates if requested. return 0 for ROUTE_NONE or a
// missing list. other indices must be valid
int route_waypoint(float *to, Group *group, unsigned char waypoint)
{
    if (waypoint == ROUTE_NONE) {
        return 0;
    }
    Vector *points = route_graph_waypoints(group);
    if (!points) {
        return 0;
    }
    // @hack spelling: advance points instead of using a separate pointer
    points += waypoint;
    if (to) {
        Vector point;
        point_set(&point, points->x, points->y, points->z);
        point_transform(&point.x, &point.x,
                        &map_frames[map_frame_current].to_world);
        floats3_copy(to, &point.x);
    }
    return 1;
}

int group_route_measure(RouteQuery *query, unsigned char *waypoint,
                        float *distance)
{
    if (!route_graph_waypoints(query->group)) {
        return 0;
    }
    RouteEdge *edges = route_graph_edges(query->group);
    if (!edges) {
        return 0;
    }
    unsigned char start = route_area_at(query->group, query->start);
    unsigned char goal = route_area_at(query->group, query->end);
    Route route;
    route.count = 0;
    route.length = 0.0F;
    route.areas[0] = start;
    route.waypoints[0] = ROUTE_NONE;
    int result = route_search_measured(edges, &route, goal, query);
    if (result) {
        if (distance) {
            *distance = route.length;
        }
        if (waypoint) {
            *waypoint = ROUTE_NONE;
            for (int i = 1; i <= route.count; i++) {
                if (route.waypoints[i] != ROUTE_NONE) {
                    *waypoint = route.waypoints[i];
                    break;
                }
            }
        }
    }
    return result;
}

// break ties in edge count by distance through the waypoints
int route_search_measured(RouteEdge *edges, Route *route, unsigned char goal,
                          RouteQuery *query)
{
    Route best;
    int found = 0;
    if (goal != ROUTE_NONE) {
        unsigned char at = route->areas[route->count];
        if (at != ROUTE_NONE) {
            if (goal == at) {
                route->length = route_length(route, query);
                return 1;
            }
            if (route->count < ROUTE_EDGES) {
                best.count = ROUTE_EDGES + 1;
                for (RouteEdge *edge = edges; edge->from != ROUTE_NONE;
                     edge++) {
                    unsigned char next;
                    // @hack redundant: reload the area already stored in at
                    if (route->areas[route->count] == edge->from) {
                        next = edge->to;
                    } else if (edge->both_ways &&
                               route->areas[route->count] == edge->to) {
                        next = edge->from;
                    } else {
                        continue;
                    }
                    if (next == ROUTE_NONE) {
                        continue;
                    }
                    if (route_has_left(route, next)) {
                        continue;
                    }
                    int count = route->count;
                    route->count++;
                    route->areas[route->count] = next;
                    route->waypoints[route->count] = edge->waypoint;
                    if (route_search_measured(edges, route, goal, query) &&
                        (best.count > route->count ||
                         (best.count == route->count &&
                          best.length > route->length))) {
                        best = *route;
                        found = 1;
                    }
                    route->count = count;
                }
                if (found) {
                    *route = best;
                }
                return found;
            }
        }
    }
    return 0;
}

float route_length(Route *route, RouteQuery *query)
{
    float length = 0.0F;
    Vector from;
    floats3_copy(&from.x, query->start);
    for (int i = 1; i <= route->count; i++) {
        Vector point;
        if (route_waypoint(&point.x, query->group, route->waypoints[i])) {
            length += vector_distance_inline(&point, &from);
            vector_copy3(&from, &point);
        }
    }
    return length + vector_distance_inline((const Vector *)query->end, &from);
}

// first waypoint on a route, or ROUTE_NONE
unsigned char route_first_waypoint(Group *group, unsigned char start,
                                   unsigned char goal)
{
    int result = ROUTE_NONE;
    if (!route_graph_waypoints(group)) {
        return result;
    }
    RouteEdge *edges = route_graph_edges(group);
    if (!edges) {
        return result;
    }
    Route route;
    route.count = 0;
    route.areas[0] = start;
    route.waypoints[0] = ROUTE_NONE;
    if (!route_search(edges, &route, goal)) {
        return result;
    }
    for (int i = 1; i <= route.count; i++) {
        if (route.waypoints[i] != ROUTE_NONE) {
            result = route.waypoints[i];
            break;
        }
    }
    return result;
}

// keep the first route with the fewest edges. return 0 if no path fits within
// ROUTE_EDGES
int route_search(RouteEdge *edges, Route *route, unsigned char goal)
{
    Route best;
    int found = 0;
    if (goal != ROUTE_NONE) {
        unsigned char at = route->areas[route->count];
        if (at != ROUTE_NONE) {
            if (goal == at) {
                return 1;
            }
            if (route->count < ROUTE_EDGES) {
                best.count = ROUTE_EDGES + 1;
                for (RouteEdge *edge = edges; edge->from != ROUTE_NONE;
                     edge++) {
                    unsigned char next;
                    // @hack redundant: reload the area already stored in at
                    if (route->areas[route->count] == edge->from) {
                        next = edge->to;
                    } else if (edge->both_ways &&
                               route->areas[route->count] == edge->to) {
                        next = edge->from;
                    } else {
                        continue;
                    }
                    if (next == ROUTE_NONE) {
                        continue;
                    }
                    if (route_has_left(route, next)) {
                        continue;
                    }
                    int count = route->count;
                    route->count++;
                    route->areas[route->count] = next;
                    route->waypoints[route->count] = edge->waypoint;
                    if (route_search(edges, route, goal) &&
                        best.count > route->count) {
                        best = *route;
                        found = 1;
                    }
                    route->count = count;
                }
                if (found) {
                    *route = best;
                }
                return found;
            }
        }
    }
    return 0;
}
