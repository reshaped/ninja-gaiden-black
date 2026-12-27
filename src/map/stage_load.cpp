#include <string.h>
#include "file/pointer_word.h"
#include "ai/group.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/world.h"
#include "input/rumble.h"
#include "item/table.h"
#include "map/file.h"
#include "map/load.h"
#include "map/load_list.h"
#include "map/map.h"
#include "map/placement.h"
#include "map/play.h"
#include "map/room.h"
#include "map/suspend.h"
#include "model/model.h"
#include "save/saved_game.h"
#include "stage/collision.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/create.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

WantedFile wanted_files[WANTED_FILES];

void player_files_load(MapPlacement *start, unsigned int *words)
{
    // the player's family and kind, from the start's last PLACEMENT_UNIT
    unsigned char start_family = UNIT_NO_FAMILY;
    unsigned short start_kind = 0;
    unsigned short items[CHARACTER_SLOTS];
    file_list_clear(&load_list);
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        items[i] = ITEM_NONE;
    }
    // @hack type: the commands offset is held in a pointer, not an int
    unsigned int *commands = WORD_AS_POINTER(unsigned int *, start->commands);
    if (commands) {
        wanted_files_clear();
        commands = (unsigned int *)((char *)commands + map_file_base());
        while (*commands != PLACEMENT_END) {
            unsigned char family = UNIT_NO_FAMILY;
            unsigned short kind = 0;
            unsigned char row = ROW_CHOSEN;
            switch (*commands++) {
            case PLACEMENT_UNIT:
                start_family = family = (unsigned char)*commands++;
                start_kind = kind = (unsigned short)*commands++;
                break;
            case PLACEMENT_KIND_ROW:
                family = (unsigned char)*commands++;
                kind = (unsigned short)*commands++;
                row = (unsigned char)*commands++;
                break;
            // @hack redundant: a PLACEMENT_END case the loop's test excludes
            case PLACEMENT_END:
                commands--;
                break;
            }
            // load the named kind alone here. wanted_file_add would recurse
            // through child units and scripted slot items
            if (family != UNIT_NO_FAMILY) {
                for (int i = 0; i < WANTED_FILES; i++) {
                    if (wanted_files[i].family == UNIT_NO_FAMILY) {
                        wanted_files[i].family = family;
                        wanted_files[i].kind = kind;
                        wanted_files[i].row = ROW_CHOSEN;
                        break;
                    }
                    if (family == wanted_files[i].family &&
                        kind == wanted_files[i].kind) {
                        break;
                    }
                }
            }
            if (row != ROW_CHOSEN) {
                kept_row_add(family, kind, row);
            }
            if (*commands == PLACEMENT_PLACE) {
                wanted_file_rows_apply();
                load_list_add_wanted();
                wanted_files_clear();
            }
        }
    }
    if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 0)) {
        file_blocks_set_kept_in_range(
            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data, 0);
        load_queue_unload_range(
            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data);
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        load_queue_list_at(
            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data);
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        file_blocks_set_kept_in_range(
            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data, 1);
        // @hack redundant: a second wait, on a queue the first left empty
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
    } else {
        file_blocks_set_kept_in_range(
            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data, 1);
    }
    row_choices_clear_unpinned();
    if (saved_game.player_kept) {
        memcpy(items, saved_game.player_slot_items, sizeof(items));
        // drop the items that others carry. player_item_files_reload loads them
        // with their carriers, though only for a carrier in slot 0, 1, 2 or
        // 7
        for (int i = 0; i < CHARACTER_SLOTS; i++) {
            if (items[i] != ITEM_NONE) {
                unsigned short carried[2];
                int count = item_list_first_two(items[i], carried);
                for (int j = 0; j < count; j++) {
                    unsigned short carried_item = carried[j];
                    for (int k = 0; k < CHARACTER_SLOTS; k++) {
                        // @hack redundant: items[k] tested against
                        // ITEM_NONE, which item_list_first_two never gives
                        if (items[k] != ITEM_NONE && carried_item == items[k]) {
                            items[k] = ITEM_NONE;
                        }
                    }
                }
            }
        }
    } else {
        if (start_family != UNIT_NO_FAMILY) {
            int *script = data_kind_script(start_kind);
            int count = 0;
            while (*script != KIND_SCRIPT_END) {
                unsigned int command = *script++;
                if (command == KIND_SCRIPT_SLOT_ITEM) {
                    unsigned short listed_item = (unsigned short)*script++;
                    if (count < CHARACTER_SLOTS) {
                        items[count++] =
                            unit_kind_remap(UNIT_ITEM, listed_item);
                    }
                }
            }
        }
        if (words) {
            unsigned int *word = words;
            while (*word != START_COMMAND_END) {
                if (*word++ == START_COMMAND_SLOT_ITEM) {
                    unsigned char slot = (unsigned char)*word++;
                    unsigned short listed_item = (unsigned short)*word++;
                    unsigned short item =
                        unit_kind_remap(UNIT_ITEM, listed_item);
                    if (item < ITEM_NONE) {
                        items[slot] = item;
                    }
                }
            }
        } else {
            unsigned int *command =
                (unsigned int *)(map_file_base() + start->commands);
            while (*command != PLACEMENT_END) {
                switch (*command++) {
                case PLACEMENT_SLOT_ITEM: {
                    // @hack type: listed_item is unsigned int and item is int,
                    // though unsigned short fits both
                    int slot = *command++;
                    unsigned int listed_item = *command++;
                    int item = unit_kind_remap(UNIT_ITEM, listed_item);
                    if (item < ITEM_NONE) {
                        items[slot] = (unsigned short)item;
                    }
                    break;
                }
                case PLACEMENT_KIND_ROW: {
                    unsigned char family = (unsigned char)*command++;
                    unsigned short kind = (unsigned short)*command++;
                    unsigned char row = (unsigned char)*command++;
                    kind_row_choice_set(family, kind, row, 0);
                    break;
                }
                // @hack redundant: a PLACEMENT_END case the loop excludes
                case PLACEMENT_END:
                    command--;
                    break;
                }
            }
        }
    }
    player_item_files_reload(items);
    FileAddress low = (FileAddress)loaded_files[LOADED_BELOW_HEAP].data;
    FileAddress high = file_heap_low();
    file_blocks_set_kept_in_range(low, high, 0);
    unsigned char tail = load_queue.tail;
    LoadRequest *request = &load_queue.requests[tail];
    if (request->state == LOAD_FREE) {
        load_request_reset(request);
        request->state = LOAD_QUEUED;
        request->kind = UNLOAD_RANGE;
        request->start = low;
        request->end = high;
        load_queue.tail = (tail + 1) % LOAD_REQUESTS;
    }
    file_list_clear(&load_list);
    file_list_add_kind_row(&load_list, UNIT_ITEM, ITEM_HAND, ROW_CHOSEN);
    load_queue_list_at(low, high);
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    row_choices_clear_unpinned();
}

