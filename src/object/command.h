// section 1 stores each move's transition and setup commands. transitions
// select the next move. setup controls parts, sound, rumble and effects
#ifndef OBJECT_COMMAND_H
#define OBJECT_COMMAND_H

// most lists end here. transitions use TRANSITIONS_END and DRIVE_RANGES uses
// RANGES_END
#define COMMANDS_END 0xfffffff

// transitions run every step. only the first move request since the previous
// step succeeds. the low byte of the destination word selects the move
//
// touches use active contact pairs. strikes use active strike slots. a contact
// counts as new if its slot was empty or held another unit two steps ago.
// unless noted, a new contact that requests a move also sets
// ObjectState.trigger to that unit
//
// finishing attached items calls item_unit_finish for ITEM_CATEGORY_PART_ATTACH
// and ITEM_CATEGORY_ARW
#define TRANSITIONS_END 0x10000000
// switch to words[1] after words[0] steps
#define TRANSITION_AFTER_STEPS 0x10000001
// switch to words[2] on a new touch matching family words[0] and kind words[1]
#define TRANSITION_ON_TOUCH 0x10000002
// compare height above home with the 16.16 offset in words[0]. if the low byte
// of words[1] is zero, request words[2] at or below the threshold. otherwise
// request it at or above the threshold
#define TRANSITION_ON_HEIGHT 0x10000003
// request words[0] without support. a non-item touch supports the object when
// its direction points upward. the point test checks the same slot in the pair
// array, so the floor alone may fail to support the object
#define TRANSITION_UNSUPPORTED 0x10000004
// request words[0] on support. this uses the same touch test but checks a
// contact point's own normal for a positive y component
#define TRANSITION_SUPPORTED 0x10000005
// request words[0] when the motion ends
#define TRANSITION_ON_MOTION_ENDED 0x10000006
// force the motion to end and request words[0]
#define TRANSITION_END_MOTION 0x10000007
// attach the group in words[0] and request words[1]
#define TRANSITION_ATTACH 0x10000008
// the first group attaches the doors and mirror before the switch
#define TRANSITION_ATTACH_ALL 0
#define TRANSITION_ATTACH_SWITCH 1
// if unattached, find the first other object of kind words[0] and attach to
// part words[1] if present. leave the move unchanged. the offset ignores the
// part transform and the rotation order differs from object_state_step, so the
// object can jump or turn on attachment
#define TRANSITION_HANG_ON_OBJECT 0x10000009
// on a new touch, match the unit against words[0] and its carrier against
// words[1]. each word packs family into the low byte and kind into the high
// half. a missing carrier causes an out-of-bounds read
//
// request the move in words[2]. a nonzero second byte finishes attached items
// first and rejects touches while the player hangs from the object in a move
// accepted by ryu_skips_area_triggers
#define TRANSITION_ON_TOUCH_HUNG 0x1000000a
// also skip touch while the player hangs from this object in
// MOVE_CLASS_GROUND or MOVE_CLASS_ALOFT, with subclass 0 or
// MOVE_SUBCLASS_STRIKE
#define TRANSITION_TOUCH_SKIP_HANGING_PLAYER 1
// on a new strike accepted by mode words[0], finish attached items and request
// words[1]. items must be free or attached to the player. ignore strikes while
// the player hangs from the object in a move accepted by
// ryu_skips_area_triggers
#define TRANSITION_ON_HIT 0x1000000b
// accept unscaled character hits, listed carrier strikes, ITEM_EX_SYURI in
// move 5 and the item categories in transition_on_hit. category 9 requires
// the player as first owner and 0x18 requires move 12. leave arrows attached
#define TRANSITION_HIT_STRIKE 0
// the rod group accepts ITEM_ROD3 and category 0x15 except ITEM_BOKUX
#define TRANSITION_HIT_ROD_GROUP 1
// as TRANSITION_HIT_STRIKE, but clear attached arrows too. while the
// player carries ITEM_BOW02, category alone cannot qualify ITEM_ARW02
#define TRANSITION_HIT_STRIKE_CLEAR_ARROWS 3
// the rod group plus ITEM_EX_SYURI in move 5 and ITEM_ARW03 in move 2
#define TRANSITION_HIT_ROD_GROUP_OR_SHOT 4
// a new player touch leaves the trigger and attached items alone
#define TRANSITION_HIT_PLAYER_TOUCH 5
// add ITEM_CATEGORY_ROD_GROUP_EXTRA to the rod group
#define TRANSITION_HIT_ROD_GROUP_EXTENDED 6
// accept only arrows with strike index zero. leave attached items alone
#define TRANSITION_HIT_ARROW_FIRST_STRIKE 7
#define TRANSITION_HIT_HAMMER 8 // an ITEM_HAMMER
// when the motion ends, increment the counter for Unit.number. request words[1]
// at the limit or words[0] plus the count below it. on step 1, play one sound
// for a zero count and another for any other count
#define TRANSITION_COUNT_AFTER_MOTION 0x1000000c
// end the motion and count immediately, skipping the sound
#define TRANSITION_COUNT 0x1000000d
// request words[2] while a character of kind words[0] is in the move for slot
// words[1]
#define TRANSITION_ON_CHARACTER_MOVE 0x1000000e
// request the move from hit_zones_step unless already in that move
#define TRANSITION_HIT_ZONES 0x1000000f
// request words[0] on a new item strike if its carrier, CHAR_RYU or CHAR_E_RYU,
// was moving steeply downward two steps ago. require category 2, 0xf or 0x15
// unless the carrier is in motion 0x6bb. a missing carrier causes an
// out-of-bounds read. leave trigger unchanged
#define TRANSITION_ON_DOWNWARD_STRIKE 0x10000010
// request words[0] while unattached
#define TRANSITION_UNHUNG 0x10000011

