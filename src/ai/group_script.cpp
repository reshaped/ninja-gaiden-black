// each command starts with an opcode byte followed by its operands. zero ends
// the script

#include <string.h>
#include "ai/decision.h"
#include "ai/group.h"
#include "ai/route.h"
#include "character/decision_block.h"
#include "character/hand.h"
#include "character/state.h"
#include "item/table.h"
#include "math/vector.h"
#include "save/saved_game.h"
#include "unit/unit.h"

#define GROUP_COMMAND_END 0
#define GROUP_COMMAND_WAIT 1 // wait steps, including this one
#define GROUP_COMMAND_CALL 2 // script index in GroupSetup
#define GROUP_COMMAND_RETURN 3
#define GROUP_COMMAND_REPEAT 4 // repeat count, 0 for unlimited
#define GROUP_COMMAND_REPEAT_END 5
// pop one frame and resume after the repeat end. a call on top of the stack
// loses its return address
#define GROUP_COMMAND_LEAVE 6
#define GROUP_COMMAND_FORMATION_TRANSFORM 7
#define GROUP_COMMAND_FACING_TRANSFORM 8
#define GROUP_COMMAND_FORMATION_SELECT 9
#define GROUP_COMMAND_FACING_SELECT 10
#define GROUP_COMMAND_FORMATION_CIRCLE 11 // also assigns the points
#define GROUP_COMMAND_FORMATION_ASSIGN 12
#define GROUP_COMMAND_VARIABLE_SET_WHERE 13
#define GROUP_COMMAND_RANK 14
// a failed test skips subsequent tests, nested repeats, repeat ends and one
// more command. tests through TEST_IN_AREA select units by GROUP_TEST_ mode
#define GROUP_COMMAND_FIRST_TEST 15 // always passes
#define GROUP_COMMAND_TEST_GROUP_VARIABLE 16
#define GROUP_COMMAND_TEST_UNIT_KIND 17
#define GROUP_COMMAND_TEST_KIND_AND_VARIABLE 18
#define GROUP_COMMAND_TEST_ITEM_CLASS 19
#define GROUP_COMMAND_TEST_ITEM_COMPONENT 20
#define GROUP_COMMAND_TEST_MOVE_CLASS 21
#define GROUP_COMMAND_TEST_MOVE_SUBCLASS 22
#define GROUP_COMMAND_TEST_ACTION 23
#define GROUP_COMMAND_TEST_AREA 24 // player's area regardless of unit
#define GROUP_COMMAND_TEST_IN_AREA 25 // player is in any area of this group
#define GROUP_COMMAND_TEST_MEMBERS 26 // any living member
#define GROUP_COMMAND_TEST_DEFEATED 27 // any defeated member
#define GROUP_COMMAND_TEST_DIFFICULTY 28
#define GROUP_COMMAND_TEST_DIFFICULTY_FROM 29
#define GROUP_COMMAND_TEST_RAISED 30
#define GROUP_COMMANDS 31

// return codes for group_command_run
#define GROUP_RUN_NEXT 0
#define GROUP_RUN_SKIP 1 // a test failed
#define GROUP_RUN_WAIT 2
#define GROUP_RUN_CALL 3
#define GROUP_RUN_RETURN 4
#define GROUP_RUN_REPEAT 5
#define GROUP_RUN_REPEAT_END 6
#define GROUP_RUN_LEAVE 7

// the first three modes consider only living members and fail if there are none
#define GROUP_TEST_ALL 0
#define GROUP_TEST_NONE 1
#define GROUP_TEST_ANY 2
#define GROUP_TEST_PLAYER 3
#define GROUP_TEST_NOT_PLAYER 4

// radius in half world units
#define CIRCLE_RADIUS_SCALE 0.5F

struct GroupTest {
    int id; // group id
    int area; // player's area in the group's graph
    int kind; // a GROUP_COMMAND_
    int mode; // a GROUP_TEST_
    int value;
    int variable; // for GROUP_COMMAND_TEST_KIND_AND_VARIABLE
};

void group_script_run(Group *group);
int group_command_run(Group *group, int *argument);
unsigned char *group_script_skip_failed(unsigned char *p);
unsigned char *group_script_skip_repeat(unsigned char *p);
int group_test_passes(GroupTest *test);
int group_test_members_pass(GroupTest *test);
int group_test_player_passes(GroupTest *test);
int group_test_unit_passes(GroupTest *test, Unit *unit);

