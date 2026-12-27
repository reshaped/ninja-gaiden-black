#include "character/player.h"
#include "character/vitals.h"
#include "contact/task.h"
#include "effect/run.h"
#include "effect/wind.h"
#include "file/load.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/requests.h"
#include "item/left.h"
#include "item/table.h"
#include "item/unit.h"
#include "lighting/fog.h"
#include "map/map.h"
#include "map/room.h"
#include "map/stream.h"
#include "object/state.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "system/task.h"

unsigned char loading_busy(void)
{
    // @hack spelling: repeat the request scan instead of calling
    // load_queue_busy_inline
    unsigned char busy = 0;
    for (int i = 0; i < LOAD_REQUESTS; i++) {
        if (load_queue.requests[i].state != LOAD_FREE) {
            busy = 1;
            break;
        }
    }
    return busy | map_starting;
}

void play_end_reset(void)
{
    play_state_reset();
    play_new_reset();
    if (game_mode_running == MODE_ATTRACT) {
        channels_stop(CHANNELS_ALL);
        stream_sounds_release_all(0);
        stream_sound_fade_end();
    } else {
        sound_stop_all();
    }
    units_and_stages_reset();
    left_items_clear();
    map_space_reset();
    stream_reset();
    item_units_reset();
    objects_reset();
    effect_systems_end();
    fog_set_defaults();
    damage_guard = 0;
    item_hit_set = 0;
    pickup_notice_shown = 0;
    contact_clear();
    play_systems_reset();
    piece_matrices_reset();
    stage_signals_clear_unloaded();
    wind_reset();
    tasks_hold(play_tasks);
}

void map_pending_task_start(void)
{
    task_start(MAP_TASK, map_pending_task);
}

void player_slot_blocks_set(void)
{
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        if (player_items_pending[i] != ITEM_NONE) {
            player_slot_block_set(i, player_items_pending[i]);
            player_items_pending[i] = ITEM_NONE;
        }
    }
}
