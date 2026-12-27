// place the player at the map entrance and apply starting or saved equipment

#include "file/pointer_word.h"
#include "character/info.h"
#include "character/move.h"
#include "event/template.h"
#include "file/rows.h"
#include "game/chapter.h"
#include "game/world.h"
#include "item/carried.h"
#include "item/table.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/placement.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "save/player_state.h"
#include "save/saved_game.h"
#include "save/watched_totals.h"
#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/unit.h"

void player_start_place(bool place, MapPlacement *start, unsigned int *words)
{
    if (units[0].family != UNIT_NO_FAMILY) {
        return;
    }
    // @bug memory: a start that tests the chapter has its commands one word
    // later. this takes size[2] as their offset
    //
    // @hack type: commands holds its offset as a pointer, not as an int added
    // to map_file_base()
    unsigned int *commands = WORD_AS_POINTER(unsigned int *, start->commands);
    if (!commands) {
        return;
    }
    commands = (unsigned int *)((char *)commands + map_file_base());
    unit_reset(&template_unit);
    character_info_reset(&template_info);
    row_choices_clear_unpinned();
    while (*commands != PLACEMENT_END) {
        switch (*commands++) {
        case PLACEMENT_UNIT:
            template_unit.family = (unsigned char)*commands++;
            template_unit.kind = (unsigned short)*commands++;
            template_unit.number =
                unit_free_number(template_unit.family, template_unit.kind);
            break;
        case PLACEMENT_KIND_ROW: {
            unsigned char family = (unsigned char)*commands++;
            unsigned short kind = (unsigned short)*commands++;
            unsigned char row = (unsigned char)*commands++;
            kind_row_choice_set(family, kind, row, false);
            break;
        }
        case PLACEMENT_HEALTH_WORD: {
            unsigned char word = (unsigned char)*commands++;
            unsigned short health = (unsigned short)*commands++;
            template_info.health_max[word] = health;
            template_info.health[word] = health;
            break;
        }
        case PLACEMENT_POINTS: {
            unsigned short points = (unsigned short)*commands++;
            template_info.points_max = points;
            template_info.points = points;
            break;
        }
        case PLACEMENT_HANG: {
            unsigned char family = (unsigned char)*commands++;
            unsigned short kind = (unsigned short)*commands++;
            unsigned char number = (unsigned char)*commands++;
            unsigned char part = (unsigned char)*commands++;
            unsigned char carrier = unit_find(family, kind, number);
            if (carrier < UNITS) {
                template_unit.carrier = carrier;
                template_unit.carrier_part = part;
            }
            break;
        }
        case PLACEMENT_COLORING:
            template_unit.coloring = (unsigned char)*commands++;
            break;
        case PLACEMENT_NUMBER:
            template_unit.number = (unsigned char)*commands++;
            break;
        case PLACEMENT_TAG:
            template_unit.tag = (unsigned char)*commands++;
            break;
        case PLACEMENT_SIDE:
            if (template_unit.family == UNIT_CHARACTER) {
                template_info.side = (unsigned char)*commands++;
            } else {
                commands++;
            }
            break;
        case PLACEMENT_POSITION: {
            float x = *(float *)commands++;
            float y = *(float *)commands++;
            float z = *(float *)commands++;
            point_set(&template_unit.positions[0], x, y, z);
            break;
        }
        case PLACEMENT_POSITION_LISTED: {
            int count = 0;
            int fixed = *commands++;
            // @hack type: points holds the list offset as a pointer, as do the
            // two lists below, not as an int added to map_file_base()
            MapPlacementPoint *points =
                WORD_AS_POINTER(MapPlacementPoint *, *commands++);
            points = (MapPlacementPoint *)((char *)points + map_file_base());
            while (points[count].w != PLACEMENT_POINTS_END) {
                count++;
            }
            int chosen = placement_choose(fixed, count);
            point_set(&template_unit.positions[0], points[chosen].x,
                      points[chosen].y, points[chosen].z);
            break;
        }
        case PLACEMENT_TURN: {
            int about_x = *commands++;
            int about_y = *commands++;
            int about_z = *commands++;
            matrix_push_base();
            matrix_rotate_y(about_y);
            matrix_rotate_x(about_x);
            matrix_rotate_z(about_z);
            matrix_current_get(&template_unit.matrices[0]);
            matrix_pop(1);
            break;
        }
        case PLACEMENT_TURN_LISTED: {
            int count = 0;
            int fixed = *commands++;
            MapPlacementAngles *angles =
                WORD_AS_POINTER(MapPlacementAngles *, *commands++);
            angles = (MapPlacementAngles *)((char *)angles + map_file_base());
            while (angles[count].end != PLACEMENT_ANGLES_END) {
                count++;
            }
            int chosen = placement_choose(fixed, count);
            matrix_push_base();
            matrix_rotate_y(angles[chosen].y);
            matrix_rotate_x(angles[chosen].x);
            matrix_rotate_z(angles[chosen].z);
            matrix_current_get(&template_unit.matrices[0]);
            matrix_pop(1);
            break;
        }
        case PLACEMENT_START_MOVE: {
            unsigned short move = (unsigned short)*commands++;
            if (template_unit.family == UNIT_CHARACTER) {
                move |= UNIT_START_SLOT;
            }
            template_unit.start_move = move;
            break;
        }
        case PLACEMENT_START_MOVE_LISTED: {
            int count = 0;
            int fixed = *commands++;
            unsigned short *moves =
                WORD_AS_POINTER(unsigned short *, *commands++);
            moves = (unsigned short *)((char *)moves + map_file_base());
            while (moves[count] != MOVE_NONE) {
                count++;
            }
            int chosen = placement_choose(fixed, count);
            unsigned short move = moves[chosen];
            if (template_unit.family == UNIT_CHARACTER) {
                move |= UNIT_START_SLOT;
            }
            template_unit.start_move = move;
            break;
        }
        case PLACEMENT_SLOT_ITEM: {
            int slot = *commands++;
            unsigned int listed = *commands++;
            int item = unit_kind_remap(UNIT_ITEM, listed);
            if (template_unit.family == UNIT_CHARACTER && item < ITEM_NONE) {
                template_info.slot_items[slot] = item;
            }
            break;
        }
        case PLACEMENT_PLACE:
            commands++;
            if (template_unit.family != UNIT_NO_FAMILY) {
                // @hack redundant: unit_place_find overwrites both zeros
                unsigned char index = 0;
                unsigned char record = 0;
                Matrix *to_world = &map_frames[map_frame_current].to_world;
                matrix_push(to_world);
                matrix_current_transform_point_in_place(
                    &template_unit.positions[0].x);
                matrix_pop(1);
                matrix_push_base();
                matrix_copy_rotation(matrix_current.m, to_world->m);
                matrix_product(&matrix_current, &template_unit.matrices[0],
                               &matrix_current);
                matrix_current_get(&template_unit.matrices[0]);
                matrix_pop(1);
                if (unit_place_find(template_unit.family, template_unit.kind,
                                    template_unit.number, &index, &record) &&
                    template_unit.family == UNIT_CHARACTER) {
                    template_unit.record = record;
                    unit_create_character(index, &template_unit,
                                          &template_info);
                    // unit_hang_in_place refuses characters, so none hangs
                    if (template_unit.carrier != UNIT_NONE) {
                        unit_hang_in_place(units[template_unit.carrier].family,
                                           units[template_unit.carrier].kind,
                                           units[template_unit.carrier].number,
                                           template_unit.carrier_part, index);
                    }
                }
            }
            row_choices_clear_unpinned();
            break;
        }
    }
    row_choices_clear_unpinned();
    if (words && character_infos[0].in_use) {
        CharacterInfo *player = &character_infos[0];
        unsigned int *cursor = words;
        while (*cursor != START_COMMAND_END) {
            switch (*cursor++) {
            case START_COMMAND_HEALTH: {
                unsigned char word = (unsigned char)*cursor++;
                unsigned short most = (unsigned short)*cursor++;
                unsigned short health = (unsigned short)*cursor++;
                player->health_max[word] = most;
                player->health[word] = health;
                break;
            }
            case START_COMMAND_POINTS: {
                unsigned short most = (unsigned short)*cursor++;
                unsigned short points = (unsigned short)*cursor++;
                player->points_max = most;
                player->points = points;
                break;
            }
            case START_COMMAND_SLOT_ITEM: {
                unsigned char slot = (unsigned char)*cursor++;
                unsigned short listed = (unsigned short)*cursor++;
                unsigned short item = unit_kind_remap(UNIT_ITEM, listed);
                if (item < ITEM_NONE) {
                    player->slot_items[slot] = item;
                }
                break;
            }
            }
        }
        player->health_max_total = 0;
        player->health_total = 0;
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (player->health_max[i] != HEALTH_UNUSED) {
                player->health_max_total += player->health_max[i];
                player->health_total += player->health[i];
            }
        }
        watched_changed[WATCHED_PLAYER_SLOT_ITEMS] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH_MAX] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH_MAX_TOTAL] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        watched_changed[WATCHED_PLAYER_POINTS_MAX] = 1;
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
    }
    player_state_restore(place);
    for (int i = 0; i < CHARACTER_SLOTS; i++) {
        unsigned short item = character_infos[0].slot_items[i];
        if (item != ITEM_NONE) {
            inventory_give_first(item);
            character_item_equip(i, 0, item);
            saved_game.slot_blocks[i] =
                (unsigned short ***)data_item_motion_block(
                    i, character_infos[0].slot_items[i]);
        }
    }
}
