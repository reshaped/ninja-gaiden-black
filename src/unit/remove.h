#ifndef UNIT_REMOVE_H
#define UNIT_REMOVE_H

struct ModelFile;
struct Unit;

// pass &units[index] as unit. unit_remove dispatches by family and skips free
// slots. removal also frees carried units except the player. outside cutscenes,
// the removed unit may drop an item
void unit_remove(unsigned char index, Unit *unit);
void unit_remove_character(unsigned char index, Unit *unit);
void unit_remove_object(unsigned char index, Unit *unit);
void unit_remove_item(unsigned char index, Unit *unit);
// always returns true
bool units_remove_all(void);
// remove units using this model file while the map is started or running
void units_remove_with_model_file(ModelFile *file);
#define EVERY_CHARACTER 0xffff
// find by remapped kind and number. return false for a missing character.
// EVERY_CHARACTER removes all characters and always returns true
bool unit_remove_character_by_keys(unsigned short kind, unsigned char number);

// save the position if the unit has a saved entry. end effects, routines and
// fades. outside cutscenes, stop rumble and drop the unit's item
void unit_ties_release(Unit *unit);
// consume the matching LeftItem entry to drop an item on the ground or, if the
// probe misses, at the unit's position. this overwrites template_unit and
// template_item_info
//
// skip living characters. no drops during map updates, before the room is ready
// or when template_family_mask excludes items
void left_item_make(Unit *unit);
// remove units carried as UNIT_CARRY_HUNG or UNIT_CARRY_ITEM, except the player
void unit_carried_remove(unsigned char index);
// clear the mark trail, reset cloth and restart effects for this kind
void unit_trail_cloths_and_effects_reset(unsigned char index);

// pick up neutral items in ITEM_SUBCLASS_NO_STRIKE that touch the player.
// ITEM_RECOVER restores health and points by its damage value. keys,
// ITEM_SYURI3 and boxes enter inventory. other pickups disappear
//
// a bug subtracts excess healing from the next active health word. if that word
// underflows it can refill instead
void player_pickups_award(void);

#endif
