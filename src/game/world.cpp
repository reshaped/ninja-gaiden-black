#include "ai/group.h"
#include "character/info.h"
#include "character/move.h"
#include "contact/contact.h"
#include "file/block.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/level.h"
#include "game/play.h"
#include "game/saved_game.h"
#include "game/world.h"
#include "item/hand.h"
#include "item/inventory.h"
#include "item/table.h"
#include "map/memory.h"
#include "map/play.h"
#include "map/room.h"
#include "map/stream.h"
#include "map/volume.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "motion/turn.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/part.h"
#include "unit/saved.h"
#include "unit/unit.h"

SavedGame saved_game;

void unit_reset(Unit *unit)
{
    unit->family = UNIT_NO_FAMILY;
    unit->kind = 0;
    unit->number = 0;
    unit->tag = 0;
    unit->coloring = 0;
    unit->fresh = 0;
    unit->shown = 1;
    unit->casts_shadow = 1;
    unit->sounds_and_effects_off = 0;
    unit->scale = 1.0F;
    unit->move_class = 0;
    unit->move_subclass = 0;
    unit->move = 0;
    unit->start_move = MOVE_NONE;
    matrix_push_base();
    matrix_copy_inline(&unit->matrices[0], &matrix_current);
    matrix_pop(1);
    for (int i = 0; i < CONTACT_STRIKES; i++) {
        unit->contacts[0].strikes[i].used = 0;
        unit->contacts[0].strikes[i].striker = 0;
        unit->contacts[0].strikes[i].striker_move = 0;
        unit->contacts[0].strikes[i].striker_part = UNIT_WHOLE;
        unit->contacts[0].strikes[i].part = UNIT_WHOLE;
        unit->contacts[0].strikes[i].carrier = UNIT_NONE;
        unit->contacts[0].strikes[i].carrier_move = 0;
        point_set(&unit->contacts[0].strikes[i].push, 0.0F, 0.0F, 0.0F);
        point_set(&unit->contacts[0].strikes[i].point, 0.0F, 0.0F, 0.0F);
    }
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        unit->contacts[0].pairs[i].used = 0;
        unit->contacts[0].pairs[i].other = 0;
        unit->contacts[0].pairs[i].other_part = UNIT_WHOLE;
        unit->contacts[0].pairs[i].own_part = UNIT_WHOLE;
        point_set(&unit->contacts[0].pairs[i].direction, 0.0F, 0.0F, 0.0F);
    }
    for (int i = 0; i < CONTACT_POINTS; i++) {
        unit->contacts[0].points[i].used = 0;
        unit->contacts[0].points[i].other = 0;
        unit->contacts[0].points[i].part = UNIT_WHOLE;
        unit->contacts[0].points[i].surface = 0;
        point_set(&unit->contacts[0].points[i].point, 0.0F, 0.0F, 0.0F);
        point_set(&unit->contacts[0].points[i].normal, 0.0F, 0.0F, 0.0F);
    }
    point_set(&unit->positions[0], 0.0F, 0.0F, 0.0F);
    point_set(&unit->velocities[0], 0.0F, 0.0F, 0.0F);
    point_set(&unit->direction, 0.0F, 0.0F, 0.0F);
    point_set(&unit->contact_travel, 0.0F, 0.0F, 0.0F);
    unit->hung_on = UNIT_NONE;
    unit->carrier = UNIT_NONE;
    unit->carrier_part = 0;
    unit->unk_27a6 = 0;
    unit->bound_stage = STAGE_ID_NONE;
    unit->stage = STAGE_ID_NONE;
    unit->volume = VOLUME_NONE;
    unit->room = ROOM_NONE;
    unit->motion_request = 0;
    unit->unk_27a9 = 0;
    unit->motion = 0;
    unit->motion_state = UNIT_MOTION_ENDED;
    unit->motion_mark = 0;
    unit->motion_rate = 1.0F;
    point_set(&unit->vectors[0], 0.0F, 0.0F, 0.0F);
    unit->held_end_state = 0;
    unit->move_due = 0;
    unit->part_count = 0;
    unit->alpha = 1.0F;
    matrix_push_base();
    for (int part = 0; part < UNIT_PARTS; part++) {
        unit->part_used[part] = 0;
        unit->part_entries[part] = 0;
        point_set(&unit->points[part], 0.0F, 0.0F, 0.0F);
        matrix_copy_inline(&unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
        unit->part_nodes[part] = 0;
    }
    matrix_pop(1);
    int index = unit - units;
    unit->light.on = 0;
    unit->record = 0;
    if (index >= 0 && index < UNITS) {
        Model *model = unit->model;
        if (model) {
            model_release(model);
        }
        model = unit->second_model;
        if (model) {
            model_release(model);
        }
    }
    unit->motion_file = 0;
    unit->model = 0;
    unit->sound_bank = 0;
    unit->file = 0;
    unit->second_model = 0;
    unit->place_hook = 0;
    // initialize both previous steps
    for (int before = 0; before < 2; before++) {
        unit->family_by_age[1 + before] = UNIT_NO_FAMILY;
        unit->kind_by_age[1 + before] = 0;
        unit->number_by_age[1 + before] = 0;
        unit->move_class_by_age[1 + before] = 0;
        unit->move_subclass_by_age[1 + before] = 0;
        unit->move_by_age[1 + before] = 0;
        matrix_push_base();
        matrix_copy_inline(&unit->matrices[1 + before], &matrix_current);
        matrix_pop(1);
        for (int i = 0; i < CONTACT_STRIKES; i++) {
            unit->contacts[1 + before].strikes[i].used = 0;
            unit->contacts[1 + before].strikes[i].striker = 0;
            unit->contacts[1 + before].strikes[i].striker_move = 0;
            unit->contacts[1 + before].strikes[i].striker_part = UNIT_WHOLE;
            unit->contacts[1 + before].strikes[i].part = UNIT_WHOLE;
            unit->contacts[1 + before].strikes[i].carrier = UNIT_NONE;
            unit->contacts[1 + before].strikes[i].carrier_move = 0;
            point_set(&unit->contacts[1 + before].strikes[i].push, 0.0F, 0.0F,
                      0.0F);
            point_set(&unit->contacts[1 + before].strikes[i].point, 0.0F, 0.0F,
                      0.0F);
        }
        for (int i = 0; i < CONTACT_PAIRS; i++) {
            unit->contacts[1 + before].pairs[i].used = 0;
            unit->contacts[1 + before].pairs[i].other = 0;
            unit->contacts[1 + before].pairs[i].other_part = UNIT_WHOLE;
            unit->contacts[1 + before].pairs[i].own_part = UNIT_WHOLE;
            point_set(&unit->contacts[1 + before].pairs[i].direction, 0.0F,
                      0.0F, 0.0F);
        }
        for (int i = 0; i < CONTACT_POINTS; i++) {
            unit->contacts[1 + before].points[i].used = 0;
            unit->contacts[1 + before].points[i].other = 0;
            // @hack spelling: reverse the part and surface stores used above
            unit->contacts[1 + before].points[i].surface = 0;
            unit->contacts[1 + before].points[i].part = UNIT_WHOLE;
            point_set(&unit->contacts[1 + before].points[i].point, 0.0F, 0.0F,
                      0.0F);
            point_set(&unit->contacts[1 + before].points[i].normal, 0.0F, 0.0F,
                      0.0F);
        }
        point_set(&unit->positions[1 + before], 0.0F, 0.0F, 0.0F);
        point_set(&unit->velocities[1 + before], 0.0F, 0.0F, 0.0F);
        unit->carrier_by_age[1 + before] = UNIT_NONE;
        unit->carrier_part_by_age[1 + before] = 0;
        unit->motion_by_age[1 + before] = 0;
        // the point_history array follows the points in vectors
        for (int part = 0; part < UNIT_PARTS; part++) {
            point_set(&unit->vectors[1 + UNIT_PARTS + before + part * 2], 0.0F,
                      0.0F, 0.0F);
        }
    }
}

