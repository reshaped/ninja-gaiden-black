#include "game/chapter.h"
#include "game/mode.h"
#include "game/pad_control.h"
#include "game/play.h"
#include "game/world.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "stage/stage.h"

void chapter_links_set(void)
{
    if (game_mode_running != MODE_MISSION_PLAY) {
        return;
    }
    if (saved_game.play_mode == PLAY_MODE_CHAPTER_ROW) {
        if (saved_game.chapter != CHAPTER_ROW_LIVE_STORY) {
            chapter_links_build(CHAPTER_LINKS_ROW, saved_game.chapter);
        }
    } else if (saved_game.chapter != CHAPTER_MAP_LIVE_STORY_01) {
        // @hack type: store the map ID in an int instead of an unsigned short
        int map = chapter_map_at(saved_game.chapter);
        chapter_links_build(CHAPTER_LINKS_MAP, map);
    }
}

void play_new_reset(void)
{
    player_stage_index = STAGE_NONE;
    unread_db9321 = 0;
    unread_db9320 = 0;
    chapter = 0;
    chapter_current = chapter_current_of(0);
    map_current = MAP_NONE;
    event_entry_selected = EVENT_ENTRY_NONE;
    model_camera_settings_index = 0;
    pad_control_toggle = 0;
    watched_changed[WATCHED_CHAPTER] = 1;
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    watched_changed[WATCHED_MAP] = 1;
    units_and_stages_reset();
    map_frame_clear(0);
    // @hack spelling: clear the second frame here instead of calling
    // map_frame_clear(1)
    matrix_push_base();
    matrix_copy_inline(&map_frames[1].place, &matrix_current);
    matrix_copy_inline(&map_frames[1].to_world, &matrix_current);
    matrix_copy_inline(&map_frames[1].from_world, &matrix_current);
    matrix_copy_inline(&map_frames[1].to_world_kept, &matrix_current);
    matrix_copy_inline(&map_frames[1].from_world_kept, &matrix_current);
    matrix_pop(1);
    map_frame_current = 0;
    play_end = 0;
    map_state = MAP_STATE_NONE;
}
