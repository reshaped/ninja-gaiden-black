#include "camera/request.h"
#include "camera/rig.h"
#include "character/decision_block.h"
#include "character/defeat.h"
#include "character/info.h"
#include "character/move.h"
#include "character/player.h"
#include "character/query.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "collision/column_rest.h"
#include "contact/settle.h"
#include "effect/effect.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/saved_game.h"
#include "game/world.h"
#include "hud/life_meter.h"
#include "item/use.h"
#include "map/data.h"
#include "map/frame.h"
#include "map/map.h"
#include "map/mark_box.h"
#include "map/music.h"
#include "map/play.h"
#include "map/room.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "menu/revive_screen.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "scene/scene.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/results.h"
#include "unit/remove.h"
#include "unit/unit.h"

bool box_contains_point(const float *point, const float *corner,
                        const float *size, const float *angles);

unsigned short map_seen;

int player_revive_steps;

unsigned int defeat_count;

#define DEFEAT_COUNT_MAX 99999

void units_play_step(void)
{
    if (play_hold == PLAY_TASKS_HELD || play_hold == PLAY_TASKS_3) {
        return;
    }
    if (play_menu_out == 1) {
        return;
    }
    if (puzzle_or_player_enabled()) {
        player_item_timers_step();
    }
    player_revive_step();
    if (map_state == MAP_STATE_RUNNING) {
        Unit *player = character_in_range_signed(0);
        if (player) {
            CharacterState *state = &character_states[player->record];
            if (player->move_class == MOVE_CLASS_ALOFT &&
                state->class_steps > 0 && state->velocity.y < -DROP_SPEED) {
                if (rooms_find_containing(ROOM_OUT_OF_REACH,
                                          player->position) == -1) {
                    mark_trail_clear(0);
                    state->move_restart = 1;
                    vector_copy3(&player->positions[0],
                                 &state->decision.standing_point);
                    vector_copy3(&player->positions[1], &player->positions[0]);
                    vector_copy3(&player->positions[2], &player->positions[0]);
                    vector_set(&state->velocity, 0.0F, 0.0F, 0.0F, 0.0F);
                    vector_copy3(&state->decision.snapshot.unit_point,
                                 &player->positions[0]);
                    unit_move_start(0, 0);
                    unit_column_rest(player, 0, 0, 0, 0);
                    music_area = MUSIC_AREA_NONE;
                    music_region = MUSIC_REGION_ASK;
                    if (camera_rig_mode == CAMERA_MODE_FOLLOW) {
                        camera_rig_request(camera_system.current, 0,
                                           CAMERA_MODE_START);
                    }
                }
            }
        }
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family != UNIT_CHARACTER) {
            continue;
        }
        CharacterInfo *info = &character_infos[unit->record];
        if (unit_is_spent(i)) {
            unit_remove_character(i, unit);
        } else if (info->health_total == 0 &&
                   info->health_total_before[1] != 0) {
            defeat_count++;
            if (defeat_count > DEFEAT_COUNT_MAX) {
                defeat_count = DEFEAT_COUNT_MAX;
            }
        }
        if (unit != units) {
            if (unit_drop_to_rest(i) == DROP_UNRESTED) {
                unit_remove_character(i, unit);
            }
        }
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        int next = unit->carrier;
        Unit *last = 0;
        int from = i;
        while (next != UNIT_NONE) {
            Unit *carrier = &units[next];
            Unit *below = &units[from];
            bool listed = false;
            int *child = data_children_find(carrier->family, carrier->kind);
            if (child) {
                unsigned char family = (unsigned char)*child++;
                unsigned short kind = (unsigned short)*child;
                child += CHILD_WORDS - 1;
                while (family != UNIT_NO_FAMILY) {
                    if (family == below->family && kind == below->kind) {
                        listed = true;
                        break;
                    }
                    family = (unsigned char)*child++;
                    kind = (unsigned short)*child;
                    child += CHILD_WORDS - 1;
                }
            }
            if (below->family != UNIT_ITEM && !listed) {
                break;
            }
            from = next;
            next = carrier->carrier;
            last = carrier;
        }
        if (last) {
            unit->shown = last->shown;
            unit->sounds_and_effects_off = last->sounds_and_effects_off;
        }
    }
}

void map_step_end(void)
{
    // @hack redundant: a test of language, as in current_map_key_take
    if (map_current != map_seen && language == LANGUAGE_JAPANESE) {
        current_map_key_take();
    }
    map_seen = map_current;
    play_hold_update();
    // @hack redundant: menu_done and scene_skipped, each 0 or 1, tested
    // before they are cleared
    if (menu_done == 1) {
        menu_done = 0;
    }
    if (scene_skipped == 1) {
        scene_skipped = 0;
    }
    active_rooms_collect();
    if (!world_paused || (play_hold != PLAY_TASKS_HELD &&
                          play_hold != PLAY_TASKS_3 && play_menu_out != 1)) {
        play_steps++;
    }
    if (scene_current == SCENE_NONE && !chapter_screen_state &&
        !results_state) {
        saved_game.chapter_counts.time++;
    }
    // restore the orthonormal basis of one unit's matrix per step
    //
    // @bug arithmetic: after 2^31 steps without a map change or play reset, the
    // signed play_steps counter wraps. a negative remainder can send the matrix
    // write before the start of units
    Unit *unit = &units[play_steps % UNITS];
    if (unit->family != UNIT_NO_FAMILY) {
        matrix_orthonormalize(unit->matrices);
    }
}