// unused map memory has no active events
#define FREE_MEMORY_EVENT_STATE 4

void saved_game_reset(SavedGame *saved)
{
    saved->player_kept = 0;
    saved->player_set = 0;
    saved->player_set_chosen = PLAYER_SET_NONE;
    saved->unk_16822 = 0;
    saved->unk_1662c = 0;
    saved->money = 0;
    saved->reward_tokens = 0;
    saved->pieces = 0;
    saved->reset_for_play = 0;
    saved->save_slot = SAVED_GAME_NO_SLOT;
    saved->story_chapter = 0;
    saved->difficulty = 1;
    saved->kept_chapter = 0;
    saved->kept_chapter_current = 0;
    saved->chapter = CHAPTER_NONE;
    saved->chapter_row = CHAPTER_ROW_NONE;
    saved->play_mode = PLAY_MODE_NONE;
    saved->reset_keeping_slot = 0;
    saved->row_position = ROW_POSITION_NONE;
    saved->kept_map = 0;
    saved->play_time = 0;
    saved->proximity_level = 0;
    saved->shop_changed = 0;
    saved->lighting = 0;
    saved->fog = 0;
    saved->reverb = 0;
    saved->shade_preset = 0;
    saved->score = 0;
    saved->score_at_stage_start = 0;
    saved->level_state = LEVEL_STATE_NONE;
    saved->level_steps = 0;
    saved->level_step_limit = 0;
    saved->level_defeats = 0;
    saved->level_streak_hits = 0;
    saved->install_list = INSTALL_LIST_NONE;
    saved->player_stage = STAGE_ID_NONE;
    for (int i = 0; i < LEVEL_DEFEAT_KINDS; i++) {
        saved->level_defeat_kinds[i] = LEVEL_DEFEAT_KIND_FREE;
    }
    saved->chapter_counts.time = 0;
    saved->chapter_counts.defeats = 0;
    saved->chapter_counts.streak_best = 0;
    saved->chapter_counts.pad_drops = 0;
    saved->chapter_counts.taken = 0;
    saved->chapter_counts.continues = 0;
    saved->game_counts.time = 0;
    saved->game_counts.defeats = 0;
    saved->game_counts.streak_best = 0;
    saved->game_counts.pad_drops = 0;
    saved->game_counts.continues = 0;
    saved->online_map = MAP_NONE;
    saved->whole_game_ranked = 0;
    saved->whole_game_score = 0;
    saved->unk_1744f = 0;
    saved->unk_17450 = 0;
    saved->unk_1663c = 0;
    saved->unk_17451 = 0;
    saved->unk_16600[0] = 0;
    saved->unk_16600[1] = 0;
    saved->unk_16600[2] = 0;
    saved->unk_16600[3] = 0;
    saved->online_xuid.qwUserID = 0;
    saved->online_xuid.dwUserFlags = 0;
    saved->tournament = 0;
    for (int i = 0; i < XONLINE_GAMERTAG_SIZE; i++) {
        saved->user_name[i] = 0;
    }
    for (int i = 0; i < ANNOUNCED_ITEMS; i++) {
        saved->announced_items[i] = ITEM_NONE;
    }
    for (int i = 0; i < EVENT_FLAGS; i++) {
        saved->event_flags[i] = 0;
    }
    for (int i = 0; i < LEVELS; i++) {
        saved->level_states[i] = 0;
        saved->level_tries[i] = 0;
        saved->level_counts[i] = 0;
    }
    for (int i = 0; i < 4; i++) {
        saved->unk_16672[i] = 0xffff;
    }
    for (int i = 0; i < INVENTORY_ENTRIES; i++) {
        saved->inventory[i].item = 0;
        saved->inventory[i].count = 0;
    }
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        saved->slot_blocks[i] = 0;
    }
    saved->streak_on = 0;
    saved->combo_hits = 0;
    saved->charge = 0;
    saved->charge_steps = 0;
    saved->no_revive = 0;
    saved->player_health_total = 0;
    saved->player_health_max_total = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        saved->player_health[i] = HEALTH_UNUSED;
        saved->player_health_max[i] = HEALTH_UNUSED;
    }
    saved->player_points = 0;
    saved->player_points_max = 0;
    saved->air = AIR_FULL;
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        saved->player_slot_items[i] = ITEM_NONE;
        saved->slot_item_levels[i] = 0;
    }
    saved->player_position.x = 0.0F;
    saved->player_position.y = 0.0F;
    saved->player_position.z = 0.0F;
    saved->player_position.w = 1.0F;
    matrix_push_base();
    matrix_copy_inline(&saved->player_matrix, &matrix_current);
    matrix_pop(1);
    saved->player_start_move = MOVE_NONE;
    for (int i = 0; i < AREA_STAGES; i++) {
        saved->kept_area_stages[i] = STAGE_ID_NONE;
    }
    for (int i = 0; i < KEPT_BLOCKS; i++) {
        saved->kept_blocks[i].owner = FILE_KEY_NONE;
        saved->kept_blocks[i].file = FILE_KEY_NONE;
    }
    saved->player_color_set = 0;
    saved->card_title = 0;
    for (int i = 0; i < CARD_TITLES; i++) {
        saved->card_titles_dim[i] = 0;
    }
    for (int i = 0; i < MAP_MEMORIES; i++) {
        saved->map_memories[i].used = 0;
        saved->map_memories[i].mark_box_list = 0;
        for (int j = 0; j < EVENTS; j++) {
            saved->map_memories[i].event_states[j] = FREE_MEMORY_EVENT_STATE;
        }
        saved->map_memories[i].event_steps[0] = -1;
        saved->map_memories[i].event_steps[1] = -1;
        saved->map_memories[i].event_steps[2] = -1;
        saved->map_memories[i].kept_event = EVENTS;
        for (int j = 0; j < MAP_MEMORY_PLACEMENTS; j++) {
            saved->map_memories[i].placement_commands[j] = 0;
        }
    }
    for (int i = 0; i < SAVED_UNIT_LISTS; i++) {
        saved->saved_units[i].family = UNIT_NO_FAMILY;
        for (int j = 0; j < SAVED_UNITS; j++) {
            saved->saved_units[i].units[j].used = 0;
        }
    }
    for (int i = 0; i < SAVED_UNIT_PLACE_LISTS; i++) {
        saved->saved_unit_places[i].family = UNIT_NO_FAMILY;
        for (int j = 0; j < SAVED_UNIT_PLACES; j++) {
            saved->saved_unit_places[i].units[j].used = 0;
        }
    }
    for (int i = 0; i < SHOP_STOCKS; i++) {
        saved->shop_stock[i].kind = 0;
        saved->shop_stock[i].state = 0;
        saved->shop_stock[i].new_mark = 0;
    }
    for (int i = 0; i < MAP_MARK_ROWS; i++) {
        for (int j = 0; j < MAP_MARK_COLUMNS; j++) {
            saved->map_marks[i][j] = 0;
        }
    }
    int count = *(int *)data_file_section(SHOP_STOCK_COUNT_SECTION);
    ShopStock *stock = (ShopStock *)data_file_section(SHOP_STOCK_SECTION);
    for (int i = 0; i < count; i++) {
        saved->shop_stock[i].kind = stock[i].kind;
        saved->shop_stock[i].state = stock[i].state;
        saved->shop_stock[i].new_mark = stock[i].new_mark;
    }
    for (int i = 0; i < 2; i++) {
        saved->streak_on_before[i] = 0;
        saved->combo_hits_before[i] = 0;
        saved->charge_before[i] = 0;
    }
    watched_changed[WATCHED_INVENTORY] = 1;
    watched_changed[WATCHED_WHOLE_GAME_SCORE] = 1;
    watched_changed[WATCHED_GAME_COUNTS] = 1;
    watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
    watched_changed[WATCHED_LEVEL] = 1;
    watched_changed[WATCHED_REWARD_TOKENS] = 1;
    watched_changed[WATCHED_MONEY] = 1;
    watched_changed[WATCHED_SCORE] = 1;
    watched_changed[WATCHED_STAGE_START_SCORE] = 1;
    watched_changed[WATCHED_RESET_FOR_PLAY] = 1;
    watched_changed[WATCHED_PIECES] = 1;
}

