// the player and the map kept in the saved game, and given back

#include <string.h>
#include "character/file.h"
#include "character/info.h"
#include "character/move.h"
#include "file/block.h"
#include "game/chapter.h"
#include "game/world.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/stream.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/material_fade.h"
#include "model/model.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "unit/unit.h"

// @hack link: __forceinline on a function that could be plain static. it keeps
// save_request_run from inlining player_state_save_with_map
static __forceinline void play_state_keep(unsigned short install_list)
{
    saved_game.kept_chapter = chapter;
    saved_game.kept_chapter_current = chapter_current;
    saved_game.install_list = install_list;
    saved_game.kept_map = map_current;
    saved_game.player_stage = units[0].stage;
    saved_game.player_kept = 1;
    memcpy(saved_game.kept_area_stages, area_stages, sizeof(area_stages));
    kept_blocks_record();
}

// first fade on the model, or null
//
// @hack link: repeat the search from material_fade_frames_left here to
// keep the original code in player_state_restore
static inline MaterialFade *material_fade_find(Model *model)
{
    int remaining = material_fade_count;
    MaterialFade *fade = material_fades;
    while (remaining) {
        if (fade->curve != MATERIAL_FADE_FREE) {
            remaining--;
            if (fade->model == model) {
                return fade;
            }
        }
        fade++;
    }
    return 0;
}

void player_state_save_with_map(unsigned short install_list,
                                unsigned short start_slot,
                                const Vector *position, const Matrix *matrix)
{
    if (!character_infos[0].in_use) {
        return;
    }
    play_state_keep(install_list);
    player_state_save(start_slot, position, matrix);
}

void player_state_save_with_map_in_frame(unsigned short install_list,
                                         const float *point, const Matrix *turn)
{
    if (!character_infos[0].in_use) {
        return;
    }
    play_state_keep(install_list);
    matrix_push(&map_frames[map_frame_current].from_world);
    Vector position;
    matrix_transform_point(&matrix_current, &position.x, point);
    matrix_pop(1);
    matrix_push_base();
    __declspec(align(16)) Matrix placed;
    matrix_copy_inline(&placed, &matrix_current);
    matrix_copy_rotation(matrix_current.m, turn->m);
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             map_frames[map_frame_current].from_world.m);
    matrix_copy_rotation(placed.m, matrix_current.m);
    matrix_pop(1);
    player_state_save(PLAYER_START_SLOT_NONE, &position, &placed);
}

void player_state_save(unsigned short start_slot, const Vector *position,
                       const Matrix *matrix)
{
    if (!character_infos[0].in_use) {
        return;
    }
    saved_game.player_kept = 1;
    // @hack redundant: position and matrix pass through stack copies on the way
    // to saved_game, though both could go there directly
    Vector kept_position;
    __declspec(align(16)) Matrix kept_matrix;
    vector_copy(&kept_position, position);
    matrix_copy_inline(&kept_matrix, matrix);
    vector_copy(&saved_game.player_position, &kept_position);
    matrix_copy_inline(&saved_game.player_matrix, &kept_matrix);
    CharacterInfo *info = &character_infos[0];
    saved_game.player_health_total = info->health_total;
    saved_game.player_health_max_total = info->health_max_total;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        saved_game.player_health[i] = info->health[i];
        saved_game.player_health_max[i] = info->health_max[i];
    }
    saved_game.player_points = info->points;
    saved_game.player_points_max = info->points_max;
    memcpy(saved_game.player_slot_items, info->slot_items,
           sizeof(info->slot_items));
    if (start_slot != PLAYER_START_SLOT_NONE) {
        saved_game.player_start_move =
            unit_move_for_slot_inline(&units[0], (unsigned char)start_slot);
    } else {
        saved_game.player_start_move = MOVE_NONE;
    }
    saved_game.player_color_set = units[0].coloring;
    saved_game.reverb = reverb_preset;
    saved_game.lighting = lighting.reached;
    saved_game.fog = fog_state.reached;
    saved_game.shade_preset = screen_shade.map_fade.preset;
}

void play_state_restore(void)
{
    chapter = saved_game.kept_chapter;
    chapter_current = saved_game.kept_chapter_current;
    map_next = saved_game.kept_map;
    map_next_stage = saved_game.player_stage;
    saved_game.no_revive = 0;
    saved_game.level_state = LEVEL_STATE_NONE;
    saved_game.level_steps = 0;
    saved_game.level_step_limit = 0;
    saved_game.level_defeats = 0;
    saved_game.level_streak_hits = 0;
    memset(saved_game.level_defeat_kinds, 0xff,
           sizeof(saved_game.level_defeat_kinds));
    watched_changed[WATCHED_CHAPTER] = 1;
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
    watched_changed[WATCHED_LEVEL] = 1;
}

void player_state_restore(bool place)
{
    if (!saved_game.player_kept) {
        return;
    }
    Unit *unit = &units[0];
    if (place) {
        unit->positions[0] = saved_game.player_position;
        unit->matrices[0] = saved_game.player_matrix;
        if (saved_game.player_start_move != MOVE_NONE) {
            unit->start_move = saved_game.player_start_move;
        }
    }
    character_infos[0].health_total = saved_game.player_health_total;
    character_infos[0].health_max_total = saved_game.player_health_max_total;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        character_infos[0].health[i] = saved_game.player_health[i];
        character_infos[0].health_max[i] = saved_game.player_health_max[i];
    }
    character_infos[0].points = saved_game.player_points;
    character_infos[0].points_max = saved_game.player_points_max;
    memcpy(character_infos[0].slot_items, saved_game.player_slot_items,
           sizeof(character_infos[0].slot_items));
    if (unit->coloring != saved_game.player_color_set) {
        MaterialFade *fade = material_fade_find(unit->model);
        if (!fade || !fade->left) {
            unit->coloring = saved_game.player_color_set;
            material_fades_start(unit->model, saved_game.player_color_set,
                                 MATERIAL_FADE_LINEAR, 0);
        }
    }
    watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
    watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
    watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
    watched_changed[WATCHED_PLAYER_HEALTH] = 1;
    watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
    watched_changed[WATCHED_PLAYER_POINTS] = 1;
}
