// map placements and event actions build a unit and its family-specific info
// in a shared template. UNIT_NO_FAMILY marks an empty template
#ifndef EVENT_TEMPLATE_H
#define EVENT_TEMPLATE_H
#include "character/info.h"
#include "item/info.h"
#include "object/info.h"
#include "unit/unit.h"

extern Unit template_unit;
extern CharacterInfo template_info;
extern ObjectInfo template_object_info;
extern ItemInfo template_item_info;
// bit 1 << family prevents template_apply from changing that family
extern unsigned char template_family_mask;

// return a template_family_mask that excludes each family whose flag is 0. each
// flag must be 0 or 1
//
// @hack spelling: flip each flag with ^ 1 instead of !
inline unsigned char family_mask_from_flags(unsigned char with_characters,
                                            unsigned char with_objects,
                                            unsigned char with_items)
{
    return ((with_items ^ 1) << UNIT_ITEM) |
           ((with_objects ^ 1) << UNIT_OBJECT) |
           ((with_characters ^ 1) << UNIT_CHARACTER);
}

inline void template_empty(void)
{
    template_unit.family = UNIT_NO_FAMILY;
    template_info.in_use = 0;
    template_object_info.used = 0;
    template_item_info.in_use = 0;
}

// apply to units[index] or remove it when requested. skip null units, empty
// templates and masked families
//
// creating a unit requires create and a free slot. characters use index.
// other families take any free slot. saved position and start move take
// priority. skip UNIT_NOT_PLACED and require a loaded room that contains
// the position and has the unit's files
//
// an ungrouped character brings its companions when joining a group.
// when unit_update_character reports a change to the player, start_move 0
// finishes item units. taken_always disables revival at zero player health
void template_apply(Unit *unit, unsigned char index, unsigned char create,
                    unsigned char remove, unsigned char taken_always);

// actions follow the timing rules in event/actions.h. most require a held
// unit and a nonempty template. a missing prerequisite normally counts as
// success. actions that retry return false without changing the template

// a failed filter clears the held unit, its index and the template.
// these filters also work with an empty template

// compare the selected move field with value, as in units_filter_move
bool action_keep_if_move(unsigned char mode, Unit **held, unsigned short which,
                         unsigned short value, unsigned char *held_index);
// filter characters and items by side. objects always fail
bool action_keep_if_side(unsigned char side, unsigned char mode, Unit **held,
                         unsigned char *held_index);
// match carrier presence against hanging
bool action_keep_if_hanging(unsigned char mode, Unit **held, bool hanging,
                            unsigned char *held_index);
// match the carrier by family, kind and number
bool action_keep_if_hanging_from(unsigned char mode, Unit **held,
                                 unsigned char family, unsigned short kind,
                                 unsigned char number,
                                 unsigned char *held_index);

// only characters and items have a side. retry on objects
bool action_template_side_set(unsigned char mode, unsigned char side);

// use a literal point or a vector from the array at offset
bool action_template_place_at(unsigned char mode, float x, float y, float z);
bool action_template_place_at_listed(unsigned char mode, int offset, int index);
// _by_unit uses world axes. _on_unit uses the reference unit's axes.
// retry until the reference unit exists
bool action_template_place_by_unit(unsigned char family, unsigned char mode,
                                   unsigned short kind, unsigned char number,
                                   float x, float y, float z);
bool action_template_place_on_unit(unsigned char mode, unsigned char family,
                                   unsigned short kind, unsigned char number,
                                   float x, float y, float z);

// count is in 32-bit words. each point stores a used flag and three floats
// (x, y, z). poses append three rotation angles. picking a point marks it
// used. clear all flags once the list runs out

// distance tests measure from the player
#define TEMPLATE_PICK_FARTHEST 0
#define TEMPLATE_PICK_NEAREST 1
#define TEMPLATE_PICK_AT_RANDOM 2
// nearer points have higher weight except at zero distance. a final free
// point exactly under the player can leave the selection empty
#define TEMPLATE_PICK_AT_RANDOM_NEAR 3

