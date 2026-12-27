// scene and event requests identify units by item ID and Unit.number. ignore
// requests with no matching unit
#ifndef ITEM_REQUEST_H
#define ITEM_REQUEST_H
#include "math/vector.h"

// _IN_SPACE modes interpret the requested position and rotation relative to
// space_part on the specified unit. other modes use world coordinates
enum ItemPlaceMode {
    // stand there, and take it as the unit's origin
    ITEM_PLACE_ORIGIN,
    // the same, and take the space unit's turn as ItemState.origin_turn
    ITEM_PLACE_ORIGIN_IN_SPACE,
    ITEM_PLACE_STAND, // stand there
    ITEM_PLACE_STAND_IN_SPACE,
    // head there from the unit's origin at speed, turned to face that way. the
    // turn asked for has no effect
    ITEM_PLACE_TARGET,
    ITEM_PLACE_TARGET_IN_SPACE
};

struct ItemPlaceRequest {
    unsigned short item;
    unsigned char number;
    unsigned char mode; // an ItemPlaceMode
    // the space unit, and the part whose space is meant
    unsigned short space_kind;
    unsigned char space_family;
    unsigned char space_number;
    unsigned char space_part;
    char pad_9[7];
    Vector position;
    float speed; // distance per step
    float degrees[3]; // about x, y and z
};

struct ItemHangRequest {
    unsigned short item;
    unsigned char number;
    // attach at the current pose and ignore position and degrees when set
    unsigned char in_place;
    unsigned short carrier_kind;
    unsigned char carrier_family;
    unsigned char carrier_number;
    unsigned char unk_8; // nothing reads it
    char pad_9;
    unsigned short unk_a; // nothing reads it
    char pad_c[4];
    Vector position; // in the space of the carrier's first part
    float degrees[3];
};

// place an item unit, or aim it. nothing if the mode's space unit is missing
void item_request_place(struct ItemPlaceRequest *request);
// turn the item unit of item and number about its own axes: y by degrees[1],
// then x by degrees[0], then z by degrees[2]
void item_request_turn(unsigned short item, unsigned short number,
                       const float *degrees);
// update the carrier and the state's hang_position and hang_degrees. a later
// attachment from state still uses the previous hang_carrier and hang_part
void item_request_hang(struct ItemHangRequest *request);

#endif