void character_info_reset(CharacterInfo *info)
{
    info->in_use = 0;
    info->solid = 1;
    info->side = SIDE_PLAYER;
    info->health_max_total = 0;
    info->health_total = 0;
    for (int i = 0; i < HEALTH_WORDS; i++) {
        info->health_max[i] = HEALTH_UNUSED;
        info->health[i] = HEALTH_UNUSED;
    }
    info->points_max = 0;
    info->points = 0;
    info->invulnerable = 0;
    info->invulnerable_steps = 0;
    info->struck_by[0].unit = UNIT_NONE;
    info->struck_by[0].part = UNIT_WHOLE;
    info->decision_byte = 0;
    info->group = GROUP_NO_ID;
    info->money = 0;
    info->request_script_allowed = 1;
    info->defeat_uncounted = 0;
    matrix_push_base_inline();
    matrix_copy_inline(&info->matrices[0], &matrix_current);
    matrix_stack_pop();
    point_set(&info->step_shift, 0.0F, 0.0F, 0.0F);
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        info->slot_items[i] = ITEM_NONE;
        info->slot_numbers[i] = HAND_NUMBER_ANY;
        info->unk_1e0[i] = 0xffff;
    }
    info->stage_met = 0;
    point_set(&info->stage_point, 0.0F, 0.0F, 0.0F);
    info->stage_normal.x = 0.0F;
    info->stage_normal.y = 1.0F;
    info->stage_normal.z = 0.0F;
    info->stage_normal.w = 1.0F;
    info->stage_distance = 0.0F;
    info->stage_face = 0;
    info->unit_met = 0;
    point_set(&info->unit_point, 0.0F, 0.0F, 0.0F);
    info->unit_normal.x = 0.0F;
    info->unit_normal.y = 1.0F;
    info->unit_normal.z = 0.0F;
    info->unit_normal.w = 1.0F;
    info->unit_distance = 0.0F;
    info->unit_face = 0;
    info->look.kind = LOOK_NOTHING;
    info->look.unit = 0;
    // @hack spelling: cast position to Vector for point_set in place of four
    // stores
    point_set((Vector *)info->look.position, 0.0F, 1.0F, 0.0F);
    for (int i = 0; i < 2; i++) {
        info->health_total_before[i] = 0;
        for (int j = 0; j < HEALTH_WORDS; j++) {
            info->health_before[j][i] = HEALTH_UNUSED;
        }
        info->invulnerable_before[i] = 0;
        info->struck_by[1 + i].unit = UNIT_NONE;
        info->struck_by[1 + i].part = UNIT_WHOLE;
        matrix_push_base_inline();
        matrix_copy_inline(&info->matrices[1 + i], &matrix_current);
        matrix_stack_pop();
    }
    // @hack spelling: three index checks could share one test of info ==
    // character_infos
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
    }
    if (info - character_infos == 0) {
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
}