static inline void formation_reset(Formation *formation)
{
    memset(formation, 0, sizeof(Formation));
    // @hack redundant: only w needs setting. x, y and z are already zero
    vector_set(&formation->points[0], 0.0F, 0.0F, 0.0F, GROUP_POINTS_END_W);
}

static inline void group_test_fill(GroupTest *test, const Group *group,
                                   const unsigned char *command)
{
    test->id = group->id;
    test->area = group->area;
    test->kind = command[0];
    test->mode = command[1];
}

// in bytes
unsigned char group_command_lengths[GROUP_COMMANDS] = {
#include "ai/group_script/group_command_lengths.inc"
};

Group groups[GROUPS];

// current command and group id, both write-only
int group_command_id;
unsigned char *group_command;

void group_reset(Group *group)
{
    group->id = GROUP_NO_ID;
    group->state = GROUP_FREE;
    group->stepped = 0;
    group->area = ROUTE_NONE;
    group->formation_code = DECISION_CODE_NONE;
    group->formation_space = DECISION_SPACE_NONE;
    group->facing_code = DECISION_CODE_NONE;
    group->facing_space = DECISION_SPACE_NONE;
    group->steps_up = 0;
    group->steps_down = 0;
    formation_reset(&group->formation);
    formation_reset(&group->facing);
    group->formation_points = 0;
    group->facing_points = 0;
    group->formation_lists = 0;
    group->facing_lists = 0;
    group->route_graph = 0;
    group->formation_selected = 0;
    group->facing_selected = 0;
    group->scripts = 0;
    group->at = 0;
    for (int i = 0; i < GROUP_STACK_DEPTH; i++) {
        group->stack[i].at = 0;
        group->stack[i].count = 0;
    }
    group->depth = 0;
    group->file = 0;
}

void groups_update(void)
{
    for (int i = 0; i < GROUPS; i++) {
        Group *group = &groups[i];
        if (group->state != GROUP_RUNNING) {
            continue;
        }
        if (!group_member_count_all(group->id)) {
            continue;
        }
        Unit *player = character_at(0);
        if (player) {
            group->area = group_area_at(group->id, player->position);
        } else {
            group->area = ROUTE_NONE;
        }
        if (group->scripts) {
            group_script_run(group);
            count_step(&group->steps_up);
            if (group->steps_down > 0) {
                group->steps_down--;
            }
            group->stepped = 1;
        }
    }
}

// a wait includes the current step and lasts at least one step
void group_script_run(Group *group)
{
    GroupStackEntry *top = &group->stack[group->depth];
    if (group->at == top->at) {
        if (top->count >= 2) {
            top->count--;
            return;
        }
        top->at = 0;
        top->count = 0;
    }
    while (group->at) {
        unsigned char *command = group->at;
        if (*command == GROUP_COMMAND_END) {
            return;
        }
        group_command = command;
        group_command_id = group->id;
        int argument;
        int action = group_command_run(group, &argument);
        group->at += group_command_lengths[*group->at];
        switch (action) {
        case GROUP_RUN_SKIP:
            group->at = group_script_skip_failed(group->at);
            break;
        case GROUP_RUN_WAIT:
            group->stack[group->depth].at = group->at;
            group->stack[group->depth].count = argument;
            return;
        case GROUP_RUN_CALL:
            group->stack[group->depth].at = group->at;
            group->stack[group->depth].count = GROUP_STACK_CALL;
            group->at = group->scripts[argument];
            // @bug logic: calls and repeats fill the final stack slot without
            // advancing depth. RETURN skips that call and unwinds to an earlier
            // call or falls through. REPEAT_END uses the previous frame, even
            // counting down GROUP_STACK_CALL as repetitions
            if (group->depth < GROUP_STACK_DEPTH - 1) {
                group->depth++;
            }
            break;
        case GROUP_RUN_RETURN:
            while (group->depth > 0) {
                group->depth--;
                if (group->stack[group->depth].count == GROUP_STACK_CALL) {
                    group->at = group->stack[group->depth].at;
                    group->stack[group->depth].at = 0;
                    group->stack[group->depth].count = 0;
                    break;
                }
            }
            break;
        case GROUP_RUN_REPEAT:
            group->stack[group->depth].at = group->at;
            group->stack[group->depth].count = argument;
            if (group->depth < GROUP_STACK_DEPTH - 1) {
                group->depth++;
            }
            break;
        case GROUP_RUN_REPEAT_END: {
            int depth = group->depth;
            if (depth > 0) {
                unsigned short count = group->stack[depth - 1].count;
                if (count == 0) {
                    group->at = group->stack[depth - 1].at;
                } else if (count >= 2) {
                    group->at = group->stack[depth - 1].at;
                    group->stack[depth - 1].count--;
                } else {
                    depth--;
                    group->depth = depth;
                    group->stack[depth].at = 0;
                    // @hack spelling: index by group->depth instead of depth
                    group->stack[group->depth].count = 0;
                }
            }
            break;
        }
        case GROUP_RUN_LEAVE:
            if (group->depth > 0) {
                group->depth--;
            }
            group->at = group_script_skip_repeat(group->at);
            group->stack[group->depth].at = 0;
            group->stack[group->depth].count = 0;
            break;
        }
    }
}