struct ObjectCommand {
    int op;
    int words[3];
};

#define FIXED_FLOAT(v) ((float)(v) * (1.0F / 65536.0F))

struct CommandCursor {
    int op;
    int first; // words[0]
    int *words;
    ObjectCommand *next;
};

// @hack spelling: copy fields out of order into the cursor before dispatch
inline void command_cursor_read(CommandCursor *command, ObjectCommand *at)
{
    int *words = &at->words[0];
    command->words = words;
    command->next = at + 1;
    command->op = at->op;
    command->first = *words;
}

// the first setup word selects the part layout
#define SETUP_ONE_PART 0x100000 // part 0 alone
// the next word gives the part count. part i draws mesh i
#define SETUP_PART_COUNT 0x100001
#define SETUP_PARTS_UNUSED 0x100002 // one inactive part
// the next word points to a list of SetupCommandOps relative to section 1
#define SETUP_COMMANDS 0x100003

// object_parts_setup handles commands through SETUP_COMMAND_SHOW.
// object_commands_step handles the whole list. later commands run on step
// words[0] except for recurring sounds and the moving point for
// SETUP_COMMAND_SOUND_FAR
//
// point sounds and part rumbles need a matching or newly allocated object
// point. all rumbles play on the player's pad
enum SetupCommandOp {
    SETUP_COMMAND_PART_COUNT, // set the state's part_count to words[0]
    // apply the nested list through COMMANDS_END to part words[0], then resume
    // the outer list
    SETUP_COMMAND_PART_COMMANDS,
    // run the PartStep in words on part words[1]
    SETUP_COMMAND_PART_STEP,
    // start drives for parts in [words[0], words[1]) with drive_end from
    // words[2]. the nested commands end at COMMANDS_END. an empty or reversed
    // range returns null on the first step and the next command reads address
    // 16
    SETUP_COMMAND_PART_DRIVE_START,
    // run part_drive_step for the parts from words[0] up to words[1]
    SETUP_COMMAND_PART_DRIVE_STEP,
    // the three placement commands take a point address in words[0]. tracked
    // variants take a track address in words[1]. both are absolute
    SETUP_COMMAND_PARTS_PLACE, // object_parts_place
    SETUP_COMMAND_PARTS_PLACE_TRACKED, // object_parts_place_tracked
    SETUP_COMMAND_MOTION, // play motion words[0]
    // object_parts_place_at, at the tracks' step words[2]
    SETUP_COMMAND_PARTS_PLACE_AT,
    SETUP_COMMAND_HIDE,
    SETUP_COMMAND_SHOW,
    // start shake words[1] of the current camera rig
    SETUP_COMMAND_CAMERA_SHAKE,
    // the same shake, from the point at words[2] in section 1
    SETUP_COMMAND_CAMERA_SHAKE_FROM,
    SETUP_COMMAND_SOUND, // start sound words[1] at the object
    // play sound words[2] when the integer clock minus words[1] is a multiple
    // of words[0]. zero disables the sound
    SETUP_COMMAND_SOUND_EVERY,
    // play sound words[1] at the object. numbers 0 and 1 each share a moving
    // sound source. at or below the pivot, the camera hears it farther away
    // along the same bearing
    SETUP_COMMAND_SOUND_FAR,
    SETUP_COMMAND_CHANNELS_STOP, // channels_stop words[1]
    SETUP_COMMAND_CHANNELS_STOP_OWN, // stop the object's sounds
    SETUP_COMMAND_NOTHING,
    SETUP_COMMAND_RUMBLE, // play rumble words[1] at the highest priority
    // play the player's move rumble at lower priority
    SETUP_COMMAND_RUMBLE_PLAYER_MOVE,
    // SETUP_COMMAND_RUMBLE, while the player hangs from the object
    SETUP_COMMAND_RUMBLE_CARRYING_PLAYER,
    // follow the object with sound words[1]. words[2] points to three local
    // coordinates in section 1
    SETUP_COMMAND_POINT_SOUND = 23,
    // fade by distance from the player to part words[2], falling back to the
    // object. the object owns the rumble
    SETUP_COMMAND_PART_RUMBLE,
    SETUP_COMMAND_RUMBLE_RESET, // stop all the pad's rumbles
    SETUP_COMMAND_RUMBLE_CANCEL, // stop those the object owns
    // play rumble words[1] in the background, as RUMBLE_BACKGROUND says
    SETUP_COMMAND_RUMBLE_BACKGROUND,
    // SETUP_COMMAND_PART_RUMBLE in the background
    SETUP_COMMAND_PART_RUMBLE_BACKGROUND,
    // the low halves of words[1] and words[2] supply script and argument to
    // actor_take
    SETUP_COMMAND_ACTOR,
    // start an effect on the object with on = 1. use the low byte of words[1]
    // as the effect ID and words[2] as its data
    SETUP_COMMAND_EFFECT
};

// apply the move's part layout. reset the parts on the first step but preserve
// positions. process setup commands only through SETUP_COMMAND_SHOW
void object_parts_setup(int index);
// run all setup commands for this step
void object_commands_step(int index);

#endif
