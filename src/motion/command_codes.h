// the second section of a motion file holds one command list per motion. each
// opcode and operand occupies one 16-bit word. -1 ends the list. the clock
// starts at frame 1. units skip commands for other families
#ifndef MOTION_COMMAND_CODES_H
#define MOTION_COMMAND_CODES_H

// operands appear in file order. sound IDs span two words, high half first. an
// unknown opcode ends the list
enum MotionCommand {
    MOTION_COMMAND_WAIT, // frame: wait until this frame
    // stop playback unless MOTION_COMMAND_RESTART_AT_END requests a restart
    MOTION_COMMAND_END,
    MOTION_COMMAND_RATE, // rate in tenths: set Motion.rate
    // key set, frame: start playback at frame and reset the clock to match.
    // wait for the initial blend before running more commands
    MOTION_COMMAND_KEY_SET,
    MOTION_COMMAND_LOOP, // mark the loop start
    // passes: repeat from the loop start or the first command. 2 and up count
    // total passes. 0 runs once. 1 and negative values loop forever. each pass
    // starts on the next step with the clock back at the loop frame
    MOTION_COMMAND_LOOP_END,
    MOTION_COMMAND_6, // one unused word
    MOTION_COMMAND_RESTART_AT_END, // start the motion again when it ends
    // set UNIT_MOTION_HELD and clear held_end. characters resume on the next
    // step. objects and items stay put
    MOTION_COMMAND_HOLD,
    // on: set UNIT_MOTION_HELD and hold_lasts. 0 resumes playback and clears
    // hold_lasts
    MOTION_COMMAND_HOLD_LASTING,
    // steps: blend from the current pose to the key set over this many steps. 0
    // stops the clock
    MOTION_COMMAND_BLEND,
    // steps (at least 1): duration of the blend into the next motion if
    // MOTION_REQUEST_BLEND follows the end of this one
    MOTION_COMMAND_BLEND_NEXT,
    // frame must be positive. a blended start with hold_lasts set releases the
    // hold, blends for that many steps and resumes at frame. hold_lasts can
    // carry over from the previous motion
    MOTION_COMMAND_KEY_SET_BLENDED,
    MOTION_COMMAND_HAND_BRING, // place, key: character_hand_bring
    MOTION_COMMAND_SOUND, // sound: play at the unit
    MOTION_COMMAND_HOLD_END, // limb, from 1, or 0 for none: set held_end
    MOTION_COMMAND_TURN_SET, // turn, part, state, limit
    MOTION_COMMAND_MARK, // set motion_mark to MOTION_MARK_REACHED
    MOTION_COMMAND_INVULNERABLE, // on: set the character's invulnerable flag
    MOTION_COMMAND_CALL, // a MotionCall and its four words
    MOTION_COMMAND_SOUND_BY_MODE, // a MotionSoundMode, sound
    // mesh, key, weight, value in hundredths, time: unit_morph_select
    MOTION_COMMAND_MORPH,
    MOTION_COMMAND_SHAKE_AT_UNIT, // shake: camera_rig_shake_at from the unit
    // same operands as MOTION_COMMAND_MORPH. use mesh to look up the held item.
    // if item_word_for_unit supplies a value, replace weight with it and set
    // value to 100.0. skip if weight remains -1
    MOTION_COMMAND_MORPH_BY_ITEM,
    MOTION_COMMAND_ITEM_BRING, // item, key: character_item_bring
    MOTION_COMMAND_25, // three unused words
    // n, 0 to 2: set bit n of a character's move_due for the step
    MOTION_COMMAND_MOVE_DUE,
    // set a character's struck_by[0].unit to its own index
    MOTION_COMMAND_STRUCK_BY_SELF,
    MOTION_COMMAND_HAND_PLACE, // place, key, motion: character_hand_place
    // an OBJECT_HANG_ON_ value: object_hang_on_new_item
    MOTION_COMMAND_HANG_ON_NEW_ITEM,
    MOTION_COMMAND_SOUNDS_STOP, // 0: stop the unit's sounds
    MOTION_COMMAND_RUMBLE, // kind, priority: rumble the player's pad
    MOTION_COMMAND_SCALE, // scale in hundredths: set Motion.scale
    // part, sound: play it at the part, or at the unit for -1
    MOTION_COMMAND_SOUND_AT_PART,
    MOTION_COMMAND_SHAKE, // shake: camera_rig_shake
    // test, a, b, two unused words: on failure skip to the next
    // MOTION_COMMAND_IF with MOTION_TEST_ALWAYS or the end of the list
    MOTION_COMMAND_IF,
    MOTION_COMMAND_DROP, // a word, unread: unit_drop
    // kind, priority, part: rumble the player's pad from the part, or from the
    // unit's position for UNIT_WHOLE
    MOTION_COMMAND_RUMBLE_AT_PART,
    // a MotionSoundMode, part, sound
    MOTION_COMMAND_SOUND_BY_MODE_AT_PART,
    MOTION_COMMAND_ITEM_PLACE, // item, key, motion: character_item_place
    MOTION_COMMANDS
};

// operands after the call number in MOTION_COMMAND_CALL
enum MotionCall {
    // place, effect, word, value: character_hand_start_effect
    MOTION_CALL_HAND_EFFECT,
    MOTION_CALL_AFTERIMAGE, // command, value, a, b: afterimage_command
    MOTION_CALL_ROUTINE, // kind, a, b, c: unit_routine_start
    // set, coloring, curve, frames: material_fade_start
    MOTION_CALL_MATERIAL_FADE
};

// sound selection for MOTION_COMMAND_SOUND_BY_MODE
enum MotionSoundMode {
    // use sound_on_surface for the face underfoot. silent in VOLUME_WATER or
    // without a supporting face
    MOTION_SOUND_SURFACE,
    MOTION_SOUND_GRID, // sound_pick_from_grid
    MOTION_SOUND_VARIANT, // sound_pick_variant
    // apply MOTION_SOUND_SURFACE to sound_pick_variant. also silent in
    // VOLUME_SPLASH
    MOTION_SOUND_VARIANT_SURFACE,
    // play once per unit. with a part, play at the unit. otherwise treat
    // root_offset as a world position
    MOTION_SOUND_ONCE,
    // try unit_weapon_sound_play first and fall back to the supplied sound
    MOTION_SOUND_WEAPON,
    // apply MOTION_SOUND_WEAPON to sound_pick_from_grid
    MOTION_SOUND_GRID_WEAPON,
    // apply MOTION_SOUND_WEAPON to sound_pick_variant
    MOTION_SOUND_VARIANT_WEAPON,
    MOTION_SOUND_HIT_REPLAY // the unit's last hit, by unit_hit_sound_replay
};

// tests for MOTION_COMMAND_IF with operands a and b. unknown tests fail
enum MotionTest {
    MOTION_TEST_ALWAYS, // passes, and ends the skip after a failed test
    MOTION_TEST_CARRIES, // the character carries item a
    MOTION_TEST_CARRIES_NOT,
    MOTION_TEST_FAMILY_KIND, // the unit is of family a and kind b
    MOTION_TEST_FAMILY_NOT_KIND, // it is of family a but not of kind b
    // match operand a against Item.component on any carried item
    MOTION_TEST_CARRIES_COMPONENT,
    MOTION_TEST_CARRIES_NOT_COMPONENT,
    MOTION_TEST_PART_USED, // the unit's part_used[a] is set
    MOTION_TEST_DIFFICULTY, // saved_game.difficulty is a
    MOTION_TEST_VOICE_LANGUAGE // system_save.voice_language is a, 0 or 1
};

#endif
