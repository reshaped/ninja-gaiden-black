// the scene's commands. each is a run of 16-bit words, a code and then its
// operands. the handlers of most are in scene/commands.h
#ifndef SCENE_COMMAND_CODES_H
#define SCENE_COMMAND_CODES_H

enum SceneCommandCode {
    SCENE_COMMAND_WAIT, // run no command until a wait is over
    SCENE_COMMAND_CLOCK_CLEAR, // count a clock from 0
    SCENE_COMMAND_SCENE_START, // play another scene in this one's place
    SCENE_COMMAND_SECTION, // divide the commands, as a SceneMark says
    SCENE_COMMAND_4, // skip 2 words including the opcode
    SCENE_COMMAND_TASK, // do to a task what a SceneTaskMode says
    SCENE_COMMAND_END, // end the scene, and mark it seen in system_save
    SCENE_COMMAND_SNAPSHOT, // do what a SceneSnapshotMode says
    SCENE_COMMAND_LOAD,
    SCENE_COMMAND_CAMERA_FOLLOW,
    SCENE_COMMAND_CAMERA_SCRIPT,
    SCENE_COMMAND_CAMERA_TARGET,
    SCENE_COMMAND_CAMERA_PATH,
    SCENE_COMMAND_CAMERA_SUBJECT,
    SCENE_COMMAND_HUD_SHOWN,
    SCENE_COMMAND_CHARACTER_MAKE,
    SCENE_COMMAND_CHARACTER_REMOVE,
    SCENE_COMMAND_OBJECT_MAKE,
    SCENE_COMMAND_OBJECT_REMOVE,
    SCENE_COMMAND_ITEM_MAKE,
    SCENE_COMMAND_ITEM_REMOVE,
    SCENE_COMMAND_STAGE_ADD,
    SCENE_COMMAND_STAGE_RELEASE, // call stage_files_release_listed
    SCENE_COMMAND_CHARACTER_MOVE,
    SCENE_COMMAND_OBJECT_MOVE,
    SCENE_COMMAND_UNIT_SHOWN,
    SCENE_COMMAND_UNIT_POSE,
    SCENE_COMMAND_CHARACTER_ENABLED,
    SCENE_COMMAND_TINT_FADE,
    SCENE_COMMAND_SCREEN_DISSOLVE,
    SCENE_COMMAND_OVERLAY,
    SCENE_COMMAND_TEXT_BOX_OPEN,
    SCENE_COMMAND_TEXT_BOX_TWEEN,
    SCENE_COMMAND_TEXT_BOX_CLOSE, // call text_box_close
    SCENE_COMMAND_SPRITE_ANIMATION_START,
    SCENE_COMMAND_SPRITE_TWEEN_ADD,
    SCENE_COMMAND_SPRITE_ANIMATION_RESET, // call sprite_animation_reset
    SCENE_COMMAND_LIGHTING_MOVE,
    SCENE_COMMAND_FOG_CHANGE,
    SCENE_COMMAND_SOUND,
    SCENE_COMMAND_40, // skip 2 words including the opcode
    SCENE_COMMAND_41, // skip 4 words including the opcode
    SCENE_COMMAND_42, // skip 2 words including the opcode
    SCENE_COMMAND_HAND_SET,
    SCENE_COMMAND_EFFECT_REQUEST,
    SCENE_COMMAND_ITEM_BRING,
    SCENE_COMMAND_ITEM_HANG,
    SCENE_COMMAND_ITEM_PLACE,
    SCENE_COMMAND_STAGED_PROGRAM,
    SCENE_COMMAND_CHARACTER_HEALTH,
    SCENE_COMMAND_50, // skip 2 words including the opcode
    SCENE_COMMAND_LIGHT_DIRECTION,
    SCENE_COMMAND_MORPHS_SELECT,
    SCENE_COMMAND_LIGHT_FADES,
    // set scene_as_in_play. at 1, characters can act, clashes end and flocks
    // call during the scene
    SCENE_COMMAND_AS_IN_PLAY,
    SCENE_COMMAND_PLACE,
    SCENE_COMMAND_LOOK_SLIDE,
    SCENE_COMMAND_CLOTHS_RESET,
    SCENE_COMMAND_KIND_EFFECTS_RESTART,
    SCENE_COMMAND_ITEM_TURN,
    SCENE_COMMAND_UNIT_CASTS_SHADOW,
    SCENE_COMMAND_CONTACT,
    SCENE_COMMAND_UNIT_SOUND,
    SCENE_COMMAND_STAGE_SIGNAL,
    SCENE_COMMAND_MOVE_CLEAR,
    SCENE_COMMAND_OVERLAY_ALPHA, // set screen_overlay.alpha
    SCENE_COMMAND_SOUND_SPACE,
    SCENE_COMMAND_CAMERA_SHAKE,
    SCENE_COMMAND_TIME_START,
    SCENE_COMMAND_RIPPLE_FLATTEN,
    SCENE_COMMAND_HAND_BRING,
    SCENE_COMMAND_CLOTHS_HOLD,
    SCENE_COMMAND_RANDOM_SEED,
    SCENE_COMMAND_SOUND_BANK,
    SCENE_COMMAND_EFFECTS_END, // call effect_systems_end
    SCENE_COMMAND_EFFECT_SETTING,
    SCENE_COMMAND_PIECE_SHOWN,
    SCENE_COMMAND_ROW_CHOICE,
    SCENE_COMMAND_MAP_FRAME_FLIP,
    SCENE_COMMAND_MAP_MEMORY,
    SCENE_COMMAND_LIGHTING,
    SCENE_COMMAND_FOG,
    SCENE_COMMAND_MORPH_SCRIPT,
    SCENE_COMMAND_CHARACTER_ROUTINE,
    SCENE_COMMAND_MORPH_PULSE,
    SCENE_COMMAND_RUMBLE,
    SCENE_COMMAND_MUSIC_FADE,
    SCENE_COMMAND_CHARACTER_ITEMS,
    SCENE_COMMAND_HUNG_ITEMS_SHOWN,
    SCENE_COMMAND_MATERIAL_FADE,
    SCENE_COMMAND_MUSIC_HOLD,
    SCENE_COMMAND_PLACEMENTS_QUEUE,
    SCENE_COMMAND_PART_USED,
    SCENE_COMMAND_CAMERA_WAVES,
    SCENE_COMMAND_WIND,
    SCENE_COMMAND_UNIT_ROUTINE,
    SCENE_COMMAND_UNIT_GROUNDING,
    SCENE_COMMAND_UNIT_SCALE,
    SCENE_COMMAND_UNIT_POINT_SOUND,
    SCENE_COMMAND_CLOTH_NORMALS,
    SCENE_COMMAND_CLOTH_KEEP_ABOVE,
    SCENE_COMMAND_CLOTH_STIFFNESS,
    SCENE_COMMAND_SWINGS_KICK,
    SCENE_COMMAND_MUSIC,
    SCENE_COMMAND_SLOT_ITEMS,
    SCENE_COMMAND_SHADE_FADE,
    SCENE_COMMAND_DROP_CHANCE,
    SCENE_COMMAND_PLAYER_SLOT_BLOCKS, // call player_slot_blocks_set
    SCENE_COMMAND_DAMAGE_GUARD,
    SCENE_COMMAND_CHARACTER_POINTS,
    SCENE_COMMAND_CODES
};

