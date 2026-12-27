// the saved game: one play's state, which a save game holds whole
#ifndef SAVE_SAVED_GAME_H
#define SAVE_SAVED_GAME_H
#include <xonline.h>
#include "character/info.h"
#include "file/block.h"
#include "game/level.h"
#include "game/saved_game.h"
#include "game/world.h"
#include "item/inventory.h"
#include "map/memory.h"
#include "map/stream.h"
#include "math/matrix.h"
#include "save/system_save.h"
#include "unit/saved.h"

// system_save keeps progress only in PLAY_MODE_STORY and PLAY_MODE_MISSION
#define PLAY_MODE_NONE 0
#define PLAY_MODE_STORY 1
#define PLAY_MODE_CHAPTER_ROW 2 // nothing sets it
#define PLAY_MODE_MISSION 3
// no writer. retry enters MODE_MISSION_PLAY, but progress_mission_cleared
// records scores only for PLAY_MODE_MISSION
#define PLAY_MODE_MISSION_ALT 4

// SavedGame.level_state. for one step after a level ends, it is the request
// that ended it, LEVEL_REQUEST_END or LEVEL_REQUEST_END_COUNTED
// (game/level.h)
#define LEVEL_STATE_NONE 0
#define LEVEL_STATE_STARTED 1 // the level's first step
#define LEVEL_STATE_RUNNING 2

#define CHAPTER_ROW_NONE 0xff
#define ROW_POSITION_NONE 0xff
#define SAVED_GAME_NO_SLOT 0xff
#define PLAYER_SET_NONE 0xff

#define KEPT_BLOCKS 64
#define LEVEL_DEFEAT_KINDS 4
#define LEVEL_DEFEAT_KIND_FREE 0xffff
#define AIR_FULL 100
#define ANNOUNCED_ITEMS 128
#define CARD_TITLES 64
#define EVENT_FLAGS 255
#define PROXIMITY_LEVEL_FULL 255

// map_marks has a row for each of the MAP_PICTURES (menu/map_view.h)
#define MAP_MARK_ROWS 52
#define MAP_MARK_COLUMNS 24
#define MAP_MARK_VALUES 4 // the values a mark can take, from 0

// accepting the lower difficulty stores this value in install_list.
// it selects a save picture but falls outside install_extra_step's range
#define EASIER_PLAY_INSTALL_LIST 0x32

