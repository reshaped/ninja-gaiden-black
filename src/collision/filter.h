// sphere_query_run_facing can restrict tests by room, unit, part, piece and
// mesh group. the game leaves filters off, so every selection succeeds
#ifndef COLLISION_FILTER_H
#define COLLISION_FILTER_H

// select the room first. then select either a piece or a unit followed by a
// part. zero means no matching filter
unsigned char room_filter_select(int room);
unsigned char unit_filter_select(unsigned char unit);
unsigned char unit_filter_select_part(unsigned short part);
unsigned char room_filter_select_piece(unsigned short piece);
// test a group index against the last selected part or piece
bool mesh_filter_allows(unsigned short group);

#endif