// what SCENE_COMMAND_WAIT waits for
enum SceneWaitMode {
    SCENE_WAIT_STEPS, // a count of steps
    // the scene's wait clock to reach a count, and at least one step. the clock
    // starts with the scene, and again at SCENE_CLOCK_CLEAR_WAIT
    SCENE_WAIT_CLOCK,
    SCENE_WAIT_LOADS, // the load queue to empty, or scene_loads' files
    // wait for the requested action in a character's current move. an absent
    // character or a stand-in ends the wait immediately
    SCENE_WAIT_ACTION,
    // wait for PAD_START on port 0 regardless of the player's assigned pad
    SCENE_WAIT_PAD_START,
    // a press of PAD_A with PAD_BACK held, on the player's pad
    SCENE_WAIT_PAD_A_WITH_BACK,
    SCENE_WAIT_STAGE_FILES // a stage's files
};

// SCENE_WAIT_LOADS's operand to wait for the load queue. any other waits for
// scene_loads' files
#define SCENE_WAIT_LOAD_QUEUE 8

// clear the wait clock. any other operand resets the scene step counter,
// so scene_clock reads 1 on the next counted step
enum SceneClockClear { SCENE_CLOCK_CLEAR_WAIT };

// mark sections the player can skip or that depend on the text or voice
// language. the language tests include or exclude a single language by number.
// text uses language (game/boot.h) and voices use system_save.voice_language.
//
// a failed test skips past the next SCENE_MARK_LANGUAGE_END or
// SCENE_MARK_VOICE_END for that test. sections of the same type cannot nest
enum SceneMark {
    // PAD_START skips from here to the next SCENE_MARK_SKIP_TARGET, or to the
    // scene's end where none follows. it does so only in a scene seen before,
    // and not in MODE_ATTRACT (game/mode.h)
    SCENE_MARK_SKIPPABLE,
    // run the commands up to SCENE_MARK_SKIP_TARGET_END only after a skip
    SCENE_MARK_SKIP_TARGET,
    SCENE_MARK_SKIP_TARGET_END,
    SCENE_MARK_UNSKIPPABLE, // PAD_START skips nothing from here on
    SCENE_MARK_NOT_LANGUAGE_0, // a section for every text language but 0
    SCENE_MARK_NOT_LANGUAGE_1,
    SCENE_MARK_LANGUAGE_END,
    SCENE_MARK_NOT_VOICE_0, // a section for every voice language but 0
    SCENE_MARK_NOT_VOICE_1,
    SCENE_MARK_VOICE_END,
    SCENE_MARK_NOT_LANGUAGE_2,
    SCENE_MARK_NOT_LANGUAGE_3,
    SCENE_MARK_NOT_LANGUAGE_4,
    SCENE_MARK_NOT_LANGUAGE_5,
    SCENE_MARK_NOT_VOICE_2,
    SCENE_MARK_NOT_VOICE_3,
    SCENE_MARK_NOT_VOICE_4,
    SCENE_MARK_NOT_VOICE_5,
    SCENE_MARK_LANGUAGE_0, // a section for text language 0 alone
    SCENE_MARK_LANGUAGE_1,
    SCENE_MARK_LANGUAGE_2,
    SCENE_MARK_LANGUAGE_3,
    SCENE_MARK_LANGUAGE_4,
    SCENE_MARK_LANGUAGE_5,
    SCENE_MARK_VOICE_0, // a section for voice language 0 alone
    SCENE_MARK_VOICE_1, // by a shipped bug, for every voice language but 1
    SCENE_MARK_VOICE_2,
    SCENE_MARK_VOICE_3,
    SCENE_MARK_VOICE_4,
    SCENE_MARK_VOICE_5
};