void stage_files_queue(unsigned short map, unsigned short stage, int reserve,
                       const unsigned int *space,
                       const unsigned int *placements,
                       const unsigned int *event_offsets,
                       const unsigned int *list)
{
    // listed only to learn whether the space keeps a stage
    unsigned short kept[STAGES];
    file_list_clear(&load_list);
    // @hack link: event_offsets only passes through, unread, and could be
    // dropped. it holds in place the word each caller pushes for it
    load_list_add_placements(space, stage, reserve, placements, event_offsets);
    if (!space_kept_stages_collect(space, kept, STAGES)) {
        load_list_add_kinds(list, stage);
    }
    load_queue_list(map, stage);
}

void stage_files_queue_bound(unsigned short map, unsigned short stage,
                             int reserve, const unsigned int *space,
                             const unsigned int *placements,
                             const unsigned int *event_offsets,
                             const unsigned int *list)
{
    file_list_clear(&load_list);
    // @hack link: event_offsets only passes through, unread, and could be
    // dropped. it holds in place the word each caller pushes for it
    load_list_add_placements(space, stage, reserve, placements, event_offsets);
    load_list_add_kinds(list, stage);
    load_queue_bound_list(map, stage);
}

void stage_load_blocking(unsigned short map, unsigned short stage)
{
    // listed only to learn whether the space keeps a stage
    unsigned short kept[STAGES];
    file_list_clear(&load_list);
    load_list_add_placements(
        map_sections[MAP_SECTION_SPACE], stage, stage_reserve(stage),
        map_sections[MAP_SECTION_PLACEMENTS], map_sections[MAP_SECTION_EVENTS]);
    if (!space_kept_stages_collect(map_sections[MAP_SECTION_SPACE], kept,
                                   STAGES)) {
        load_list_add_kinds(map_sections[MAP_SECTION_FAMILIES], stage);
    }
    if (!file_list_is_resident(0, 0, &load_list, stage, 0)) {
        load_cover_start();
        world_paused = 1;
        tasks_hold(play_tasks);
        if (game_mode_running != MODE_MISSION_PLAY &&
            (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
            tasks[RUMBLE_TASK].flags |= TASK_HELD;
        }
        play_hold = PLAY_TASKS_HELD;
        load_queue_list(map, stage);
        while (load_queue_busy_inline()) {
            task_yield(1);
            load_cover_queue();
        }
        file_blocks_keep_owner(stage);
        // @hack redundant: a second wait, on a queue the first left empty
        while (load_queue_busy_inline()) {
            task_yield(1);
            load_cover_queue();
        }
        tasks_release_after_load();
        load_cover_end();
    } else if (!file_list_is_resident(0, 0, &load_list, stage, 1)) {
        file_blocks_keep_owner(stage);
    }
    if (stage_build(map, stage, map_sections[MAP_SECTION_SPACE]) ==
        STAGE_BUILD_DONE) {
        stage_rooms_take(stage, map_sections[MAP_SECTION_ROOMS]);
        stage_collision_rebuild(stage);
        stage_pieces_hide(stage);
    }
}

void player_files_change(unsigned char set)
{
    if (saved_game.player_set_chosen < PLAYER_SET_NONE) {
        set = saved_game.player_set_chosen;
    }
    if (set >= PLAYER_SET_NONE || set == saved_game.player_set) {
        return;
    }
    saved_game.player_set = set;
    file_list_clear(&load_list);
    file_list_add_kind_row(&load_list, UNIT_CHARACTER, CHAR_RYU, ROW_CHOSEN);
    if (!file_list_is_resident(0, 0, &load_list, FILE_KEY_NONE, 0)) {
        FileAddress low = (FileAddress)loaded_files[LOADED_PLAYER_FILES].data;
        FileAddress high =
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data;
        tasks_hold_for_load();
        Unit *player = &units[0];
        player->file = 0;
        if (player->model) {
            model_release(player->model);
            player->model = 0;
        }
        if (player->second_model) {
            model_release(player->second_model);
            player->second_model = 0;
        }
        player->motion_file = 0;
        player->sound_bank = 0;
        file_blocks_set_kept_in_range(low, high, 0);
        load_queue_unload_range(low, high);
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        load_queue_list_at(low, high);
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        file_blocks_set_kept_in_range(low, high, 1);
        // @hack redundant: a second wait, on a queue the first left empty
        while (load_queue_busy_inline()) {
            task_yield(1);
        }
        unit_bind(player);
        tasks_release_after_load();
    } else {
        file_blocks_set_kept_in_range(
            (FileAddress)loaded_files[LOADED_PLAYER_FILES].data,
            (FileAddress)loaded_files[LOADED_PLAYER_FILES + 1].data, 1);
    }
}

// @hack link: map_file_of_kind_address is written out instead of called. this
// holds in place room_placements_run in map/placement.cpp, which inlines
// group_setup_take_from_frame
void group_setup_take_from_frame(unsigned char frame, int group, int index)
{
    GroupSetup **file = (GroupSetup **)file_of_kind_address(
        FILE_GROUPS, (FileAddress)loaded_files[LOADED_MAP_FILES + frame].data,
        (FileAddress)loaded_files[LOADED_MAP_FILES + 1 + frame].data);
    if (file) {
        group_setup_take_from_file(file, group, index);
    } else {
        group_setup_take_builtin(index, group);
    }
}
