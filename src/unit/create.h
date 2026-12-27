// a unit template pairs a Unit with the info record for its family
#ifndef UNIT_CREATE_H
#define UNIT_CREATE_H

struct CharacterInfo;
struct ItemInfo;
struct ModelFile;
struct ObjectInfo;
struct SoundBank;
struct Unit;

// @hack link: wrapping the index in a one-byte struct keeps it on the stack in
// object_make. unit_setup_with_children could take an unsigned char directly
struct UnitIndexByte {
    unsigned char value;
};

// find the unit and record with this family, kind and number, or the first free
// slot in each table. return false without writing if either table is full and
// no matching unit exists
bool unit_place_find(unsigned char family, unsigned short kind,
                     unsigned char number, unsigned char *index,
                     unsigned char *record);

// create a character at index. first remove the occupant and set from->record
// using unit_place_find. creation resolves the start slot in from to its move.
// call unit_character_items_equip next
//
// from_info supplies the side, group, equipment, decision_byte and
// request_script_allowed. ITEM_NONE keeps the script's default item. health and
// points come from the kind script and the global template_info. health_total
// incorrectly sums the maxima until the character gains or loses health
void unit_create_character(unsigned char index, Unit *from,
                           CharacterInfo *from_info);
// create an object from the template and info->info_byte. return the unit index
// or UNITS on failure
unsigned char unit_create_object(Unit *from, ObjectInfo *info);
// create an item using info->side and info->info_byte. an existing item of the
// same kind and number keeps its position, rotation and side. return the unit
// index or UNITS on failure
unsigned char unit_create_item(Unit *from, ItemInfo *info);
// remap from->kind in place and find a slot for this character. if one is
// available, set from->record and create and equip the character. reusing a
// character preserves its routines and carried units. always returns false,
// even on success
bool unit_create_character_by_keys(Unit *from, CharacterInfo *from_info);
// equip each nonempty slot in the character's info
void unit_character_items_equip(unsigned char index);

// pass edited copies in from and info. before copying them back to the live
// character, resolve from->start_move to a move for the next step and update
// the equipment slots in info. equipment changes apply immediately except for
// the player, who waits for player_items_pending_give. changing colour mid-fade
// leaves the current fade running
//
// return 1 for changes to equipment, position, rotation or visibility, or if
// from specifies a start move. otherwise return 0
char unit_update_character(Unit *unit, Unit *from, CharacterInfo *info);
// restart the object with the same kind and number in from->start_move. keep
// its position and rotation, copy shown and sounds_and_effects_off, and copy
// coloring if from->model exists and isn't fading. info must be valid even
// though its contents have no effect. return false if the object is absent or
// the move is MOVE_NONE
bool unit_update_object(Unit *from, ObjectInfo *info);
// like unit_update_object, but create a missing item at the template's position
// and rotation with info->side and info->info_byte. return true if the item was
// created or restarted
bool unit_update_item(Unit *from, ItemInfo *info);
// remap kind and request the move. return true if the object is in play, even
// for MOVE_NONE
bool unit_object_move_set(unsigned short kind, unsigned char number,
                          unsigned short move);

// prepare template_unit and the matching template info before calling. if the
// files agree, update only the stage and room. otherwise recreate the unit.
// objects and items may change index. files outside the heap force a rebuild. a
// missing file table row leaves the comparison reading uninitialized pointers
void unit_rebuild(unsigned char index, Unit *unit);

// fill missing file pointers, set up parts and start effects. unavailable files
// stay null. a missing stage or room comes from the carrier or unit_room_find
void unit_bind(Unit *unit);
// resolve the stage and room as in unit_bind, then look up files in the heap
// without binding them. missing files give null. a missing file table row
// leaves all five outputs untouched
void unit_heap_file_addresses(Unit *unit, ModelFile **file,
                              ModelFile **model_file,
                              ModelFile **second_model_file,
                              ModelFile **motion_file, SoundBank **sound_bank);

// initialize the unit from its kind and return a child list for
// unit_children_make, or null
//
// a character needs an active info record. its kind script supplies health,
// points, items and drops. setup initializes the part matrices at rest and
// settles the character on the ground
int *unit_setup(unsigned char index);
// select the kind script by slot and item. the script can change health,
// points, equipment and drops. it always writes equipment starting at slot 0
void unit_character_item_apply(unsigned char index, int slot,
                               unsigned short item);
// create children from the list returned by unit_setup and attach them to
// parent at index. a null list does nothing. children inherit the side of a
// character or item parent
//
// a failed character allocation stops the list. a failed object or item
// allocation writes the attachment past the end of units
void unit_children_make(unsigned char index, Unit *parent, int *children);
// run unit_setup and attach its children
void unit_setup_with_children(UnitIndexByte index);

#endif