// return a GROUP_RUN_ code and write the wait duration, repeat count or script
// index to *argument as needed
int group_command_run(Group *group, int *argument)
{
    const unsigned char *command = group->at;
    int result = GROUP_RUN_NEXT;
    GroupTest test;
    switch (command[0]) {
    case GROUP_COMMAND_WAIT:
        *argument = command_word(command, 1);
        result = GROUP_RUN_WAIT;
        break;
    case GROUP_COMMAND_CALL:
        *argument = command[1];
        result = GROUP_RUN_CALL;
        break;
    case GROUP_COMMAND_RETURN:
        result = GROUP_RUN_RETURN;
        break;
    case GROUP_COMMAND_REPEAT:
        *argument = command_word(command, 1);
        result = GROUP_RUN_REPEAT;
        break;
    case GROUP_COMMAND_REPEAT_END:
        result = GROUP_RUN_REPEAT_END;
        break;
    case GROUP_COMMAND_LEAVE:
        result = GROUP_RUN_LEAVE;
        break;
    case GROUP_COMMAND_FORMATION_TRANSFORM:
        group_formation_transform(group->id, command[1]);
        break;
    case GROUP_COMMAND_FACING_TRANSFORM:
        group_facing_transform(group->id, command[1]);
        break;
    case GROUP_COMMAND_FORMATION_SELECT:
        group_formation_select(group->id, command[1]);
        break;
    case GROUP_COMMAND_FACING_SELECT:
        group_facing_select(group->id, command[1]);
        break;
    case GROUP_COMMAND_FORMATION_CIRCLE:
        group_formation_circle(command[1], group->id,
                               command[2] * CIRCLE_RADIUS_SCALE);
        group_formation_assign(group->id);
        break;
    case GROUP_COMMAND_FORMATION_ASSIGN:
        group_formation_assign(group->id);
        break;
    case GROUP_COMMAND_VARIABLE_SET_WHERE:
        group_members_variable_set_where(group->id, command[1], command[2],
                                         command_word(command, 4), command[3]);
        break;
    case GROUP_COMMAND_RANK:
        group_members_rank(command[1], group->id, command[2], command[3]);
        break;
    case GROUP_COMMAND_TEST_GROUP_VARIABLE:
    case GROUP_COMMAND_TEST_ITEM_COMPONENT:
    case GROUP_COMMAND_TEST_MOVE_CLASS:
    case GROUP_COMMAND_TEST_MOVE_SUBCLASS:
    case GROUP_COMMAND_TEST_ACTION:
    case GROUP_COMMAND_TEST_AREA:
        group_test_fill(&test, group, command);
        test.value = command[2];
        test.variable = 0;
        if (!group_test_passes(&test)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_UNIT_KIND:
    case GROUP_COMMAND_TEST_ITEM_CLASS:
        group_test_fill(&test, group, command);
        test.value = command_word(command, 2);
        test.variable = 0;
        if (!group_test_passes(&test)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_KIND_AND_VARIABLE:
        group_test_fill(&test, group, command);
        test.value = command_word(command, 2);
        test.variable = command[4];
        if (!group_test_passes(&test)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_IN_AREA:
        group_test_fill(&test, group, command);
        test.value = 0;
        test.variable = 0;
        if (!group_test_passes(&test)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_MEMBERS:
        if (!group_member_count(group->id)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_DEFEATED:
        if (!group_member_count_defeated(group->id)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_DIFFICULTY:
        if (command[1] != saved_game.difficulty) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_DIFFICULTY_FROM:
        if (command[1] > saved_game.difficulty) {
            result = GROUP_RUN_SKIP;
        }
        break;
    case GROUP_COMMAND_TEST_RAISED:
        if (!group_any_raised(group->id)) {
            result = GROUP_RUN_SKIP;
        }
        break;
    }
    return result;
}

// after a failed test, skip tests, repeats and repeat ends, then one ordinary
// command. stop at the end of the script
unsigned char *group_script_skip_failed(unsigned char *p)
{
    // @hack spelling: guard the do loop instead of using while
    if (!*p) {
        return p;
    }
    do {
        unsigned char code = *p;
        p += group_command_lengths[code];
        if (code < GROUP_COMMAND_FIRST_TEST || code >= GROUP_COMMANDS) {
            switch (code) {
            case GROUP_COMMAND_REPEAT:
                p = group_script_skip_repeat(p);
                break;
            case GROUP_COMMAND_REPEAT_END:
                break;
            default:
                return p;
            }
        }
    } while (*p);
    return p;
}

// resume after the enclosing repeat or at the end of the script
unsigned char *group_script_skip_repeat(unsigned char *p)
{
    int depth = 1;
    while (*p) {
        switch (*p) {
        case GROUP_COMMAND_REPEAT:
            depth++;
            break;
        case GROUP_COMMAND_REPEAT_END:
            depth--;
            break;
        }
        p += group_command_lengths[*p];
        if (!depth) {
            break;
        }
    }
    return p;
}

int group_test_passes(GroupTest *test)
{
    int result = 0;
    switch (test->mode) {
    case GROUP_TEST_ALL:
    case GROUP_TEST_NONE:
    case GROUP_TEST_ANY:
        result = group_test_members_pass(test);
        break;
    case GROUP_TEST_PLAYER:
    case GROUP_TEST_NOT_PLAYER:
        result = group_test_player_passes(test);
        break;
    }
    return result;
}

int group_test_members_pass(GroupTest *test)
{
    int result = 0;
    int count = group_member_count(test->id);
    if (!count) {
        return 0;
    }
    // @hack spelling: set 1 conditionally instead of assigning the test result
    if (test->mode == GROUP_TEST_ALL || test->mode == GROUP_TEST_NONE) {
        result = 1;
    }
    for (int i = 0; i < count; i++) {
        Unit *unit = character_in_range_signed(group_member_nth(test->id, i));
        if (unit) {
            if (group_test_unit_passes(test, unit)) {
                if (test->mode == GROUP_TEST_ANY) {
                    result = 1;
                    break;
                }
                if (test->mode == GROUP_TEST_NONE) {
                    result = 0;
                    break;
                }
            } else if (test->mode == GROUP_TEST_ALL) {
                result = 0;
                break;
            }
        }
    }
    return result;
}

// the player and negated player tests both fail if the player is absent
int group_test_player_passes(GroupTest *test)
{
    int result = 0;
    Unit *player = character_at(0);
    if (!player) {
        return 0;
    }
    // @hack spelling: set 1 conditionally instead of assigning the test result
    if (group_test_unit_passes(test, player)) {
        result = 1;
    }
    if (test->mode == GROUP_TEST_NOT_PLAYER) {
        result = !result;
    }
    return result;
}

int group_test_unit_passes(GroupTest *test, Unit *unit)
{
    // @hack spelling: set 1 conditionally instead of assigning each test result
    int result = 0;
    CharacterState *state = &character_states[unit->record];
    switch (test->kind) {
    case GROUP_COMMAND_FIRST_TEST:
        // group_command_run never requests this test
        result = 1;
        break;
    case GROUP_COMMAND_TEST_GROUP_VARIABLE:
        if (state->decision.variables[DECISION_VARIABLE_GROUP] == test->value) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_UNIT_KIND:
        if (unit->kind == test->value) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_KIND_AND_VARIABLE:
        if (unit->kind == test->value &&
            state->decision.variables[DECISION_VARIABLE_GROUP] ==
                test->variable) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_ITEM_CLASS: {
        int item = unit_slot_item_with_class(unit, test->value);
        // @hack redundant: both item ids and ITEM_NONE are nonnegative
        if (item >= 0 && item < ITEM_NONE) {
            result = 1;
        }
        break;
    }
    case GROUP_COMMAND_TEST_ITEM_COMPONENT: {
        int item = unit_slot_item_with_component(unit, test->value);
        // @hack redundant: both item ids and ITEM_NONE are nonnegative
        if (item >= 0 && item < ITEM_NONE) {
            result = 1;
        }
        break;
    }
    case GROUP_COMMAND_TEST_MOVE_CLASS:
        if (unit->move_class == test->value) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_MOVE_SUBCLASS:
        if (unit->move_subclass == test->value) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_ACTION:
        if (state->action == test->value) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_AREA:
        if (test->area == test->value) {
            result = 1;
        }
        break;
    case GROUP_COMMAND_TEST_IN_AREA:
        if (test->area != ROUTE_NONE) {
            result = 1;
        }
        break;
    }
    return result;
}