// the steps of the revive screen before the player's health comes back
#define REVIVE_SCREEN_STEPS 145

bool player_revive_step(void)
{
    bool going = false;
    if (units[0].family != UNIT_CHARACTER) {
        return false;
    }
    if (units[0].record >= CHARACTERS) {
        return false;
    }
    CharacterInfo *info = &character_infos[units[0].record];
    if (!info->in_use) {
        return false;
    }
    if ((map_state != MAP_STATE_STARTED && map_state != MAP_STATE_RUNNING) ||
        play_hold_level() >= PLAY_HOLD_LEVEL_PAUSE) {
        return false;
    }
    if (info->health_total <= 0) {
        if (unit_held_still(&units[0])) {
            map_state = MAP_STATE_OVER;
        } else if (saved_game.no_revive) {
            saved_game.no_revive = 0;
            map_state = MAP_STATE_OVER;
        } else if (saved_game.air != 0) {
            if (unit_down_unless_revived(&units[0])) {
                player_control_set(0);
            }
        } else {
            player_control_set(0);
        }
        going = true;
    }
    if (player_revive_steps) {
        player_revive_steps--;
        going = true;
        if (player_revive_steps == 0) {
            player_revive_steps = REVIVE_SCREEN_STEPS;
            menus_out++;
            play_hold = PLAY_TASKS_HELD;
            player_control_set(0);
            life_meter_reset();
            revive_screen_start();
            do {
                task_yield(1);
                player_revive_steps--;
                revive_screen_run();
            } while (player_revive_steps);
            info->health_total = info->health_max_total;
            int i = 0;
            do {
                if (info->health[i] != HEALTH_UNUSED) {
                    info->health[i] = info->health_max[i];
                }
                i++;
            } while (i < HEALTH_WORDS);
            info->points = info->points_max;
            // @hack redundant: adding AIR_FULL and clamping to AIR_FULL has the
            // same effect as assigning AIR_FULL directly
            int air = saved_game.air + AIR_FULL;
            saved_game.air = air;
            if (air >= AIR_FULL) {
                saved_game.air = AIR_FULL;
            }
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
            }
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_HEALTH] = 1;
            }
            if (info - character_infos == 0) {
                watched_changed[WATCHED_PLAYER_POINTS] = 1;
            }
            do {
                task_yield(1);
                revive_screen_step();
                if (revive_state == REVIVE_SHOWING && revive_timer) {
                    revive_screen_draw();
                }
            } while (revive_state);
            if (menus_out > 0) {
                menus_out--;
            }
            play_hold = PLAY_TASKS_RUNNING;
            player_control_set(1);
            effect_start(EFFECT_REVIVE, &units[0], 0, 0);
            going = false;
        }
    }
    return going;
}

void mark_box_update(MapMarkBoxList *lists, unsigned char index)
{
    unsigned short found = MARK_BOX_NONE;
    if (!lists) {
        mark_box_current = found;
        return;
    }
    MapMarkBoxList *list = &lists[index];
    MapMarkBox *box = list->boxes;
    unsigned short count = list->count;
    if (!box || !count) {
        mark_box_current = found;
        return;
    }
    for (int i = 0; count > i; i++, box++) {
        if (box_contains_point(units[0].position, box->corner, box->size,
                               box->angles)) {
            if (mark_box_current == box->id) {
                return;
            }
            if (found == MARK_BOX_NONE) {
                found = box->id;
            }
        }
    }
    mark_box_current = found;
}

// whether a MapMarkBox of the current map holds point, which is in the world
bool box_contains_point(const float *point, const float *corner,
                        const float *size, const float *angles)
{
    bool in = true;
    Vector box_space[3];
    box_space[2].x = size[0];
    box_space[2].y = size[1];
    box_space[2].z = size[2];
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &box_space[0].x, point);
    matrix_pop(1);
    box_space[0].x -= corner[0];
    box_space[0].y -= corner[1];
    box_space[0].z -= corner[2];
    box_space[0].w = 1.0F;
    matrix_push_base();
    matrix_rotate_y(angle_from_degrees(angles[1]));
    matrix_rotate_x(angle_from_degrees(angles[0]));
    matrix_rotate_z(angle_from_degrees(angles[2]));
    matrix_invert_rigid();
    matrix_transform_direction(&matrix_current, &box_space[0].x,
                               &box_space[0].x);
    matrix_pop(1);
    if (box_space[0].x > box_space[2].x || box_space[0].x < 0.0F) {
        in = false;
    }
    if (box_space[0].y > box_space[2].y || box_space[0].y < 0.0F) {
        in = false;
    }
    if (box_space[0].z > box_space[2].z || box_space[0].z < 0.0F) {
        in = false;
    }
    return in;
}

void player_stage_note(void)
{
    unsigned short stage = units[0].stage;
    unsigned char index = stage_find(stage);
    // @hack redundant: the condition also tests stage and player_stage_index.
    // index != STAGE_NONE alone does the job
    if (stage < STAGE_ID_NONE && index != STAGE_NONE &&
        player_stage_index != index) {
        player_stage_index = index;
    }
}
