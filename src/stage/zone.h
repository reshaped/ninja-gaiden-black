// a zone: boxes that a point goes into and out of. going in and going out each
// take a number of steps
#ifndef STAGE_ZONE_H
#define STAGE_ZONE_H

enum ZoneState {
    ZONE_ENTER, // the first step of going in
    ZONE_ENTERING,
    ZONE_LEAVE, // the first step of going out
    ZONE_LEAVING,
    ZONE_IN,
    ZONE_OUT,
    // before the first step, and while a scene or a chapter screen shows
    ZONE_OFF
};

// a box in the current map's space. size holds its lengths along its own axes,
// from the corner in corner
struct ZoneBox {
    float corner[3];
    float size[3];
    float turn[3]; // about each axis, in degrees: z first, then x, then y
};

struct BoxZone {
    int steps; // how long going in or out takes
    unsigned int count; // how many boxes there are
    ZoneBox *boxes;
    int timer; // the steps left of going in or out
    int state; // a ZoneState
};

// step zone for point, in the world, and return its new state. from ZONE_OFF it
// goes straight to ZONE_IN or ZONE_OUT. a point that turns back partway takes
// as many steps to go back as it had taken so far
int box_zone_step(const float *point, BoxZone *zone);

#endif
