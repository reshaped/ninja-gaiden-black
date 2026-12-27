#include "collision/filter.h"

struct MeshFilter {
    unsigned short id; // part or piece index
    unsigned short groups[16]; // mesh group indices
    unsigned char count;
    unsigned char pad_23;
};

struct UnitFilter {
    MeshFilter parts[8];
    unsigned char count;
    unsigned char unit;
};

struct RoomFilter {
    UnitFilter units[16];
    MeshFilter pieces[16];
    int room;
    unsigned char unit_count;
    unsigned char piece_count;
    unsigned char pad_1466[2];
};

// failed lookups clear the corresponding selection. skipping a lookup without
// an active room leaves the previous selection intact
unsigned short *mesh_filter_groups; // selected part or piece

int mesh_filters_on; // nothing sets it

UnitFilter *unit_filters; // units in the selected room
RoomFilter *room_filter;
MeshFilter *piece_filters; // pieces in the selected room

RoomFilter room_filters[8];
unsigned char room_filter_count;

UnitFilter *unit_filter;

unsigned char room_filter_select(int room)
{
    if (!mesh_filters_on) {
        return 1;
    }
    int i;
    RoomFilter *filter;
    for (i = 0; i < room_filter_count; i++) {
        filter = &room_filters[i];
        if (room == filter->room) {
            break;
        }
    }
    if (i < room_filter_count) {
        room_filter = filter;
        unit_filters = filter->units;
        piece_filters = filter->pieces;
        return 1;
    }
    room_filter = 0;
    unit_filters = 0;
    piece_filters = 0;
    return 0;
}

unsigned char unit_filter_select(unsigned char unit)
{
    if (!mesh_filters_on) {
        return 1;
    }
    if (!room_filter) {
        return 0;
    }
    int i;
    UnitFilter *filter;
    for (i = 0; i < room_filter->unit_count; i++) {
        filter = &unit_filters[i];
        if (unit == filter->unit) {
            break;
        }
    }
    if (i < room_filter->unit_count) {
        unit_filter = filter;
        return 1;
    }
    unit_filter = 0;
    return 0;
}

unsigned char unit_filter_select_part(unsigned short part)
{
    if (!mesh_filters_on) {
        return 1;
    }
    if (!unit_filters) {
        return 0;
    }
    // @bug logic: the first unit filter supplies the count even when searching
    // another unit's parts
    int i;
    MeshFilter *filter;
    for (i = 0; i < unit_filters->count; i++) {
        filter = &unit_filter->parts[i];
        if (part == filter->id) {
            break;
        }
    }
    if (i < unit_filters->count) {
        mesh_filter_groups = filter->groups;
        return 1;
    }
    mesh_filter_groups = 0;
    return 0;
}

unsigned char room_filter_select_piece(unsigned short piece)
{
    if (!mesh_filters_on) {
        return 1;
    }
    if (!room_filter) {
        return 0;
    }
    int i;
    MeshFilter *filter;
    for (i = 0; i < room_filter->piece_count; i++) {
        filter = &piece_filters[i];
        if (piece == filter->id) {
            break;
        }
    }
    if (i < room_filter->piece_count) {
        mesh_filter_groups = filter->groups;
        return 1;
    }
    mesh_filter_groups = 0;
    return 0;
}

bool mesh_filter_allows(unsigned short group)
{
    if (!mesh_filters_on) {
        return true;
    }
    if (!piece_filters) {
        return false;
    }
    // @bug logic: the first piece supplies the count even for other pieces and
    // unit parts
    int i;
    for (i = 0; i < piece_filters->count; i++) {
        if (group == mesh_filter_groups[i]) {
            break;
        }
    }
    if (i < piece_filters->count) {
        return true;
    }
    return false;
}
