#ifndef ITEM_SCRIPT_CONTACT_H
#define ITEM_SCRIPT_CONTACT_H
#include "item/script/script.h"

// ItemHitListCommand.mode
enum ItemHitListMode {
    ITEM_HITS_CLEAR,
    ITEM_HITS_ADD, // count each character once
    // overwrite hits[0] and count repeat hits
    ITEM_HITS_FIRST
};

// ITEM_COMMAND_LIST_HITS
struct ItemHitListCommand {
    unsigned short code;
    unsigned short mode; // an ItemHitListMode
    unsigned short most; // hit limit checked once before the scan
    char pad_6[2];
};

// ITEM_COMMAND_TARGET_CONTACT
struct ItemTargetContactCommand {
    unsigned short code;
    // ITEM_TARGET_CHARACTER or ITEM_TARGET_STAGE_POINT
    unsigned short target_kind;
    unsigned short move;
    char pad_6[2];
};

// ItemTargetUnitCommand.mode
enum ItemTargetUnitMode {
    ITEM_FIND_KIND, // match target_kind and unit_kind
    ITEM_FIND_PLAYER_ITEM // match the item in the player's slot 0
};

// ItemTargetUnitCommand.needs_subclass. any other value rejects every unit
#define ITEM_TARGET_ANY_SUBCLASS 0
#define ITEM_TARGET_NONZERO_SUBCLASS 1

// ITEM_COMMAND_TARGET_CONTACT_UNIT
struct ItemTargetUnitCommand {
    unsigned short code;
    unsigned short mode; // an ItemTargetUnitMode
    unsigned short target_kind; // an ItemTargetKind, but no stage point
    unsigned char unit_kind; // a Unit.kind
    char pad_7;
    unsigned short needs_subclass;
    unsigned short move;
};

#define ITEM_DEFLECT_OFF_TARGET 1 // enable deflection

// ITEM_COMMAND_DEFLECT
struct ItemDeflectCommand {
    unsigned short code;
    // ITEM_DEFLECT_OFF_TARGET, or any other to do nothing
    unsigned short mode;
    char pad_4[4];
};

// copy a character or item carrier's side. otherwise keep the current side
#define ITEM_SIDE_CARRIER 0xff
#define ITEM_SIDE_OTHER 0xfe // swap SIDE_PLAYER and SIDE_FOE

// both commands choose the first contact that passes their tests and
// request a move. a pending move blocks the search

// stage contacts also move the item to the point of impact
int item_command_target_contact(struct ItemTargetContactCommand **at);
int item_command_target_contact_unit(struct ItemTargetUnitCommand **at);

// deflect off a point target while a move is pending. for a unit point the
// game passes a unit index where item_unit_deflect expects a contact pair
void item_command_deflect(struct ItemDeflectCommand **at);
// turn toward the surface with a random offset and set the spin rates. a stage
// hit uses a contact point and turns the item itself. other hits use a contact
// pair and change hang_degrees only if the item has a carrier
void item_unit_deflect(int index, int kind);
// accept a side or an ITEM_SIDE_ selector
void item_command_set_side(struct ItemValueCommand **at);

// record contacts with opposing characters. the loop reads
// contacts[i].pairs[i], so only the first pair comes from this step. at i = 3
// it reads past the contact history and can count the player as a hit
//
// each hit sets damage from the new hit_count if a table exists. the count can
// reach the end marker or pass it
void item_command_list_hits(struct ItemHitListCommand **at);
// scale damage by hit count and distance from origin. clamp an excessive
// initial count. multiple hits in one scan can still push the count past the
// damage table. requires the item and its parameters
void item_command_set_damage(struct ItemBareCommand **at);

#define ITEM_PART_FAR 999.9F // initial distance for unmeasured parts
// use the contacted part if part_used is set. otherwise take the nearest
// part, scoring unused parts at ITEM_PART_FAR. if none are used, take part 0
void item_state_take_nearest_part(int contact, const Vector *point, int other);
// PART_ATTACH, ARW and SINGLE_ATTACH items get ITEM_ANSWER_NOT_STRUCK
// against an invulnerable character. otherwise keep only the ItemAnswer
// values from the rule. SINGLE_ATTACH maps 2 to 1. other categories and
// unknown responses return ITEM_ANSWER_NONE
int item_target_answer(unsigned char index);

#endif
