#ifndef EVENT_CONDITIONS_H
#define EVENT_CONDITIONS_H
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"

struct Event;

// start with every unit selected. each unit test removes failures from the
// selection. return the last test result, or true for an empty group. held
// contains the result so far and starts true
//
// next points to the following EVENT_AND, EVENT_OR or EVENT_ACTIONS.
// unknown opcodes stall the interpreter
bool event_conditions_run(unsigned char held, Event *event, unsigned int *words,
                          unsigned int **next);

// each operand occupies one word. item IDs pass through unit_kind_remap
// except in CONDITION_PLAYER_BOX_ITEM and CONDITION_PLAYER_BOX_FACING_ITEM
enum ConditionCode {
    CONDITION_EVENT_STATE = 0x82000009,
    // index 0xff is past saved_game.event_flags, and reads level_states[0]
    CONDITION_EVENT_FLAG = 0x8200000a,
    CONDITION_PLAY_SECONDS = 0x8200000b,
    CONDITION_EVENT_SPENT_SECONDS = 0x8200000c,
    CONDITION_LOCAL_TIME = 0x8200000d,
    // compare Event.held_steps, the steps in a row that earlier groups held
    CONDITION_HELD_STEPS = 0x8200000e,
    CONDITION_UNITS_FAMILY_KIND = 0x8200000f,
    CONDITION_UNITS_FAMILY = 0x82000010,
    CONDITION_UNITS_NUMBER = 0x82000011,
    CONDITION_UNITS_TAG_AT_LEAST = 0x82000012,
    CONDITION_UNITS_SIDE = 0x82000013,
    CONDITION_UNITS_COUNT = 0x82000014,
    CONDITION_UNITS_MOVE = 0x82000015,
    CONDITION_UNITS_IN_HOLD = 0x82000016,
    CONDITION_UNITS_GROUP = 0x82000017,
    CONDITION_UNITS_SPENT = 0x82000018,
    CONDITION_UNITS_DEFEAT_UNCOUNTED = 0x82000019,
    CONDITION_UNITS_HEALTH = 0x8200001a,
    CONDITION_UNITS_HEALTH_WORD = 0x8200001b,
    CONDITION_UNITS_HEALTH_PERCENT = 0x8200001c,
    CONDITION_UNITS_HEALTH_WORD_PERCENT = 0x8200001d,
    CONDITION_UNITS_NEAR_POINT = 0x8200001e,
    CONDITION_UNITS_IN_BOX = 0x8200001f,
    CONDITION_UNITS_NEAR_LISTED_POINT = 0x82000020,
    CONDITION_UNITS_NEAR_UNIT = 0x82000021,
    CONDITION_UNITS_IN_UNIT_BOX = 0x82000022,
    CONDITION_UNITS_FACING = 0x82000023,
    CONDITION_UNITS_FACING_LISTED = 0x82000024,
    CONDITION_UNITS_FACING_UNIT = 0x82000025,
    CONDITION_UNITS_FACING_POINT = 0x82000026,
    CONDITION_UNITS_VOLUME = 0x82000027,
    CONDITION_UNITS_ROOM = 0x82000028,
    CONDITION_UNITS_HIT_BY_SEGMENT = 0x82000029,
    CONDITION_UNITS_ITEM_HELD = 0x8200002a,
    CONDITION_UNITS_ITEM_COUNT = 0x8200002b,
    CONDITION_UNITS_ITEM_FULL = 0x8200002c,
    CONDITION_UNITS_PAIRED = 0x8200002d,
    CONDITION_PLAYER_BOX_ITEM = 0x8200002e,
    CONDITION_PLAYER_BOX_FACING_ITEM = 0x8200002f,
    CONDITION_PLAYER_UNIT_BOX_FACING_ITEM = 0x82000030,
    CONDITION_UNITS_SLOT_ITEM = 0x82000031,
    CONDITION_UNITS_OPEN_PRESSED = 0x82000032,
    CONDITION_UNITS_ACTION_OPEN = 0x82000033,
    CONDITION_UNITS_MARK_WITHIN = 0x82000034,
    CONDITION_PLAYER_STICK = 0x82000035,
    CONDITION_PLAYER_STICK_LISTED = 0x82000036,
    CONDITION_PLAYER_STICK_TOWARD_UNIT = 0x82000037,
    CONDITION_PLAYER_STICK_TOWARD_POINT = 0x82000038,
    CONDITION_TEXT_BOXES_IDLE = 0x82000039,
    CONDITION_CAMERA_MODE_FOLLOW = 0x8200003a,
    CONDITION_CAMERA_SPHERE = 0x8200003b,
    CONDITION_CAMERA_BOX = 0x8200003c,
    CONDITION_ROOM_READY = 0x8200003d,
    CONDITION_LOAD_QUEUE_BUSY = 0x8200003e,
    CONDITION_STAGE_FILES_LOADING = 0x8200003f,
    CONDITION_STAGE_LOADED = 0x82000040,
    CONDITION_SCENE_LOADING = 0x82000041,
    CONDITION_PRELOAD_BUSY = 0x82000042,
    CONDITION_FILE_HEAP_OWNER_AT_EDGE = 0x82000043,
    CONDITION_CHAPTER = 0x82000044,
    CONDITION_CHAPTER_AT_LEAST = 0x82000045,
    CONDITION_CHAPTER_AT_MOST = 0x82000046,
    CONDITION_LEVEL_STATE = 0x82000047,
    // its level must be below LEVEL_NONE (game/level.h). CONDITION_LEVEL_STATE
    // fails for any other
    CONDITION_LEVEL_COUNT = 0x82000048,
    CONDITION_PUZZLE_NOT_RUNNING = 0x82000049,
    CONDITION_PUZZLE_SOLVED = 0x8200004a,
    CONDITION_MAP_MARK = 0x8200004b,
    CONDITION_SHOP_CHANGED = 0x8200004c,
    // set the AI group for CONDITION_COUNT_GROUP_MEMBERS. it always holds
    CONDITION_COUNT_GROUP = 0x8200004d,
    CONDITION_COUNT_GROUP_MEMBERS = 0x8200004e,
    CONDITION_PLAYER_PAD_BUTTON = 0x8200004f,
    CONDITION_STORY_CHAPTER = 0x82000050,
    CONDITION_DIFFICULTY = 0x82000051,
    CONDITION_SCENE_SKIPPED = 0x82000052,
    CONDITION_MOVIE_14_PLAYED = 0x82000053,
    CONDITION_PLAY_RETRIED = 0x82000054,
    CONDITION_CHANCE = 0x82000055
};