// player_state_save_with_map keeps the map in the fields named kept_, in
// player_stage and in install_list. player_state_save keeps the player in the
// other fields named player_, but not in player_set or player_set_chosen
struct SavedGame {
    Matrix player_matrix;
    Vector player_position;
    // indexed by a map's place in the data file's list of maps
    MapMemory map_memories[MAP_MEMORIES];
    SavedUnitList saved_units[SAVED_UNIT_LISTS];
    SavedUnitPlaceList saved_unit_places[SAVED_UNIT_PLACE_LISTS];
    ShopStockState shop_stock[SHOP_STOCKS];
    InventoryEntry inventory[INVENTORY_ENTRIES];
    // the steps of the level in progress with the player in control. fewer
    // than level_step_limit earn a time bonus
    unsigned int level_steps;
    unsigned int level_step_limit;
    // how far chapter_counts.defeats has risen since the level started
    int level_defeats;
    // streak hits still awaiting a bonus from streak_bonus_take
    int level_streak_hits;
    // the character kinds tally_defeat_kind_keep has kept for the level, or
    // LEVEL_DEFEAT_KIND_FREE
    unsigned short level_defeat_kinds[LEVEL_DEFEAT_KINDS];
    unsigned char level_state; // a LEVEL_STATE_ or a LEVEL_REQUEST_
    char pad_164a9[3];
    ResultCounts chapter_counts;
    ResultCounts game_counts;
    KeptBlock kept_blocks[KEPT_BLOCKS];
    // first file block of the item in each player slot, or null. slots 0
    // through 2 provide the motion key sets starting at MOTION_SLOT_FIRST
    // (motion/motion.h)
    unsigned short ***slot_blocks[CHARACTER_SLOTS];
    char unk_165fc[4];
    int unk_16600[4]; // only ever 0
    XUID online_xuid; // the user who started play of an online level
    unsigned int story_chapter;
    // score_add holds it to SCORE_MOST (game/score.h), but
    // score_scale_by_difficulty doesn't
    unsigned int score;
    int score_at_stage_start;
    // elapsed steps, including movies. each task_yield wait counts as one step
    // regardless of duration
    unsigned int play_time;
    int unk_1662c; // only ever 0. nothing reads it
    int money;
    unsigned int reward_tokens;
    int whole_game_score; // the score when the whole game was first ranked
    int unk_1663c; // only ever 0. nothing reads it
    int shade_preset; // the preset of screen_shade's map_fade
    int reverb; // the sound's reverb_preset (sound/play.h)
    unsigned short player_health_max_total;
    unsigned short player_health_total;
    unsigned short player_health_max[HEALTH_WORDS];
    unsigned short player_health[HEALTH_WORDS];
    unsigned short player_points_max;
    unsigned short player_points;
    unsigned short player_stage;
    unsigned short unk_16672[4]; // set to 0xffff. nothing reads them
    unsigned short player_slot_items[CHARACTER_SLOTS];
    unsigned short slot_item_levels[CHARACTER_SLOTS]; // nothing reads them
    // the two _before entries hold values from one and two steps ago
    unsigned short combo_hits; // the hits of the player's streak
    unsigned short combo_hits_before[2];
    // the player's air, 0 to AIR_FULL. it falls in MOVE_CLASS_UNDERWATER, and
    // once it is 0 the player's health falls instead. it rises in
    // MOVE_CLASS_AFLOAT. in any other move class, or while the inventory
    // holds an item of ITEM_USE_AIR, it is full
    unsigned short air;
    // ACTION_CHARGE uses one counter for both levels. the weapon in slot
    // 0 caps the charge. leaving the action resets both fields
    unsigned short charge;
    unsigned short charge_steps;
    // cumulative charge_steps thresholds for the two increases in charge. an
    // ITEM_USE_CHARGE_RATE item divides both thresholds by its rate
    unsigned short charge_first_steps;
    unsigned short charge_second_steps;
    unsigned short charge_before[2];
    // the items announced, as unit_kind_remap gives them, then ITEM_NONE
    unsigned short announced_items[ANNOUNCED_ITEMS];
    // extra archive list for resume, EASIER_PLAY_INSTALL_LIST or
    // INSTALL_LIST_NONE. the low byte becomes SaveSummary.kind
    unsigned short install_list;
    // the move the player starts in as play resumes, or MOVE_NONE
    unsigned short player_start_move;
    // area_stages, in map/stream.h
    unsigned short kept_area_stages[AREA_STAGES];
    short player_color_set; // the player's Unit.coloring
    unsigned short lighting; // the set the last lighting change ended at
    short fog; // the fog the last fog change ended at
    char user_name[XONLINE_GAMERTAG_SIZE]; // the name of online_xuid's user
    char summary_title[64]; // copied to the save's SaveSummary.title
    unsigned char tournament;
    unsigned char player_kept; // 1 once play can resume from what is kept
    unsigned char no_revive; // 1 once the player is dead past reviving
    unsigned char difficulty; // below DIFFICULTIES
    unsigned char kept_chapter; // chapter, in map/link.h
    char kept_chapter_current; // chapter_current, in game/chapter.h
    // index into chapter_rows in PLAY_MODE_CHAPTER_ROW, chapter_maps in
    // the other mission modes. PLAY_MODE_MISSION uses the same index for
    // mission scores. MODE_PLAY uses CHAPTER_NONE
    unsigned char chapter;
    // the row of chapter_rows in play in PLAY_MODE_CHAPTER_ROW, or
    // CHAPTER_ROW_NONE
    unsigned char chapter_row;
    unsigned char play_mode; // a PLAY_MODE_
    // would make play_begin call saved_game_reset_keeping and preserve
    // save_slot on resume. no writer sets this flag
    char reset_keeping_slot;
    // the current map's place in chapter_row, from 0, or ROW_POSITION_NONE
    unsigned char row_position;
    char pad_1681d;
    unsigned short kept_map;
    unsigned char player_set; // the player set in play
    // the player set the front end chose, or PLAYER_SET_NONE
    unsigned char player_set_chosen;
    char unk_16822; // only ever 0. nothing reads it
    unsigned char pieces; // up to PIECES_MOST (character/vitals.h)
    // the title card's text, by index in CARD_TITLES_GROUP (text/texts.h)
    unsigned char card_title;
    // indexed by card_title. set to dim the title in the inventory
    unsigned char card_titles_dim[CARD_TITLES];
    unsigned char event_flags[EVENT_FLAGS];
    // 0 until the level starts, LEVEL_STATE_RUNNING until it ends, then the
    // LEVEL_REQUEST_ that ended it
    unsigned char level_states[LEVELS];
    // 1 once the level has started, after which it can't start again
    unsigned char level_tries[LEVELS];
    // the times level_count_raise has counted the level, up to 0xff
    unsigned char level_counts[LEVELS];
    // how near the player has come to a point of the map, from 0, far off, to
    // PROXIMITY_LEVEL_FULL, at the point. it never falls
    unsigned char proximity_level;
    unsigned char shop_changed; // 1 after a purchase or an upgrade
    unsigned char map_marks[MAP_MARK_ROWS][MAP_MARK_COLUMNS];
    unsigned char streak_on; // 1 while the player's streak runs
    unsigned char streak_on_before[2];
    // would make play_begin call saved_game_reset_for_play on resume. no writer
    // sets this flag
    unsigned char reset_for_play;
    // the slot play was loaded from or last saved to, or SAVED_GAME_NO_SLOT
    unsigned char save_slot;
    char pad_1744b;
    unsigned short online_map; // the online level's map, or MAP_NONE
    char whole_game_ranked; // 1 once whole_game_score is set
    char unk_1744f; // only ever 0
    // only ever 0. nothing reads either
    char unk_17450;
    char unk_17451;
    char pad_17452[14];
};

// call from a task after the save_list_read_start thread ends. on success, load
// saved_game, set save_slot to slot and keep the greater of the loaded
// play_time and slot_play_times[slot], both in steps. preserve player_set and
// player_set_chosen unless launch_type is LDT_TITLE. failure leaves saved_game
// unchanged and displays a notice until PAD_A or PAD_START. return whether the
// load succeeded
bool saved_game_load(unsigned char slot);

// keep play_time in slot_play_times for save_slot, if player_kept is set. it
// does nothing for SAVED_GAME_NO_SLOT
inline void play_time_keep(void)
{
    if (saved_game.player_kept) {
        // @hack type: int slot copies save_slot, though the test and index
        // could use the field directly
        int slot = saved_game.save_slot;
        if (slot < SAVE_SLOTS) {
            system_save.slot_play_times[slot] = saved_game.play_time;
        }
    }
}

#endif
