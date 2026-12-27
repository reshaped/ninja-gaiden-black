// world condition tests for events: text boxes, camera, loads, map marks and
// player pad. this file also holds units_filter_slot_item

#include "camera/view.h"
#include "character/info.h"
#include "event/conditions.h"
#include "event/event.h"
#include "file/list.h"
#include "file/load.h"
#include "input/pad.h"
#include "item/table.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/load_list.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "stage/stage.h"
#include "ui/message_window.h"
#include "ui/text_box.h"
#include "unit/unit.h"

int event_pad_pressed;

bool units_filter_slot_item(unsigned char *selected, unsigned char slot,
                            unsigned short item)
{
    bool result = false;
    for (int i = 0; i < UNITS; i++) {
        if (selected[i]) {
            selected[i] = 0;
            // @hack spelling: item is tested with < ITEM_NONE, not != ITEM_NONE
            if (slot < CHARACTER_SLOTS && item < ITEM_NONE &&
                units[i].family == UNIT_CHARACTER) {
                unsigned char record = units[i].record;
                // the UNITS check alone is too loose for character_infos.
                // unit_place_find allocates records below CHARACTERS
                if (record < UNITS) {
                    CharacterInfo *info = &character_infos[record];
                    if (info->in_use && item == info->slot_items[slot]) {
                        result = true;
                        selected[i] = 1;
                    }
                }
            }
        }
    }
    return result;
}

bool text_boxes_idle_test(unsigned char idle)
{
    bool result = false;
    int boxes_idle = !text_boxes[MAIN_BOX].label.cut &&
                     !text_boxes[MAIN_BOX].label.revealing &&
                     message_strip_state == MESSAGE_CLOSED &&
                     message_window_state == MESSAGE_CLOSED;
    if (idle == boxes_idle) {
        result = true;
    }
    return result;
}

bool camera_sphere_test(bool inside, float x, float y, float z,
                        float range_squared)
{
    bool result = false;
    // @hack spelling: work packs the camera position and the offset of the
    // centre from it into one array. two Vector locals can hold them
    Vector work[2];
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &work[0].x, &camera.position.x);
    matrix_pop(1);
    work[1].x = x - work[0].x;
    work[1].y = y - work[0].y;
    work[1].z = z - work[0].z;
    float distance_squared = vector_dot_inline(&work[1], &work[1]);
    // @hack spelling: each arm sets result. a single return can pick the
    // test with ?:
    if (inside) {
        if (distance_squared <= range_squared) {
            result = true;
        }
    } else if (distance_squared >= range_squared) {
        result = true;
    }
    return result;
}

bool camera_box_test(bool inside, float x, float y, float z, float size_x,
                     float size_y, float size_z, float angle_x, float angle_y,
                     float angle_z)
{
    bool result = false;
    Vector point;
    matrix_push(&map_frames[map_frame_current].from_world);
    matrix_transform_point(&matrix_current, &point.x, &camera.position.x);
    matrix_pop(1);
    point_set(&point, point.x - x, point.y - y, point.z - z);
    bool within =
        box_holds(&point, size_x, size_y, size_z, angle_x, angle_y, angle_z);
    if (inside == within) {
        result = true;
    }
    return result;
}

bool load_queue_busy_test(bool busy)
{
    bool result = false;
    if (busy == load_queue_busy()) {
        result = true;
    }
    return result;
}

bool stage_files_loading_test(unsigned char loading, unsigned short stage)
{
    bool result = false;
    file_list_clear(&load_list);
    load_list_add_placements(
        map_sections[MAP_SECTION_SPACE], stage, stage_reserve(stage),
        map_sections[MAP_SECTION_PLACEMENTS], map_sections[MAP_SECTION_EVENTS]);
    if (loading != file_list_is_resident(0, 0, &load_list, stage, 0)) {
        result = true;
    }
    return result;
}

bool stage_loaded_test(unsigned char loaded, unsigned short stage)
{
    bool result = false;
    if (loaded == (stage_find(stage) != STAGE_NONE)) {
        result = true;
    }
    return result;
}

bool map_mark_test(unsigned char equal, unsigned short row,
                   unsigned char column, unsigned char value)
{
    bool result = false;
    if (row >= MAP_MARK_ROWS || column >= MAP_MARK_COLUMNS ||
        value >= MAP_MARK_VALUES) {
        result = false;
    } else if (equal == 1) {
        if (value == saved_game.map_marks[row][column]) {
            result = true;
        }
    } else if (equal == 0) {
        if (value != saved_game.map_marks[row][column]) {
            result = true;
        }
    }
    return result;
}

bool player_pad_button_test(unsigned char pad, unsigned char button,
                            unsigned char test)
{
    bool result = false;
    int mask = 0;
    int buttons = 0;
    unsigned char port = player_pads[0];
    switch (test) {
    case BUTTON_TEST_HELD:
        buttons = pads[port].held;
        break;
    case BUTTON_TEST_PRESSED:
        buttons = pads[port].pressed_lately;
        break;
    case BUTTON_TEST_RELEASED:
        buttons = pads[port].released;
        break;
    }
    // @hack link: sharing this switch with action_pad_button_wait through a
    // helper changes the code generated for event_conditions_run
    switch (button) {
    case BUTTON_START:
        mask = PAD_START;
        break;
    case BUTTON_BACK:
        mask = PAD_BACK;
        break;
    case BUTTON_LEFT_THUMB:
        mask = PAD_LEFT_THUMB;
        break;
    case BUTTON_RIGHT_THUMB:
        mask = PAD_RIGHT_THUMB;
        break;
    case BUTTON_UP:
        mask = PAD_UP;
        break;
    case BUTTON_DOWN:
        mask = PAD_DOWN;
        break;
    case BUTTON_LEFT:
        mask = PAD_LEFT;
        break;
    case BUTTON_RIGHT:
        mask = PAD_RIGHT;
        break;
    case BUTTON_A:
        mask = PAD_A;
        break;
    case BUTTON_B:
        mask = PAD_B;
        break;
    case BUTTON_X:
        mask = PAD_X;
        break;
    case BUTTON_Y:
        mask = PAD_Y;
        break;
    case BUTTON_BLACK:
        mask = PAD_BLACK;
        break;
    case BUTTON_WHITE:
        mask = PAD_WHITE;
        break;
    case BUTTON_LEFT_TRIGGER:
        mask = PAD_LEFT_TRIGGER;
        break;
    case BUTTON_RIGHT_TRIGGER:
        mask = PAD_RIGHT_TRIGGER;
        break;
    case BUTTON_X_TOO:
        mask = PAD_X;
        break;
    case BUTTON_A_OR_X:
        mask = PAD_A | PAD_X;
        break;
    }
    if (buttons & mask) {
        result = true;
        if (test == BUTTON_TEST_PRESSED) {
            event_pad_pressed = 1;
        }
    }
    return result;
}
