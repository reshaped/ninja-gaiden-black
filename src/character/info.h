// character_infos and character_drops share the same Unit.record index
#ifndef CHARACTER_INFO_H
#define CHARACTER_INFO_H

struct CharacterInfo;

#ifdef __cplusplus
#include "math/matrix.h"
#include "math/vector.h"
#include "motion/turn.h"
#include "unit/part.h"

#define CHARACTERS 32 // simultaneous characters
#define HEALTH_WORDS 8
#define HEALTH_UNUSED 0xffff // unused health slot
#define CHARACTER_SLOTS 8

// current_hit_by_find ignores friendly hits. neutral units can hit and be hit
// by any side, including their own
#define SIDE_PLAYER 0
#define SIDE_FOE 1
#define SIDE_NEUTRAL 2

struct CharacterInfo {
    Matrix matrices[3]; // heading_space history, newest first
    Vector step_shift; // displacement from move rules last step
    UnitPartId struck_by[3]; // striking parts, newest first
    char pad_d6[0xa];
    // contact/settle.h checks for both stage geometry and another unit below
    // the character along the negative y axis of heading_space
    unsigned char stage_met; // if zero, ignore the remaining stage fields
    char pad_e1;
    unsigned short stage_face;
    char pad_e4[0xc];
    Vector stage_point;
    Vector stage_normal;
    float stage_distance; // zero on contact
    char pad_114[0xc];
    unsigned char unit_met;
    char pad_121;
    unsigned short unit_face;
    char pad_124[0xc];
    Vector unit_point;
    Vector unit_normal;
    float unit_distance;
    char pad_154[0xc];
    LookTarget look; // target for turning model parts
    char pad_174[0xc];
    unsigned int invulnerable_steps; // remaining duration
    // HEALTH_UNUSED marks inactive entries in both arrays
    unsigned short health_max[HEALTH_WORDS];
    unsigned short health[HEALTH_WORDS];
    // _before arrays store the previous two steps, newest first
    unsigned short health_before[HEALTH_WORDS][2];
    unsigned short health_max_total; // sum of active maxima
    unsigned short health_total; // defeat can start at zero
    unsigned short health_total_before[2];
    unsigned short points_max;
    unsigned short points; // item costs draw from this balance
    unsigned short slot_items[CHARACTER_SLOTS]; // ITEM_NONE for an empty slot
    // initialized to 0xffff, unread
    unsigned short unk_1e0[CHARACTER_SLOTS];
    // AI group ID or GROUP_NO_ID
    unsigned short group;
    unsigned short money; // amount dropped
    unsigned char in_use; // assigned to an active unit
    unsigned char solid; // zero disables push, settle and movement
    unsigned char side; // SIDE_ value
    // unit number per item slot, or HAND_NUMBER_ANY
    unsigned char slot_numbers[CHARACTER_SLOTS];
    // operand for DECISION_COMMAND_TEST_DECISION_BYTE
    unsigned char decision_byte;
    unsigned char invulnerable; // blocks damage
    unsigned char invulnerable_before[2];
    // allows RULE_KIND_CAMERA_SCRIPT to run a camera request script. CHAR_RYU
    // uses ryu_request_script_allowed instead
    unsigned char request_script_allowed;
    // exclude from the chapter's defeat count and suppress drops
    unsigned char defeat_uncounted;
    char pad_205[0xb];
};

// health, points and money have separate drop chances. a zero health or point
// amount uses the corresponding scale times the player's maximum
struct CharacterDrops {
    float points_scale;
    float health_scale;
    float health_chance;
    float points_chance;
    float money_chance;
    unsigned short points;
    unsigned short health;
    // remove as soon as the character is out of reach. otherwise remove only on
    // the step its room goes out of reach
    unsigned char removed_at_once;
    unsigned char fade_mode; // FADE_MODE_ or 0
};

#define FADE_MODE_EXEMPT 1 // ignore camera fade
#define FADE_MODE_APART 2 // fade independently of the carrier

extern CharacterInfo character_infos[CHARACTERS];
extern CharacterDrops character_drops[CHARACTERS];

// for an inactive or invalid character, getters return 0 and setters return
// false without changing anything
unsigned short unit_points_drop(unsigned char index);
unsigned short unit_health_drop(unsigned char index);
float unit_points_drop_scale(unsigned char index);
float unit_health_drop_scale(unsigned char index);
float unit_health_drop_chance(unsigned char index);
float unit_points_drop_chance(unsigned char index);
float unit_money_drop_chance(unsigned char index);
unsigned char unit_drop_removed_at_once(unsigned char index);
unsigned char unit_drop_fade_mode(unsigned char index);
bool unit_health_drop_chance_set(unsigned char index, float chance);
bool unit_points_drop_chance_set(unsigned char index, float chance);
bool unit_money_drop_chance_set(unsigned char index, float chance);

#endif

#endif