// cleared pieces have no handler. 0xff falls outside piece_handlers
#define PIECE_KIND_UNSET 0xff

void stage_clear(Stage *stage)
{
    stage->used = 0;
    stage->kept = 0;
    stage->id = 0;
    stage->count = 0;
    stage->map_frame = 0;
    int index = stage - stages;
    if (index >= 0 && index < STAGES) {
        if (stage->model) {
            model_release(stage->model);
        }
        if (stage->second_model) {
            model_release(stage->second_model);
        }
    }
    stage->fourth_file_address = 0;
    stage->model = 0;
    stage->bank = 0;
    stage->collision = 0;
    stage->pack = 0;
    stage->second_model = 0;
    for (int i = 0; i < STAGE_PIECES; i++) {
        StagePiece *piece = &stage->pieces[i];
        piece->used = 0;
        piece->shown = 0;
        piece->room_stand_in = 0;
        piece->mesh = 0;
        point_set(&piece->position, 0.0F, 0.0F, 0.0F);
        matrix_push_base_inline();
        matrix_copy_inline(&piece->matrix, &matrix_current);
        matrix_stack_pop();
        piece->room = 0;
        piece->other_room = 0;
        piece->kind = PIECE_KIND_UNSET;
        piece->data_address = 0;
        piece->node = 0;
    }
}