// what SCENE_COMMAND_TASK does to its task. the last two don't fit in the
// command's byte, so only SCENE_TASK_END does anything
enum SceneTaskMode {
    SCENE_TASK_END,
    SCENE_TASK_RELEASE = 0x7fff, // clear TASK_HELD
    SCENE_TASK_HOLD = 0x8000 // set TASK_HELD, on a live task
};

enum SceneSnapshotMode {
    SCENE_SNAPSHOT_SAVE, // end the effects, and take the snapshot
    SCENE_SNAPSHOT_RESTORE, // end the effects, and put the snapshot back
    SCENE_SNAPSHOT_UNITS_REMOVE // remove every unit
};

// what SCENE_COMMAND_LOAD does. its value is a file, a stage, a scene, a unit's
// kind or an owner of blocks (file/block.h)
enum SceneLoadMode {
    // add a load to scene_loads, its files to load_list. nothing checks that
    // fewer than SCENE_LOADS are in use
    SCENE_LOAD_MODE_ADD,
    SCENE_LOAD_MODE_UNLOAD, // unload scene_loads' files of owner value
    SCENE_LOAD_MODE_CLEAR, // empty scene_loads and load_list
    SCENE_LOAD_MODE_PLACE, // scene_place_load of scene value
    // queue load_list for owner value near that owner's resident files
    SCENE_LOAD_MODE_QUEUE_NEAR,
    // keep the blocks of scene_loads' files of owner value
    SCENE_LOAD_MODE_KEEP,
    SCENE_LOAD_MODE_UNKEEP, // let those blocks go
    SCENE_LOAD_MODE_PLACEMENTS, // stage_placements_queue of stage value
    SCENE_LOAD_MODE_STAGE_RELEASE // stage_files_release of stage value
};

enum SceneTintFadeKind {
    SCENE_TINT_FADE_STOP, // stop every tint
    SCENE_TINT_FADE_TO_BLACK,
    SCENE_TINT_FADE_FROM_BLACK,
    SCENE_TINT_FADE_TO_WHITE,
    SCENE_TINT_FADE_FROM_WHITE
};

enum SceneOverlayKind {
    SCENE_OVERLAY_FADE_OUT,
    SCENE_OVERLAY_STOP,
    SCENE_OVERLAY_ZOOM_CENTRE, // start it zoomed about the screen's centre
    SCENE_OVERLAY_ZOOM_POINT, // start it zoomed about the command's point
    SCENE_OVERLAY_SHIFT // shift by the specified direction and distance
};