// clear all used flags, even with an empty template
bool action_points_free_all(unsigned char mode, int *offset, int count);
// retry if the pick fails
bool action_template_place_pick(unsigned char how, int *offset, int count,
                                unsigned char mode);
// clear all pose flags, even with an empty template
bool action_poses_free_all(unsigned char mode, int *offset, int count);
// pick a pose and apply both position and rotation
bool action_template_pose_pick(unsigned char mode, unsigned char how,
                               int *offset, int count);

// set map-relative angles directly or read three integers per entry at offset
bool action_template_turn(unsigned char mode, int x, int y, int z);
bool action_template_turn_listed(unsigned char mode, int offset, int index);
// face a unit by yaw alone. retry until the unit exists
bool action_template_face_unit(unsigned char family, unsigned char mode,
                               unsigned short kind, unsigned char number);
// copy a unit's orientation and apply local rotations. retry if missing
bool action_template_turn_by_unit(unsigned char mode, unsigned char family,
                                  unsigned short kind, unsigned char number,
                                  int x, int y, int z);
// face the point by yaw, then pitch
bool action_template_face_point(unsigned char mode, float x, float y, float z);

// set info_byte on objects or items. retry on characters
bool action_template_info_byte_set(unsigned char mode, unsigned char value);
// equip a character slot. ignore ITEM_NONE and retry on other families
bool action_template_slot_item_set(unsigned char slot, unsigned char mode,
                                   unsigned short item);
// set CharacterState.enabled. retry until the held character is active
bool action_held_state_enabled_set(unsigned char mode, Unit *held, bool value);
// require a character and an active group. GROUP_NO_ID leaves the group alone
bool action_template_group_set(unsigned char mode, unsigned short group);

// health actions recompute health_total from the individual words. damage
// requires a character and respects invulnerability unless always is set

// drain active words from last to first. a word that covers the remaining
// damage leaves the same damage for the next word
bool action_template_health_take(unsigned char mode, unsigned short amount,
                                 unsigned char always);
// clamp at zero. word must be below HEALTH_WORDS
bool action_template_health_word_take(unsigned char mode, unsigned char word,
                                      unsigned short amount,
                                      unsigned char always);
// heal active words in order. each passes along its overflow or, if the
// heal fits, the full amount it received. addition can wrap before clamping
bool action_template_health_add(unsigned char mode, Unit *held,
                                unsigned short amount);
// cap at points_max after 16-bit addition, which can wrap. retry until
// the held character is active
bool action_template_points_add(unsigned char mode, Unit *held,
                                unsigned short amount);
// extend invulnerability to at least steps. retry for other families
bool action_template_invulnerable_steps_raise(unsigned char mode,
                                              unsigned int steps);

// save placement by template family, kind and number. record UNIT_NOT_PLACED,
// a move, or a move and the live unit's position. forget clears the saved
// move and position
bool action_saved_unit_not_placed_set(unsigned char mode, bool forget);
bool action_saved_unit_move_set(unsigned char mode, bool forget,
                                unsigned short move);
bool action_saved_unit_place_set(unsigned char mode, bool forget,
                                 unsigned short move);

// assign room and stage. the unchecked room index must be below ROOMS or
// ROOM_NONE
bool action_template_room_set(unsigned char mode, unsigned char room);
// equip the character at index even with an empty template. convert a
// template start move of MOVE_NONE to 0 first
bool action_unit_items_equip(unsigned char mode, unsigned char index);
// remove enemy characters and items except unit 0, then clear the template
bool action_foe_units_remove(unsigned char mode);

// action_held_drop and action_held_rewards_give require a character.
// action_held_drops variants retry on free units
bool action_held_drop(unsigned char mode, Unit *held);
bool action_held_drops(unsigned char mode, unsigned short money,
                       unsigned short health, unsigned short points,
                       Unit *held);
// base drops on the active player's maximum health and points
bool action_held_drops_scaled(unsigned char mode, float health_scale,
                              float points_scale, Unit *held);
bool action_held_rewards_give(unsigned char mode, Unit *held);

#endif
