// Unit.record selects ItemInfo and ItemState. the carrier can differ from
// the owner. a script can change moves within a step
#ifndef ITEM_UNIT_H
#define ITEM_UNIT_H
#include "unit/unit.h"

struct ItemPlacement;
struct ItemState;
struct Matrix;

// a script can remove the item in the same step by requesting this move
#define ITEM_MOVE_GONE 0
// spawning a count_kind 1 or 3 item trims the oldest counted items to make
// room under this cap. other nonzero kinds count but can exceed it
#define ITEM_COUNTED_UNITS 20

// what item_unit_find matches
enum ItemUnitMatch {
    ITEM_MATCH_ANY,
    ITEM_MATCH_CARRIER, // a is the carrier
    ITEM_MATCH_CARRIER_MOVE, // a is the carrier, and b the unit's move
    ITEM_MATCH_NUMBER, // a is the Unit.number
    ITEM_MATCH_OWNER, // a is the owner
    ITEM_MATCH_OWNER_MOVE // a is the owner, and b the unit's move
};

// item_units_finish_all's mode
enum ItemFinishMode {
    ITEM_FINISH_UNKEPT,
    // re-equip the player first
    ITEM_FINISH_UNKEPT_AND_EQUIP,
    // spare items whose first owner was the player
    ITEM_FINISH_UNKEPT_BUT_PLAYERS
};

// only the first two modes request a move
enum ItemRequestMode {
    ITEM_REQUEST_MODE_GONE,
    ITEM_REQUEST_MODE_MOVE_2,
    ITEM_REQUEST_MODE_NONE
};

// run carriers before the items they carry, then place held characters
void item_units_task(void);
// reset the item states, hands, timers, pending inventory change and player
// drain fraction. the caller clears the units and ItemInfo records
void item_units_reset(void);

// spawn from a valid item entry. if either pool fills, replace the oldest
// counted item. return UNITS if no item can be replaced or the player would
// carry a second copy of their slot 0 item
unsigned char item_unit_make(struct ItemPlacement *placement);
#ifdef NGB_ARM64
// the record the xbox reads past units for UNIT_NONE. it is 0 until enough
// trails have run, and then too high for any record
unsigned char unit_none_record(void);
#endif
// stop effects and routines, break links and free the item
void item_unit_remove(struct Unit *unit);
// make the item current and run its removal effects before freeing it. ignore
// other unit families
void item_unit_finish(struct Unit *unit);
// apply pending moves and remove items in ITEM_MOVE_GONE
void item_units_take_requests(void);
// finish items unless ITEM_FILE_KEEPS marks the current move. without that
// table finish only items in item_finished_categories. see ItemFinishMode for
// player exceptions
void item_units_finish_all(int mode);

// make the item current and apply its pending move without entering it
void item_unit_select(int index);
// apply a pending move and update damage for ITEM_DAMAGE_BY_MOVE. entry runs
// separately in item_unit_enter_move
void item_unit_take_request(void);
// keep the first request. ignore removal of the player's slot 0 item while the
// player carries it
void item_unit_request(unsigned char index, unsigned short move);
// request a move by ItemRequestMode for arrows only
void item_unit_request_for_mode(int index, int mode);
// reset the script and move timer, choose active parts, scale damage and
// update attachment. set take_nodes for a new unit to load its model nodes
void item_unit_enter_move(unsigned char index, unsigned char take_nodes);
// request effects whose conditions hold
void item_unit_run_effects(void);
// six ITEM_HAND moves use ITEM_USE_SELF_CONTACT_LOSS when Ryu wields
// the item. a null wielder returns zero
int item_unit_in_listed_move(struct Unit *item_unit, struct Unit *wielder);

// use the attachment for move, or the current move if zero. a saved pose also
// restores hang_carrier as both carrier and owner
//
// a failed lookup can request removal and still apply an uninitialized pose
void item_unit_rehang(unsigned char index, unsigned short move);
// attach the item and save the pose for item_unit_rehang. ignored while
// owner_carries is set
void item_unit_hang_placed(struct ItemPlacement *placement);
// store the new carrier and pose. the item moves on the next placement
void item_unit_hang_at(struct ItemPlacement *placement);
// follow the carrier only in ITEM_PHASE_RUNNING
void item_unit_follow_carrier(unsigned char index);
// apply the saved pose and update carrier_matrix. an item without a part
// follows the carrier itself
void item_unit_place_on_carrier(struct Unit *carrier, struct Unit *unit,
                                struct ItemState *state);
// save the current pose relative to the carrier. requires an up-to-date
// carrier_matrix. leave the pose unchanged without a carrier
void item_state_pose_keep(struct Unit *unit, struct ItemState *state);
// request removal if the carrier disappears or the attachment part is hidden.
// six items also check for a reused carrier slot. moves marked in
// item_carrierless_moves can survive loss or reuse
void item_unit_check_carrier(int index);
// follow the carrier chain from index and save the first character's move.
// leave character_move alone if there is no character
void item_state_take_character_move(struct ItemState *state, int index);

// return UNITS if no item uses this record
int item_unit_for_record(int record);
// return the first matching item index or UNITS. ItemUnitMatch defines a and b
unsigned char item_unit_find(unsigned short item, unsigned char a,
                             unsigned char b, unsigned char match);
// original owner index, or UNIT_NONE
int item_unit_first_owner(unsigned char index);
// prefer the carrier, then the first owner. return null for a missing unit, a
// non-item or an item with neither
struct Unit *item_unit_carrier_or_owner(struct Unit *unit);
// return the first item unit of kind or other_kind on carrier, or null
//
// @hack link: switching from __forceinline to inline changes effect_army_start
// and effect_bullet_burst_start
__forceinline struct Unit *item_carried_by(struct Unit *carrier,
                                           unsigned short kind,
                                           unsigned short other_kind)
{
    Unit *found = 0;
    for (int i = 0; i < UNITS; i++) {
        if (units[i].family == UNIT_ITEM &&
            (units[i].kind == kind || units[i].kind == other_kind) &&
            units[i].carrier == carrier - units) {
            found = &units[i];
            break;
        }
    }
    return found;
}
// write all unit indices on this carrier to out and return the count. allow
// space for UNITS entries
int units_on_carrier(unsigned char carrier, unsigned char *out);
// check for an owned item whose current move has ItemMove.holding set
int item_unit_owner_holds(unsigned char owner, unsigned short item);
// find a held item that can attach to this part. return its ID or ITEM_NONE.
// held items must have attachment tables
int unit_item_held_at(unsigned char unit, unsigned short part);
// count this owner's active copies against ItemParameters.owner_limit.
// ITEM_CARRIED_UNCOUNTED excludes copies carried by the owner. requires a
// table entry and, for ITEM_OWNER_LIMITED, parameters
bool item_units_at_limit(struct Unit *unit, unsigned short item);

// ITEM_DAMAGE_BY_MOVE uses the move's second word as the strike index.
// all other items use strike zero
int item_unit_strike_index(unsigned char index);
// return zero for a non-item
unsigned char item_unit_blow_way_mode(struct Unit *unit);
int item_unit_is_look_target(int index);

#endif