// wildcard unit number
#define CONDITION_ANY_NUMBER 0xff
// listed points hold x, y, z and distance as floats. listed directions
// hold x, y, z angles and a limit as integers
#define CONDITION_RECORD_SIZE 16

// at_most selects <= or, when clear, >=. inside selects the interior of a
// box or sphere. pass Event.selected to each unit filter. it clears failing
// units and returns true if any passed

bool units_filter_family_kind(unsigned char *selected, unsigned char family,
                              unsigned short kind);
bool units_filter_family(unsigned char *selected, unsigned char family);
// UNIT_FREE_NUMBER_FIRST matches itself and every number above it
bool units_filter_number(unsigned char *selected, unsigned char number);
bool units_filter_tag_at_least(unsigned char *selected, unsigned char tag);
// characters and items of a side
bool units_filter_side(unsigned char side, unsigned char *selected);
// compare the number of units selected with count
bool units_count_test(const unsigned char *selected, int count,
                      unsigned char at_most);

// select move class, subclass or move ID. _CHANGED also requires a
// different value from two steps ago
#define MOVE_TEST_CLASS 0
#define MOVE_TEST_SUBCLASS 1
// for a character, the value is a slot of its moves (unit_move_for_slot)
#define MOVE_TEST_MOVE 2
#define MOVE_TEST_CLASS_CHANGED 3
#define MOVE_TEST_SUBCLASS_CHANGED 4
#define MOVE_TEST_MOVE_CHANGED 5

// equal selects matching values. clearing it selects nonmatches
bool units_filter_move(unsigned char equal, unsigned short which,
                       unsigned short value, unsigned char *selected);
// match hold status
bool units_filter_in_hold(unsigned char hold, unsigned char *selected);
// characters in an AI group. GROUP_NO_ID passes none
bool units_filter_group(unsigned short group, unsigned char *selected);
// spent characters according to unit_is_spent
bool units_filter_spent(unsigned char *selected);
bool units_filter_defeat_uncounted(unsigned char *selected);
// characters whose health_total meets the bound health
bool units_filter_health(bool at_most, unsigned char *selected,
                         unsigned short health);
// word must be below HEALTH_WORDS. unused words count as HEALTH_UNUSED
bool units_filter_health_word(unsigned char *selected, unsigned char at_most,
                              unsigned short health, unsigned char word);
// percentage of maximum health for the character or a single word
bool units_filter_health_percent(unsigned char *selected, bool at_most,
                                 float percent);
bool units_filter_health_word_percent(unsigned char *selected, bool at_most,
                                      unsigned char word, float percent);