void histories_shift(void)
{
    if (world_paused) {
        return;
    }
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        unit->family_before_last = unit->family_before;
        unit->family_before = unit->family;
        unit->kind_before_last = unit->kind_before;
        unit->kind_before = unit->kind;
        unit->number_before_last = unit->number_before;
        unit->number_before = unit->number;
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        unit->move_class_before_last = unit->move_class_before;
        unit->move_class_before = unit->move_class;
        unit->move_subclass_before_last = unit->move_subclass_before;
        unit->move_subclass_before = unit->move_subclass;
        unit->move_before_last = unit->move_before;
        unit->move_before = unit->move;
        matrix_copy(&unit->matrices[2], &unit->matrices[1]);
        matrix_copy(&unit->matrices[1], &unit->matrices[0]);
        unit->contacts[2] = unit->contacts[1];
        unit->contacts[1] = unit->contacts[0];
        vector_copy3(&unit->positions[2], &unit->positions[1]);
        vector_copy3(&unit->positions[1], &unit->positions[0]);
        vector_copy3(&unit->velocities[2], &unit->velocities[1]);
        vector_copy3(&unit->velocities[1], &unit->velocities[0]);
        unit->carrier_before_last = unit->carrier_before;
        unit->carrier_before = unit->carrier;
        unit->carrier_part_before_last = unit->carrier_part_before;
        unit->carrier_part_before = unit->carrier_part;
        unit->motion_before_last = unit->motion_before;
        unit->motion_before = unit->motion;
        for (int part = 0; part < UNIT_PARTS; part++) {
            vector_copy3(&unit->point_history[part].before_last,
                         &unit->point_history[part].before);
            vector_copy3(&unit->point_history[part].before,
                         &unit->points[part]);
        }
    }
    saved_game.streak_on_before[1] = saved_game.streak_on_before[0];
    saved_game.streak_on_before[0] = saved_game.streak_on;
    saved_game.combo_hits_before[1] = saved_game.combo_hits_before[0];
    saved_game.combo_hits_before[0] = saved_game.combo_hits;
    saved_game.charge_before[1] = saved_game.charge_before[0];
    saved_game.charge_before[0] = saved_game.charge;
    for (int i = 0; i < CHARACTERS; i++) {
        CharacterInfo *info = &character_infos[i];
        if (!info->in_use) {
            continue;
        }
        info->health_total_before[1] = info->health_total_before[0];
        info->health_total_before[0] = info->health_total;
        for (int word = 0; word < HEALTH_WORDS; word++) {
            info->health_before[word][1] = info->health_before[word][0];
            info->health_before[word][0] = info->health[word];
        }
        info->invulnerable_before[1] = info->invulnerable_before[0];
        info->invulnerable_before[0] = info->invulnerable;
        info->struck_by[2] = info->struck_by[1];
        info->struck_by[1] = info->struck_by[0];
        matrix_copy(&info->matrices[2], &info->matrices[1]);
        matrix_copy(&info->matrices[1], &info->matrices[0]);
    }
}

void world_models_release(void)
{
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        Model *model = unit->model;
        if (model) {
            model_release(model);
            unit->model = 0;
        }
        model = unit->second_model;
        if (model) {
            model_release(model);
            unit->second_model = 0;
        }
    }
    for (int i = 0; i < STAGES; i++) {
        Stage *stage = &stages[i];
        if (!stage->used) {
            continue;
        }
        if (stage->model) {
            model_release(stage->model);
            stage->model = 0;
        }
        if (stage->second_model) {
            model_release(stage->second_model);
            stage->second_model = 0;
        }
    }
}

unsigned char unit_find(unsigned char family, unsigned short kind,
                        unsigned char number)
{
    // @hack spelling: keep a running pointer alongside the array index
    unsigned char i = 0;
    Unit *unit = units;
    do {
        if (family == unit->family && kind == unit->kind &&
            number == unit->number) {
            break;
        }
        i++;
        unit++;
    } while (i < UNITS);
    return i;
}
