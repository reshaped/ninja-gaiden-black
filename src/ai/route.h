// each group navigates a graph of areas in map coordinates. the current
// MapFrame converts these to world coordinates
#ifndef AI_ROUTE_H
#define AI_ROUTE_H

#include "math/matrix.h"
#include "math/vector.h"

struct Group;

#define ROUTE_NONE 0xff // no area or waypoint
#define ROUTE_EDGES 15 // maximum edges per route
// minimum clearance around the player in world units
#define ROUTE_PLAYER_CLEARANCE 2.0F

// scale the unit cube [0, 1] on each axis, rotate about z, x and y in order,
// then translate to position. zero x scale ends the list
struct RouteArea {
    float position[3];
    float scale[3];
    float angles[3]; // in degrees
    char pad_24[0xc];
    // map to local coordinates. _44 stays zero until the first point test
    // builds the inverse
    Matrix inverse;
};

// from == ROUTE_NONE ends the edge list
struct RouteEdge {
    unsigned char from;
    unsigned char to;
    unsigned char both_ways; // nonzero for a bidirectional edge
    unsigned char waypoint; // intermediate point or ROUTE_NONE
};

struct RouteGraph {
    RouteArea *areas;
    Vector *waypoints;
    RouteEdge *edges;
    int unk_c[2]; // relocated on load but otherwise unused
};

// start and end are world coordinates
struct RouteQuery {
    Group *group;
    const float *start;
    const float *end;
};

// routes minimize edge count. both endpoints must lie inside areas. the group
// needs area, waypoint and edge lists even for a path within one area

// break ties by total distance through the waypoints. return 1 and write the
// first waypoint (or ROUTE_NONE) and total distance. both outputs are optional.
// return 0 without writing if no route exists
int group_route_measure(RouteQuery *query, unsigned char *waypoint,
                        float *distance);
// return 1 and write three floats for the next waypoint. if there is none,
// steer around the player when the direct path passes within
// ROUTE_PLAYER_CLEARANCE. stay on the same side of the player as that path. the
// player never avoids itself
//
// return 0 without changing the output point for a straight path or a missing
// group. distance, if requested, gets the route length or the straight-line
// distance for a detour. otherwise it stays unchanged
//
// pass a null point output to test for a route without checking for a detour
int group_route_toward(float *to, int id, float *distance, const float *from,
                       const float *goal);
// break ties by search order. return 1 for a waypoint and write its three
// coordinates if requested. return 0 if there's no waypoint
int group_route_step(int id, float *to, const float *from, const float *goal);
// first area in the group's graph containing the world point, or ROUTE_NONE
unsigned char group_area_at(int id, const float *point);

#endif