// positions and directions use map space unless specified. listed records
// start at an offset from map_file_base. boxes extend from the corner along
// local axes rotated in Y, X, Z order by angles in degrees. directions use
// the same rotation order on +Z with math/angle.h units. a unit faces along
// the Z axis of matrices[0]. limit is at most ANGLE_HALF_TURN
//
// any matching reference unit can satisfy a test, even when at_most or inside
// is clear. Ryu fails the near point, in box and in unit box filters during
// moves on list 0x44

// units near a point. range_squared is the square of the distance
bool units_filter_near_point(bool at_most, float x, float y, float z,
                             float range_squared, unsigned char *selected);
bool units_filter_in_box(bool inside, float x, float y, float z, float size_x,
                         float size_y, float size_z, float angle_x,
                         float angle_y, float angle_z, unsigned char *selected);
// listed point records store the unsquared distance
bool units_filter_near_listed_point(bool at_most, int offset, int index,
                                    unsigned char *selected);
// units near another unit of family, kind and number
bool units_filter_near_unit(bool at_most, unsigned char family,
                            unsigned short kind, unsigned char number,
                            float range_squared, unsigned char *selected);
// test the box in the reference unit's local frame
bool units_filter_in_unit_box(bool inside, unsigned char family,
                              unsigned short kind, unsigned char number,
                              float x, float y, float z, float size_x,
                              float size_y, float size_z, float angle_x,
                              float angle_y, float angle_z,
                              unsigned char *selected);
// units that face within limit of a direction
bool units_filter_facing(bool at_most, int x, int y, int z, int limit,
                         unsigned char *selected);
bool units_filter_facing_listed(bool at_most, int offset, int index,
                                unsigned char *selected);
// already at the destination passes regardless of at_most
bool units_filter_facing_unit(bool at_most, unsigned char family,
                              unsigned short kind, unsigned char number,
                              int limit, unsigned char *selected);
bool units_filter_facing_point(unsigned char *selected, bool at_most, float x,
                               float y, float z, int limit);
bool units_filter_volume(unsigned char *selected, unsigned char volume);
bool units_filter_room(unsigned char *selected, unsigned char room);
// test CONTACT_LIST_PUSH marks against the segment with the supplied radius
bool units_filter_hit_by_segment(float from_x, float from_y, float from_z,
                                 float to_x, float to_y, float to_z,
                                 float radius, unsigned char *selected);

// inventory tests apply only to SIDE_PLAYER characters. units_item_count_test
// and units_item_full_test clear every selection flag even on success. later
// tests in the same group see an empty selection, and so do the actions after
// the last group

// match inventory presence against held
bool units_filter_item_held(bool held, unsigned short item,
                            unsigned char *selected);
bool units_item_count_test(bool at_most, unsigned short item,
                           unsigned char count, unsigned char *selected);
// an item is full at its count limit. ITEM_COUNT_UNLIMITED never qualifies
bool units_item_full_test(bool full, unsigned short item,
                          unsigned char *selected);

// match contact with the specified unit this step against paired
bool units_filter_paired(bool paired, unsigned char family, unsigned short kind,
                         unsigned char number, unsigned char *selected);
// characters whose pad pressed PAD_X this step, while they may break off and no
// mark of another side is near (unit_open_pressed, character/query.h)
bool units_filter_open_pressed(unsigned char *selected);
// require an enabled character that can break off its action. the player
// also needs player_control and must not be the first owner of a pause-blocking
// item or of ITEM_FU_SYURI while that item is unavailable
bool units_filter_action_open(unsigned char *selected);
// within asks for characters with another side's mark inside
// OTHERS_MARK_RADIUS, or when 0 for characters with none
// (unit_others_mark_within, character/query.h)
bool units_filter_mark_within(unsigned char within, unsigned char *selected);
// characters that hold an item in a slot. ITEM_NONE passes none
bool units_filter_slot_item(unsigned char *selected, unsigned char slot,
                            unsigned short item);

// the stick tests compare limit with the angle between a direction and the way
// the stick pushes the player. each fails while the stick is at rest
bool player_stick_test(bool at_most, int x, int y, int z, int limit);
bool player_stick_listed_test(bool at_most, int offset, int index);
// use the bearing to a unit or point. a player already there passes even
// with the stick at rest
bool player_stick_toward_unit_test(bool at_most, unsigned char family,
                                   unsigned short kind, unsigned char number,
                                   int limit);
bool player_stick_toward_point_test(bool at_most, float x, float y, float z,
                                    int limit);

