#include "file/install.h"
#include "file/load.h"
#include "game/mode.h"
#include "game/play.h"
#include "map/map.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "system/task.h"

void task_yield(int steps)
{
    task_leave(steps);
    // @bug logic: play_time advances by one per resume, even after a 60-step
    // wait in map/end.cpp
    saved_game.play_time++;
    if ((game_mode_running == MODE_PLAY ||
         game_mode_running == MODE_MISSION_PLAY) &&
        (map_state == MAP_STATE_STARTED || map_state == MAP_STATE_RUNNING ||
         scene_current == SCENE_HELL_SPARKS ||
         scene_current == SCENE_HELL_GLOWS ||
         scene_current == SCENE_HELL_R_RYU)) {
        if (load_queue_busy_inline() &&
            install_copy_status_take() == INSTALL_COPYING) {
            install_copy_command = INSTALL_COPY_PAUSE;
        }
    }
    world_paused_before = world_paused;
}