enum SceneSoundKind {
    SCENE_SOUND_CHANNEL, // start a sound, or stop every channel
    SCENE_SOUND_STREAM, // start a sound, or end the stream sounds
    SCENE_SOUND_MUSIC, // play music, or stop it
    SCENE_SOUND_STOP_ALL // stop every sound
};

// _RESERVE modes use the command's reserve for this stage. other modes
// read the reserve from the map file
enum ScenePlaceMode {
    SCENE_PLACE_PRELOAD, // make them the preload request
    SCENE_PLACE_SWITCH, // switch to them at once, by map_switch_for_scene
    SCENE_PLACE_PRELOAD_RESERVE,
    SCENE_PLACE_SWITCH_RESERVE
};

// the contact passes SCENE_COMMAND_CONTACT turns on or off
enum SceneContactPass {
    SCENE_CONTACT_ALL, // all three
    SCENE_CONTACT_STRIKE,
    SCENE_CONTACT_PUSH,
    SCENE_CONTACT_SETTLE
};

// what SCENE_COMMAND_SOUND_SPACE sets. a distance below 0 sets the default
enum SceneSoundSpace {
    SCENE_SOUND_SPACE_RESET, // both distances and the reverb to defaults
    SCENE_SOUND_SPACE_MIN_DISTANCE,
    SCENE_SOUND_SPACE_MAX_DISTANCE,
    SCENE_SOUND_SPACE_REVERB
};

// what SCENE_COMMAND_RANDOM_SEED seeds rand with. any other value seeds it with
// a new random number. all but SCENE_SEED_KEPT also keep a new random number
// for the next SCENE_SEED_KEPT
enum SceneRandomSeed {
    SCENE_SEED_GIVEN, // the command's seed, or the time for one below 0
    SCENE_SEED_KEPT // the number kept last
};

// the setting SCENE_COMMAND_EFFECT_SETTING changes, each for one of
// effect/request.h's EFFECT_SETTINGS_ groups
enum SceneEffectSetting {
    SCENE_EFFECT_SETTING_SOUND,
    SCENE_EFFECT_SETTING_DECALS_AGE,
    SCENE_EFFECT_SETTING_SYURI_COPIES_ON
};

// what SCENE_COMMAND_ROW_CHOICE chooses a row for
enum SceneRowChoice {
    SCENE_ROW_CHOICE_KIND, // a unit's kind
    SCENE_ROW_CHOICE_STAGE,
    SCENE_ROW_CHOICES_CLEAR // nothing: it frees every choice
};

enum SceneCharacterItemsMode {
    // finish every item unit, not only the character's, as
    // ITEM_FINISH_UNKEPT_AND_EQUIP says (item/unit.h)
    SCENE_CHARACTER_ITEMS_FINISH,
    SCENE_CHARACTER_ITEMS_SHOWN, // show or hide the character's slot items
    SCENE_CHARACTER_ITEMS_EQUIP // equip the character's items
};

// the flag SCENE_COMMAND_MUSIC_HOLD sets to hold off the map's music after the
// scene. any other value sets none
enum SceneMusicHold {
    SCENE_MUSIC_HOLD_OVERRIDING = 1, // music_overriding
    SCENE_MUSIC_HOLD_EVENT // event_music_held
};

// what SCENE_COMMAND_MUSIC does with event_music and music_override
// (game/requests.h)
enum SceneMusicMode {
    SCENE_MUSIC_EVENT_RELEASE, // let go of event_music
    // make the command's music event_music, and play it unless an override is
    // on. MUSIC_NONE fades up the music that plays
    SCENE_MUSIC_EVENT,
    SCENE_MUSIC_OVERRIDE_END,
    SCENE_MUSIC_OVERRIDE_START // play the command's music over event_music
};

enum SceneShadeFadeMode {
    SCENE_SHADE_FADE_START, // start a fade, and count it
    SCENE_SHADE_FADE_END, // count a fade as ended, and start none
    SCENE_SHADE_FADE_START_UNCOUNTED
};

// what SCENE_COMMAND_DROP_CHANCE gives a chance to drop
enum SceneDropChance {
    SCENE_DROP_CHANCE_POINTS = 5,
    SCENE_DROP_CHANCE_HEALTH,
    SCENE_DROP_CHANCE_MONEY
};

struct SceneCommandSize {
    unsigned short code;
    unsigned short size; // in bytes
};

extern struct SceneCommandSize scene_command_sizes[SCENE_COMMAND_CODES + 1];

#endif
