#include "character/state.h"
#include "event/actions.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/world.h"
#include "item/use.h"
#include "map/end.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/play.h"
#include "map/request.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "stage/set/church.h"
#include "stage/set/hori.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/unit.h"

typedef void (*PuzzleStart)(Stage *stage);
typedef unsigned char (*PuzzleStep)(Stage *stage);

// each puzzle's start and step, by puzzle_request
PuzzleStart puzzle_starts[PUZZLES] = {
    church_keys_0_start,
    hori_dial_start,
    church_keys_1_start,
    church_keys_2_start,
};

PuzzleStep puzzle_steps[PUZZLES] = {
    church_keys_step,
    hori_dial_step,
    church_keys_step,
    church_keys_step,
};

unsigned char puzzle_results[PUZZLES];

void puzzle_run(void)
{
    if (puzzle_request == PUZZLE_NONE) {
        return;
    }
    channels_pause(CHANNELS_ALL);
    stream_sounds_pause();
    menus_out++;
    play_hold_update();
    pad_notice_allowed_in_play = 1;
    puzzle_starts[puzzle_request](&stages[player_stage_index]);
    int result;
    do {
        task_yield(1);
        Stage *stage = &stages[player_stage_index];
        unsigned char puzzle = puzzle_request;
        result = puzzle_results[puzzle] = puzzle_steps[puzzle](stage);
        // the request stands until the loop ends, so the timers step at
        // every step of the puzzle
        if (puzzle_request != PUZZLE_NONE ||
            (units[0].family == UNIT_CHARACTER &&
             units[0].record < CHARACTERS &&
             character_states[units[0].record].enabled && player_control)) {
            player_item_timers_step();
        }
        saved_game.chapter_counts.time++;
    } while (result == PUZZLE_RUNNING);
    pad_notice_allowed_in_play = 0;
    if (menus_out > 0) {
        menus_out--;
    }
    play_hold_update();
    channels_resume(CHANNELS_ALL);
    stream_sounds_resume();
    puzzle_request = PUZZLE_NONE;
}

void save_request_run(void)
{
    if (!save_request.used) {
        return;
    }
    player_state_save_with_map(save_request.install_list,
                               save_request.start_slot, &save_request.position,
                               &save_request.rotation);
    map_memory_save(map_current);
    map_memory_mark_events(map_current);
    map_memory_keep_event(map_current, save_request.event);
    if (save_request.used == SAVE_REQUEST_WITH_SCREEN) {
        save_screen_run();
    }
    save_request.used = 0;
}

void play_request_apply(void)
{
    if (!play_request) {
        return;
    }
    if (play_hold_level() != PLAY_HOLD_LEVEL_NONE) {
        return;
    }
    switch (play_request) {
    case PLAY_REQUEST_CLEARED:
        map_state = MAP_STATE_CLEARED;
        break;
    case PLAY_REQUEST_OVER_DEFAULT:
        play_over_kind = PLAY_OVER_KIND_DEFAULT;
        map_state = MAP_STATE_OVER;
        break;
    case PLAY_REQUEST_OVER_1:
        play_over_kind = PLAY_OVER_KIND_1;
        map_state = MAP_STATE_OVER;
        break;
    case PLAY_REQUEST_OVER_UNSAVED:
        play_over_kind = PLAY_OVER_KIND_UNSAVED;
        map_state = MAP_STATE_OVER;
        break;
    case PLAY_REQUEST_OVER_4:
        play_over_kind = PLAY_OVER_KIND_4;
        map_state = MAP_STATE_OVER;
        break;
    }
    play_request = PLAY_REQUEST_NONE;
}
