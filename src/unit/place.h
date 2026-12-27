#ifndef UNIT_PLACE_H
#define UNIT_PLACE_H

struct Matrix;
struct Unit;

// unit_place_on and units_place_held skip placement during UNIT_PLACE_MOVING
#define UNIT_PLACE_MOVING 1 // a character's own step
#define UNIT_PLACE_MOTIONS 2 // motions_task
#define UNIT_PLACE_ITEMS 3 // item_units_task

// restart the unit in move. a null point preserves position and a null matrix
// preserves rotation. other characters forget this unit. CHAR_TAN_K reattaches
// to its tank
void unit_restart_at(unsigned short index, unsigned short move,
                     const float *point, const Matrix *matrix);
// restart the character without changing pad, enabled or the attachment. other
// characters forget it
void unit_restart_keeping_hang(unsigned short index);

// attach the character to a carrier part. matrix is relative to the part and
// defaults to the identity. carrier >= UNITS detaches the character but leaves
// Unit.carrier and carrier_part unchanged
void unit_hang_from(unsigned short index, unsigned short carrier,
                    unsigned char part, const Matrix *matrix);
// attach an object or item to the first carrier matching family, kind and
// number. use UNIT_WHOLE to attach to the carrier itself. position stays fixed.
// rotation changes unless it commutes with the part's rotation. items inherit
// the carrier's side
//
// return the carrier index even if owner_carries prevents attachment. return
// UNITS if no carrier matches, index names a character or both units are items
unsigned char unit_hang_in_place(unsigned char family, unsigned short kind,
                                 unsigned char number, unsigned char part,
                                 unsigned char index);
// write the attachment's rotation with normalized rows to *to and its position
// to three floats. return 1 on success or 0 without writing if the carrier is
// missing
int unit_hang_matrix(Unit *unit, Matrix *to, float *position);

// position the unit and its part points relative to a carrier part. UNIT_WHOLE
// uses the entire carrier and adds the unit's root_offset. a missing part uses
// the same transform without that offset
//
// indices at or above LINKED_PART address units linked to a character carrier.
// CHAR_HYU_R and CHAR_HYU_L copy the base unit's rotation
void unit_place_on(int mode, Unit *carrier, Unit *unit, unsigned char part,
                   Matrix *matrix);
// position carriers before their passengers. if a character is both attached
// and held, apply the hold last when it determines placement
void units_place_held(int mode);

// write position plus the current state offset to the three floats at to
void unit_offset_point(float *to, Unit *unit);
// return 0 without writing if position_mode differs from
// POSITION_APPLY_OFFSETS. otherwise rotate axes_offset + drop_offset into world
// space, write four floats and return 1. STATE_BEFORE checks the previous rule
// but uses current offsets
int unit_state_offset(float *to, Unit *unit, int previous);

// write four floats in room coordinates, falling back to the current map frame
// if the room is out of reach. a null output tests availability. return false
// without writing for a null unit, free slot or missing room
bool unit_room_point(Unit *unit, float *to);
// convert the unit's position back to world coordinates in place. the same
// failures as unit_room_point leave the position untouched
bool unit_position_to_world(Unit *unit);

#endif