// consume the pending item while the player is inside the box. a matching
// pending ID passes even when the inventory count is zero
bool player_box_item_spend(unsigned short item, float x, float y, float z,
                           float size_x, float size_y, float size_z,
                           float angle_x, float angle_y, float angle_z);
// also require the player to face within limit of the specified direction
bool player_box_facing_item_spend(unsigned short item, float x, float y,
                                  float z, float size_x, float size_y,
                                  float size_z, float angle_x, float angle_y,
                                  float angle_z, int turn_x, int turn_y,
                                  int turn_z, int limit);
// place the box relative to the first matching unit. CONDITION_ANY_NUMBER
// is literal here. a missing reference unit leaves the item unspent
bool player_unit_box_facing_item_spend(
    unsigned short item, unsigned char family, unsigned short kind,
    unsigned char number, float x, float y, float z, float size_x, float size_y,
    float size_z, float angle_x, float angle_y, float angle_z, int turn_x,
    int turn_y, int turn_z, int limit);

// clear idle, busy, loading or loaded to test the opposite state

// the text boxes are idle while MAIN_BOX shows all of its text, and the message
// strip and window are closed
bool text_boxes_idle_test(unsigned char idle);
bool camera_sphere_test(bool inside, float x, float y, float z,
                        float range_squared);
bool camera_box_test(bool inside, float x, float y, float z, float size_x,
                     float size_y, float size_z, float angle_x, float angle_y,
                     float angle_z);
bool load_queue_busy_test(bool busy);
// loading lasts until the stage and placement files are resident.
// this test overwrites load_list with those files
bool stage_files_loading_test(unsigned char loading, unsigned short stage);
// a stage is loaded while stage_find finds it (stage/stage.h)
bool stage_loaded_test(unsigned char loaded, unsigned short stage);
// out-of-range marks and values fail both equality and inequality tests
bool map_mark_test(unsigned char equal, unsigned short row,
                   unsigned char column, unsigned char value);

// button IDs used in event scripts
#define BUTTON_START 0
#define BUTTON_BACK 1
#define BUTTON_LEFT_THUMB 2
#define BUTTON_RIGHT_THUMB 3
#define BUTTON_UP 4
#define BUTTON_DOWN 5
#define BUTTON_LEFT 6
#define BUTTON_RIGHT 7
#define BUTTON_A 8
#define BUTTON_B 9
#define BUTTON_X 10
#define BUTTON_Y 11
#define BUTTON_BLACK 12
#define BUTTON_WHITE 13
#define BUTTON_LEFT_TRIGGER 14
#define BUTTON_RIGHT_TRIGGER 15
#define BUTTON_X_TOO 16 // the same button as BUTTON_X
#define BUTTON_A_OR_X 17

// what player_pad_button_test asks of a button
#define BUTTON_TEST_HELD 0
#define BUTTON_TEST_PRESSED 1 // in Pad.pressed_lately
#define BUTTON_TEST_RELEASED 2

// BUTTON_TEST_PRESSED sets event_pad_pressed on a match. the test always
// uses the player's controller and ignores pad
bool player_pad_button_test(unsigned char pad, unsigned char button,
                            unsigned char test);

// rotate offset into local box axes and test it relative to the corner
//
// @hack link: __forceinline keeps box_holds inlined in all six callers
__forceinline bool box_holds(Vector *offset, float size_x, float size_y,
                             float size_z, float angle_x, float angle_y,
                             float angle_z)
{
    matrix_push_base();
    matrix_rotate_y(angle_from_degrees(angle_y));
    matrix_rotate_x(angle_from_degrees(angle_x));
    matrix_rotate_z(angle_from_degrees(angle_z));
    matrix_invert_rigid();
    matrix_transform_direction(&matrix_current, &offset->x, &offset->x);
    matrix_pop(1);
    bool within = true;
    if (offset->x > size_x || offset->x < 0.0F) {
        within = false;
    }
    if (offset->y > size_y || offset->y < 0.0F) {
        within = false;
    }
    if (offset->z > size_z || offset->z < 0.0F) {
        within = false;
    }
    return within;
}
// convert the angles to a world-space direction
//
// @hack link: __forceinline keeps map_direction_get inlined in all six callers
__forceinline void map_direction_get(Vector *direction, int x, int y, int z)
{
    point_set(direction, 0.0F, 0.0F, 1.0F);
    matrix_push_base();
    matrix_copy_rotation(&matrix_current.m[0],
                         &map_frames[map_frame_current].to_world.m[0]);
    matrix_rotate_y(y);
    matrix_rotate_x(x);
    matrix_rotate_z(z);
    matrix_transform_direction(&matrix_current, &direction->x, &direction->x);
    matrix_pop(1);
}

#endif
