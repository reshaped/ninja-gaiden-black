// map actions start with an opcode followed by one word per operand. operands
// follow handler parameter order unless noted. the interpreter supplies the
// timing mode, held unit and template
#ifndef EVENT_ACTION_CODES_H
#define EVENT_ACTION_CODES_H

// template actions normally succeed without changes on an empty template
enum EventActionCode {
    // set the deadline in steps since the event conditions passed
    EVENT_ACTION_TIME = 0x82000057,
    // fixed, scale, time. unless fixed, add scale per completed run. an endless
    // event can wrap runs_done below zero, making the unsigned deadline huge
    EVENT_ACTION_TIME_BY_RUNS = 0x82000058,
    EVENT_ACTION_HOLD_SELECTED = 0x82000059,
    EVENT_ACTION_HOLD_COPY_OF_LAST = 0x8200005a,
    // must be the first hold. a previous hold with listed units can cause
    // an infinite loop. repeating this opcode also overruns the unit list
    EVENT_ACTION_HOLD_BY_KEYS = 0x8200005b,
    EVENT_ACTION_HOLD_BY_FAMILY_KIND = 0x8200005c,
    EVENT_ACTION_HOLD_BY_FAMILY = 0x8200005d,
    EVENT_ACTION_HOLD_BY_TAG = 0x8200005e,
    EVENT_ACTION_KEEP_IF_MOVE = 0x8200005f,
    EVENT_ACTION_KEEP_IF_SIDE = 0x82000060,
    EVENT_ACTION_KEEP_IF_HANGING = 0x82000061,
    EVENT_ACTION_KEEP_IF_HANGING_FROM = 0x82000062,
    EVENT_ACTION_TEMPLATE_TAG_SET = 0x82000063,
    EVENT_ACTION_TEMPLATE_COLORING_SET = 0x82000064,
    EVENT_ACTION_TEMPLATE_SIDE_SET = 0x82000065,
    EVENT_ACTION_TEMPLATE_PLACE_AT = 0x82000066,
    EVENT_ACTION_TEMPLATE_PLACE_AT_LISTED = 0x82000067,
    EVENT_ACTION_TEMPLATE_PLACE_BY_UNIT = 0x82000068,
    EVENT_ACTION_TEMPLATE_PLACE_ON_UNIT = 0x82000069,
    EVENT_ACTION_POINTS_FREE_ALL = 0x8200006a,
    EVENT_ACTION_TEMPLATE_PLACE_PICK = 0x8200006b,
    EVENT_ACTION_POSES_FREE_ALL = 0x8200006c,
    EVENT_ACTION_TEMPLATE_POSE_PICK = 0x8200006d,
    EVENT_ACTION_TEMPLATE_TURN = 0x8200006e,
    EVENT_ACTION_TEMPLATE_TURN_LISTED = 0x8200006f,
    EVENT_ACTION_TEMPLATE_FACE_UNIT = 0x82000070,
    EVENT_ACTION_TEMPLATE_TURN_BY_UNIT = 0x82000071,
    EVENT_ACTION_TEMPLATE_FACE_POINT = 0x82000072,
    // for a character the operand is a slot, and start_move takes it with
    // UNIT_START_SLOT set (unit/unit.h)
    EVENT_ACTION_TEMPLATE_START_MOVE_SET = 0x82000073,
    EVENT_ACTION_TEMPLATE_INFO_BYTE_SET = 0x82000074,
    // it takes an item, kept for the template's unit
    EVENT_ACTION_LEFT_ITEM_KEEP = 0x82000075,
    // the slot takes the item's stand-in (unit_kind_remap, unit/lookup.h)
    EVENT_ACTION_TEMPLATE_SLOT_ITEM_SET = 0x82000076,
    // not done for an object or an item
    EVENT_ACTION_TEMPLATE_INFO_DECISION_BYTE_SET = 0x82000077,
    EVENT_ACTION_HELD_STATE_ENABLED_SET = 0x82000078,
    EVENT_ACTION_TEMPLATE_GROUP_SET = 0x82000079,
    // leave the template in no AI group. not done for an object or an item
    EVENT_ACTION_TEMPLATE_GROUP_CLEAR = 0x8200007a,
    EVENT_ACTION_TEMPLATE_HEALTH_TAKE = 0x8200007b,
    EVENT_ACTION_TEMPLATE_HEALTH_WORD_TAKE = 0x8200007c,
    // force damage through invulnerability. even ACTION_WAIT disables revival
    // for a player with zero health when template_apply runs
    EVENT_ACTION_TEMPLATE_HEALTH_TAKE_ALWAYS = 0x8200007d,
    EVENT_ACTION_TEMPLATE_HEALTH_WORD_TAKE_ALWAYS = 0x8200007e,
    EVENT_ACTION_TEMPLATE_HEALTH_ADD = 0x8200007f,
    EVENT_ACTION_TEMPLATE_POINTS_ADD = 0x82000080,
    EVENT_ACTION_TEMPLATE_INVULNERABLE_STEPS_RAISE = 0x82000081,
    EVENT_ACTION_KIND_ROW_CHOICE_SET = 0x82000082,
    // apply a signed inventory delta to the remapped item
    EVENT_ACTION_INVENTORY_ADD = 0x82000083,
    // it sets shown to 0 or 1. the template's sounds and effects follow it
    EVENT_ACTION_TEMPLATE_SHOWN_SET = 0x82000084,
    EVENT_ACTION_SAVED_UNIT_NOT_PLACED_SET = 0x82000085,
    EVENT_ACTION_SAVED_UNIT_MOVE_SET = 0x82000086,
    EVENT_ACTION_SAVED_UNIT_PLACE_SET = 0x82000087,
    // create in a free slot or remove the held unit at the end of this pass.
    // the flags persist for later passes over the group
    EVENT_ACTION_TEMPLATE_CREATE = 0x82000088,
    EVENT_ACTION_HELD_REMOVE = 0x82000089,
    EVENT_ACTION_TEMPLATE_ROOM_SET = 0x8200008a,
    // it acts on the held unit, or on the player where none is held
    EVENT_ACTION_UNIT_ITEMS_EQUIP = 0x8200008b,
    // attach the held unit to (family, kind, number, part). retry on failure
    EVENT_ACTION_HELD_HANG = 0x8200008c,
    EVENT_ACTION_FOE_UNITS_REMOVE = 0x8200008d,
    // make saved_game's charge and charge_steps 0. it has no operand
    EVENT_ACTION_CHARGE_CLEAR = 0x8200008e,
    EVENT_ACTION_PLAYER_HEALTH_MAX_RAISE = 0x8200008f,
    EVENT_ACTION_PLAYER_POINTS_MAX_RAISE = 0x82000090,
    EVENT_ACTION_HELD_DROP = 0x82000091,
    EVENT_ACTION_DROPS_AT = 0x82000092,
    EVENT_ACTION_PLAYER_DROPS_AT = 0x82000093,
    EVENT_ACTION_HELD_DROPS = 0x82000094,
    EVENT_ACTION_HELD_DROPS_SCALED = 0x82000095,
    EVENT_ACTION_DROPS_HOME = 0x82000096,
    // it takes the money, the health and the points to give the player
    EVENT_ACTION_PLAYER_PICKUPS_GIVE = 0x82000097,
    EVENT_ACTION_PLAYER_PICKUPS_ADD = 0x82000098,
    EVENT_ACTION_HELD_REWARDS_GIVE = 0x82000099,
    EVENT_ACTION_DROPS_CLEAR = 0x8200009a,
    // EVENT_ACTION_LEVEL_START_REQUEST for LEVEL_NONE. it takes only the
    // operands after the level
    EVENT_ACTION_LEVEL_START_REQUEST_LEVEL_NONE = 0x8200009b,
    EVENT_ACTION_LEVEL_START_REQUEST = 0x8200009c,
    // ask for the level's end, unless it is ending or has ended
    EVENT_ACTION_LEVEL_END_REQUEST = 0x8200009d,
    EVENT_ACTION_LEVEL_COUNT_RAISE = 0x8200009e,
    // these two act on the held unit, whose index isn't an operand
    EVENT_ACTION_OBJECT_MOVE_TO = 0x8200009f,
    EVENT_ACTION_ITEM_SEND_TOWARD = 0x820000a0,
    EVENT_ACTION_PLAYER_POSE_KEEP = 0x820000a1,
    EVENT_ACTION_PLAYER_POSE_RESTORE = 0x820000a2,
    // group and setup index in the current map frame. ignore GROUP_NO_ID
    EVENT_ACTION_GROUP_SETUP_TAKE = 0x820000a3,
    EVENT_ACTION_GROUP_RELEASE = 0x820000a4,
    EVENT_ACTION_GROUP_VARIABLE_SET = 0x820000a5,
    // resume a stopped AI group. GROUP_NO_ID has no effect
    EVENT_ACTION_GROUP_RESUME = 0x820000a6,
    EVENT_ACTION_PLACEMENT_WORDS_REPLACE = 0x820000a7,
    EVENT_ACTION_STAGE_PIECES_KIND_SET = 0x820000a8,
    EVENT_ACTION_STAGE_PIECE_SHOWN_SET = 0x820000a9,
    EVENT_ACTION_STAGE_SIGNAL_RAISE = 0x820000aa,
    EVENT_ACTION_STAGE_SIGNAL_CLEAR = 0x820000ab,
    EVENT_ACTION_LIGHTING_MOVE_START = 0x820000ac,
    // group, sibling index and duration followed by a path through
    // LIGHT_PATH_END
    EVENT_ACTION_LIGHT_FADES_START = 0x820000ad,
    EVENT_ACTION_FOG_CHANGE_ASK = 0x820000ae,
    EVENT_ACTION_DIRECTION_SET = 0x820000af,
    EVENT_ACTION_SHADOW_DIRECTION_AIM = 0x820000b0,
    EVENT_ACTION_SHADOW_FADE = 0x820000b1,
    // end the focus buffer's shadow fade, and show the shadow at its darkest
    EVENT_ACTION_SHADOW_FADE_END = 0x820000b2,
    EVENT_ACTION_CAMERA_WATER_LIGHTING_SET = 0x820000b3,
    EVENT_ACTION_CAMERA_WATER_FOGS_SET = 0x820000b4,
    EVENT_ACTION_LINE_DRAW = 0x820000b5,
    // it takes the steps. the dissolve ends at an alpha of 0
    EVENT_ACTION_SCREEN_DISSOLVE_START = 0x820000b6,
    EVENT_ACTION_SCREEN_OVERLAY_CENTRED = 0x820000b7,
    EVENT_ACTION_SCREEN_OVERLAY_AT = 0x820000b8,
    EVENT_ACTION_SCREEN_OVERLAY_SHIFTED = 0x820000b9,
    EVENT_ACTION_SCREEN_OVERLAY_FADE_OUT = 0x820000ba,
    EVENT_ACTION_SCREEN_OVERLAY_RESET = 0x820000bb,
    // duration in steps (0 selects 240) and easing flag. the tint holds until
    // another fade of the same colour or an explicit stop
    EVENT_ACTION_FADE_FROM_BLACK = 0x820000bc,
    EVENT_ACTION_FADE_TO_BLACK = 0x820000bd,
    EVENT_ACTION_FADE_FROM_WHITE = 0x820000be,
    EVENT_ACTION_FADE_TO_WHITE = 0x820000bf,
    EVENT_ACTION_SCREEN_TINTS_STOP = 0x820000c0,
    // end the screen's spin. it has no operand
    EVENT_ACTION_SCREEN_SPIN_END = 0x820000c1,
    // zero stops the spin. any other value restarts it
    EVENT_ACTION_SCREEN_SPIN_REQUEST = 0x820000c2,
    EVENT_ACTION_ROOM_LINK = 0x820000c3,
    // add, room. add = 0 removes the room from reach_override
    EVENT_ACTION_REACH_OVERRIDE_ROOM = 0x820000c4,
    EVENT_ACTION_REACH_OVERRIDE_CLEAR = 0x820000c5,
    // volume index and kind. index must be below VOLUMES. skip VOLUME_FREE
    EVENT_ACTION_VOLUME_KIND_SET = 0x820000c6,
    EVENT_ACTION_STREAM_TESTS_SET = 0x820000c7,
    EVENT_ACTION_LINKED_FILES_LOAD = 0x820000c8,
    EVENT_ACTION_LINKED_FILES_RELEASE = 0x820000c9,
    EVENT_ACTION_OTHER_MAP_LOAD = 0x820000ca,
    EVENT_ACTION_STAGE_FILES_LOAD = 0x820000cb,
    EVENT_ACTION_STAGE_FILES_LOAD_OTHER = 0x820000cc,
    // unload a stage's files, kept or not, and end the stage
    EVENT_ACTION_STAGE_END = 0x820000cd,
    // not done where script_stages is full (map/stream.h)
    EVENT_ACTION_SCRIPT_STAGES_ADD = 0x820000ce,
    EVENT_ACTION_SCRIPT_STAGES_REMOVE = 0x820000cf,
    EVENT_ACTION_SCRIPT_STAGES_CLEAR = 0x820000d0,
    EVENT_ACTION_SCENE_FILES_LOAD = 0x820000d1,
    // unload a scene's files, kept or not
    EVENT_ACTION_SCENE_FILES_RELEASE = 0x820000d2,
    // it sets large_slot_map_image. MAP_PICTURES or more changes nothing
    EVENT_ACTION_MAP_IMAGE_SET = 0x820000d3,
    // it takes a scene, then three operands that nothing reads
    EVENT_ACTION_SCENE_PENDING_SET = 0x820000d4,
    EVENT_ACTION_MOVIE_PLAY = 0x820000d5,
    // it takes an event's index and its new state
    EVENT_ACTION_EVENT_STATE_SET = 0x820000d6,
    // it takes an event's index, and makes that event's runs_done 0
    EVENT_ACTION_EVENT_RUNS_RESET = 0x820000d7,
    // pause or resume camera areas. neither command takes operands
    EVENT_ACTION_CAMERA_AREAS_RESUME = 0x820000d8,
    EVENT_ACTION_CAMERA_AREAS_PAUSE = 0x820000d9,
    EVENT_ACTION_CAMERA_FOLLOW = 0x820000da,
    EVENT_ACTION_CAMERA_TARGET_EYE = 0x820000db,
    EVENT_ACTION_CAMERA_TARGET_EYE_TARGET = 0x820000dc,
    EVENT_ACTION_CAMERA_TARGET_EYE_ORBIT = 0x820000dd,
    EVENT_ACTION_CAMERA_TARGET_EYE_WIDTH = 0x820000de,
    // the two angles are floats here, in degrees
    EVENT_ACTION_CAMERA_TARGET_ORBIT = 0x820000df,
    EVENT_ACTION_CAMERA_TARGET_PATH = 0x820000e0,
    EVENT_ACTION_CAMERA_TARGET_PATH_POINTS = 0x820000e1,
    EVENT_ACTION_CAMERA_TARGET_PATH_WIDTH = 0x820000e2,
    EVENT_ACTION_CAMERA_TARGET_SUBJECT_SPACE = 0x820000e3,
    EVENT_ACTION_CAMERA_TARGET_UNIT_SPACE = 0x820000e4,
    EVENT_ACTION_CAMERA_TARGET_CROWD = 0x820000e5,
    EVENT_ACTION_CAMERA_TARGET_PATH_CROWD = 0x820000e6,
    EVENT_ACTION_CAMERA_SLACK_SET = 0x820000e7,
    EVENT_ACTION_RYU_REQUEST_SCRIPT_ALLOWED_SET = 0x820000e8,
    // not done for an object or an item
    EVENT_ACTION_TEMPLATE_REQUEST_SCRIPT_ALLOWED_SET = 0x820000e9,
    EVENT_ACTION_CAMERA_SUBJECT_SET = 0x820000ea,
    EVENT_ACTION_CAMERA_SUBJECT_RESET = 0x820000eb,
    EVENT_ACTION_CAMERA_PROGRAM_RUN = 0x820000ec,
    EVENT_ACTION_CAMERA_PROGRAM_RUN_EXIT = 0x820000ed,
    EVENT_ACTION_CAMERA_SCRIPT_EXIT_SET = 0x820000ee,
    EVENT_ACTION_CAMERA_SCRIPT_RUN = 0x820000ef,
    // it takes a shake, for the current rig
    EVENT_ACTION_CAMERA_SHAKE = 0x820000f0,
    EVENT_ACTION_CAMERA_SHAKE_AT = 0x820000f1,
    EVENT_ACTION_CAMERA_WAVES_SET = 0x820000f2,
    EVENT_ACTION_CAMERA_WAVES_STOP = 0x820000f3,
    EVENT_ACTION_MUSIC_FADE_UP = 0x820000f4,
    EVENT_ACTION_MUSIC_FADE_DOWN = 0x820000f5,
    // have the region the player stands in ask for its music again
    EVENT_ACTION_MUSIC_AREAS_RESET = 0x820000f6,
    EVENT_ACTION_MUSIC_SET_FADING_IN = 0x820000f7,
    EVENT_ACTION_MUSIC_SET = 0x820000f8,
    // it calls event_music_release
    EVENT_ACTION_MUSIC_RELEASE = 0x820000f9,
    EVENT_ACTION_MUSIC_OVERRIDE_START = 0x820000fa,
    EVENT_ACTION_MUSIC_OVERRIDE_END = 0x820000fb,
    EVENT_ACTION_MUSIC_FADE_TO = 0x820000fc,
    EVENT_ACTION_SOUND_PLAY = 0x820000fd,
    // it takes a sound, then the four words of its place, a Vector
    EVENT_ACTION_SOUND_PLAY_AT = 0x820000fe,
    EVENT_ACTION_SOUND_PLAY_ON_UNIT = 0x820000ff,
    EVENT_ACTION_SOUND_PLAY_FADING_UP = 0x82000100,
    // sound and voice language. play only for the selected language
    EVENT_ACTION_VOICE_PLAY = 0x82000101,
    EVENT_ACTION_SOUND_FADE_OUT = 0x82000102,
    // fade one sound or CHANNELS_ALL to silence without stopping playback
    EVENT_ACTION_SOUND_FADE_DOWN = 0x82000103,
    // these three act on CHANNELS_ALL
    EVENT_ACTION_CHANNELS_STOP = 0x82000104,
    EVENT_ACTION_CHANNELS_PAUSE = 0x82000105,
    EVENT_ACTION_CHANNELS_RESUME = 0x82000106,
    // update water_reverb_above for all presets except WATER_REVERB_UNDER
    EVENT_ACTION_REVERB_SET = 0x82000107,
    EVENT_ACTION_CHANNELS_FILTER_SET = 0x82000108,
    // it takes a kind and a priority, for the player's pad
    EVENT_ACTION_RUMBLE = 0x82000109,
    EVENT_ACTION_PLAYER_CONTROL_ON = 0x8200010a,
    EVENT_ACTION_PLAYER_PAD_ACTION_ENABLE = 0x8200010b,
    EVENT_ACTION_PLAYER_CONTROL_OFF = 0x8200010c,
    EVENT_ACTION_PLAYER_PAD_ACTION_DISABLE = 0x8200010d,
    EVENT_ACTION_PLAYER_CONTROL_OFF_KEEPING_ITEMS = 0x8200010e,
    // an action that takes a text takes its offset, as its last operand
    EVENT_ACTION_TEXT_DRAW = 0x8200010f,
    EVENT_ACTION_TEXT_DRAW_ANCHORED = 0x82000110,
    EVENT_ACTION_TEXT_BOX_OPEN = 0x82000111,
    EVENT_ACTION_TEXT_BOX_OPEN_NOT_HOLDING = 0x82000112,
    EVENT_ACTION_TEXT_BOX_REVEAL = 0x82000113,
    // it acts on MAIN_BOX, and has no operand
    EVENT_ACTION_TEXT_BOX_TWEENS_FINISH = 0x82000114,
    // close MAIN_BOX and both message windows
    EVENT_ACTION_TEXT_BOX_CLOSE = 0x82000115,
    // what EVENT_ACTION_CAPTION_OPEN does outside PLAY_MODE_CHAPTER_ROW
    EVENT_ACTION_CAPTION_OPEN_PLAIN = 0x82000116,
    EVENT_ACTION_TEXT_BOX_OPEN_FADED = 0x82000117,
    // it sets player_files_pending to a player set (map/play.h)
    EVENT_ACTION_PLAYER_FILES_REQUEST = 0x82000118,
    // kind, number and take flag. applies to UNIT_WHOLE
    EVENT_ACTION_UNIT_BAR_SET_WHOLE = 0x82000119,
    // kind, number, part and take flag
    EVENT_ACTION_UNIT_BAR_SET = 0x8200011a,
    // it sets event_entry_selected. EVENT_ENTRY_NONE also makes
    // model_camera_settings_index 0
    EVENT_ACTION_ENTRY_SELECT = 0x8200011b,
    EVENT_ACTION_MODEL_CAMERA_SETTINGS_SELECT = 0x8200011c,
    // it sets hud_shown. any value but 1 also resets the corner icons
    EVENT_ACTION_HUD_SHOWN_SET = 0x8200011d,
    EVENT_ACTION_SPRITE_119_DRAW = 0x8200011e,
    EVENT_ACTION_ITEM_ANNOUNCE = 0x8200011f,
    EVENT_ACTION_PUZZLE_REQUEST = 0x82000120,
    // a map request sets map_request to the MAP_REQUEST_ in its name, and
    // map_request_value to its operand
    EVENT_ACTION_MAP_REQUEST_SHOP = 0x82000121,
    // its operand goes to saved_game.card_title, not to map_request_value
    EVENT_ACTION_MAP_REQUEST_TITLE = 0x82000122,
    // EVENT_ACTION_SAVE_REQUEST with a start_slot of PLAYER_START_SLOT_NONE,
    // which isn't an operand. both save the running event's index
    EVENT_ACTION_SAVE_REQUEST_NO_START_SLOT = 0x82000123,
    EVENT_ACTION_SAVE_REQUEST = 0x82000124,
    EVENT_ACTION_CHAPTER_SCREEN_SHOW = 0x82000125,
    EVENT_ACTION_RESULTS_SHOW = 0x82000126,
    EVENT_ACTION_MAP_REQUEST_MAP_ITEM = 0x82000127,
    // row, column and value in saved_game.map_marks. skip out-of-range values
    EVENT_ACTION_MAP_MARK_SET = 0x82000128,
    // an offset of 0 opens nothing
    EVENT_ACTION_PROMPT_OPEN = 0x82000129,
    EVENT_ACTION_PROMPT_FADE_OUT = 0x8200012a,
    // an offset of 0 shows nothing
    EVENT_ACTION_PROMPT_SHOW = 0x8200012b,
    EVENT_ACTION_MAP_REQUEST_DESCRIBED_ITEM = 0x8200012c,
    // zero stops the load cover. retry while an earlier request is pending
    EVENT_ACTION_LOAD_COVER_REQUEST = 0x8200012d,
    EVENT_ACTION_MARK_BOX_LIST_SET = 0x8200012e,
    EVENT_ACTION_MAP_REQUEST_SAVE = 0x8200012f,
    EVENT_ACTION_PLAY_REQUEST = 0x82000130,
    EVENT_ACTION_PAD_BUTTON_WAIT = 0x82000131,
    // MENU_HOLD_ADD increments menus_out. other values decrement it down to
    // zero
    EVENT_ACTION_MENUS_OUT_COUNT = 0x82000132,
    EVENT_ACTION_DATA_IDS_SUM_SET = 0x82000133,
    EVENT_ACTION_UNITS_ROOMS_ASSIGN = 0x82000134,
    // event flag index and value. index 0xff overwrites level_states[0]
    EVENT_ACTION_EVENT_FLAG_SET = 0x82000135,
    // dim a card title. the index must be below CARD_TITLES
    EVENT_ACTION_CARD_TITLE_DIM = 0x82000136,
    EVENT_ACTION_CHAPTER_ADVANCE = 0x82000137,
    EVENT_ACTION_CHAPTER_CURRENT_SET = 0x82000138,
    // skip one word. a pending group cannot finish with this action
    // in it. a group already marked done stays done
    EVENT_ACTION_BLOCK_GROUP = 0x82000139,
    // request a preload by link key on behalf of this event
    EVENT_ACTION_PRELOAD_REQUEST_FIND = 0x8200013a,
    // retry if the link key is missing or leads to the current map
    EVENT_ACTION_EXIT_LINK_FIND = 0x8200013b,
    // ignore the operands and wait only for the scheduled time
    EVENT_ACTION_SKIP_SEVEN_WORDS = 0x8200013c,
    EVENT_ACTION_SCREEN_SHADE_START = 0x8200013d,
    // only REQUEST_MAP_CLEAR sets PLAY_REQUEST_CLEARED
    EVENT_ACTION_MAP_CLEARED = 0x8200013e,
    EVENT_ACTION_CAPTION_OPEN = 0x8200013f,
    EVENT_ACTION_DROPS_COLLECT_ALL = 0x82000140,
    EVENT_ACTION_ITEM_GIVE = 0x82000141
};

#endif
