// the character file indexes damage, guard and rumble by move, key and
// difficulty
#ifndef CHARACTER_KEYED_RECORD_H
#define CHARACTER_KEYED_RECORD_H

#include "character/move.h"
#include "character/state.h"
#include "character/strike.h"
#include "input/rumble.h"
#include "unit/unit.h"

// each record supplies a multiplier, one or two words, or a yes/no answer
enum KeyedKind {
    KEYED_END, // table terminator
    KEYED_STRUCK_RATE, // money bonus on defeat
    KEYED_STRUCK_WORD, // unit_struck_owner_word
    KEYED_LOSS, // hit level in word, damage scale in rate
    // switch from the default stance to guard unless the attacker has
    // this unit in reach
    KEYED_STANCE,
    // @hack link: renaming KEYED_GUARD to KEYED_HIT_COOLDOWN changes
    // mission_title_step_draw and ssato_14_flicker_start
    KEYED_GUARD, // word gives the hit cooldown in steps
    KEYED_LOSS_RATE, // damage multiplier in rate
    // hit rumble in word and clash rumble in second_word, keyed by strike kind
    KEYED_PLAYER_RUMBLE,
    // word selects a rumble by move class. pass the class as move
    KEYED_RUMBLE,
    // allow hits through a hold. pass the defender's move as move and the
    // attack owner's move and kind as value and id
    KEYED_THROUGH_HOLD
};

// all enabled tests must pass

// match the record key against the move or key argument, or treat it as a move
// list index
#define KEYED_KEY_MASK 0x3
#define KEYED_KEY_ANY 0x0
#define KEYED_KEY_MOVE 0x1
#define KEYED_KEY_MOVE_LISTED 0x2
#define KEYED_KEY_KEY 0x3
// id_or_mode selects the difficulty comparison. unknown modes require equality
#define KEYED_LEVEL 0x4
#define KEYED_LEVEL_AT_LEAST 1
#define KEYED_LEVEL_BELOW 2
// exactly one value bit selects a test. zero or several bits accept any value
#define KEYED_VALUE_MASK 0x70
#define KEYED_VALUE_EQUAL 0x10 // value == value_key
// match value + 1 against value_key. zero in the record is a wildcard
#define KEYED_VALUE_PLUS_ONE 0x20
#define KEYED_VALUE_EQUAL_40 0x40 // same test as KEYED_VALUE_EQUAL
#define KEYED_ID 0x80 // id == id_or_mode

struct KeyedRecord {
    unsigned char kind; // a KeyedKind
    unsigned char tests; // KEYED_ tests
    unsigned short key;
    unsigned short value_key;
    unsigned short id_or_mode; // KEYED_ID and KEYED_LEVEL share this field
    unsigned char level; // a difficulty
    char pad_9[3];
    unsigned short word;
    unsigned short second_word;
    float rate;
};

// first matching record of the requested kind, or null
KeyedRecord *unit_keyed_record(Unit *unit, int kind, int move, int key,
                               int value, int id);

// a hit uses the first rumble. a parry or a weapon hitting the stage
// uses the second. the two alternate selectors have no known callers
#define PLAYER_RUMBLE_HIT 0
#define PLAYER_RUMBLE_CLASH 1
#define PLAYER_RUMBLE_CLASH_ALT 2
#define PLAYER_RUMBLE_HIT_ALT 3

// look up the rumble by move and strike kind. return RUMBLE_NONE on a miss
int player_keyed_rumble(int which, int move, int key);
// pair the current move with the previous step's strike kind
//
// @hack link: use __forceinline instead of inline to keep player_move_rumble
// inlined in blade_sweep_stage, hammer_sweep_stage and
// object_rumble_for_player_move_at_step
//
// @hack type: rumble is unsigned int but player_keyed_rumble returns int
//
// @hack redundant: character_at(0) repeats the callers' check that the player
// is a character with a state
__forceinline void player_move_rumble(int which, int priority)
{
    unsigned int rumble =
        player_keyed_rumble(which, units[0].move, unit_strike_kind(0));
    if (rumble != RUMBLE_NONE && character_at(0)) {
        rumble_request_set(character_states[units[0].record].pad, rumble,
                           priority, RUMBLE_NO_OWNER, 0);
    }
}

// damage and guard lookups use the attacking character's file. return zero if
// the character or record is missing

// rate added to the defeated character's money multiplier. the decision block
// keeps the highest applicable rate in struck_rate
float unit_keyed_struck_rate(unsigned short index, int move);
// look up hit level and damage scale by move and completed chain count.
// either output may be null. return 0 on a miss and leave both untouched
int unit_keyed_loss(int *level, unsigned short index, float *scale, int move,
                    int chains_ended);
// whether there is a KEYED_STANCE record
int unit_has_keyed_stance(unsigned short index, int move);
// steps before another hit can land, or zero without a matching record
int unit_keyed_hit_cooldown(unsigned short index, int move);

// use the last hit's move and item class to look up a word in the attack
// owner's records. return 1 on a match and write *word if requested. return 0
// without writing if either character or the record is absent
int unit_struck_owner_word(int *word, Unit *unit);

// multiply the owner's unit_loss_rate by the matching KEYED_LOSS_RATE for the
// move, item class and defender kind, if present
float blow_loss_rate(unsigned short owner, Unit *unit, int move,
                     int item_class);
// look up the attacker's kind and equipped items in the player's damage table.
// default to 1
float unit_loss_rate(unsigned short index);

#endif
