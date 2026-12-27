// programs and lists must end before the next entry or the trailing table.
// overwrite the first entry with a terminator on failure. for invalid reaction
// groups, replace the first record with an unconditional rejection

#include "character/actions.h"
#include "character/file.h"
#include "character/file_check.h"
#include "character/move.h"
#include "character/reaction.h"
#include "character/rule.h"
#include "character/transition.h"
#include "character/transition_commands.h"
#include "system/compiler.h"

#ifdef NGB_ARM64
#include "unit_bindings.h"
#define DIRECTORY_START(table) ngb::packed_directory(table)
#else
#define DIRECTORY_START(table) (table)
#endif

int transition_programs_check(unsigned char ***lists);
unsigned char *transition_program_bound(unsigned char ***lists,
                                        unsigned char *program);
int transition_program_holds(unsigned char *program, unsigned char *end);
int reaction_groups_check(GroupReactionsTable *table);
int reactions_hold(Reaction *reaction, Reaction *end);
int move_lists_check(unsigned short **lists);
int action_lists_check(ListedAction **lists);

static inline int move_list_ended(unsigned short *move, unsigned short *end)
{
    for (; end > move; move++) {
        if (*move == MOVE_NONE) {
            return 1;
        }
    }
    return 0;
}

static inline int action_list_ended(ListedAction *action, ListedAction *end)
{
    for (; end > action; action++) {
        if (action->action == ACTION_NONE) {
            return 1;
        }
    }
    return 0;
}

void unit_file_check(UnitFile *file)
{
    transition_programs_check(file->transitions);
    reaction_groups_check(file->group_reactions);
    move_lists_check(file->move_lists);
    action_lists_check(file->action_lists);
}

// return 1 if any entry was disabled
int transition_programs_check(unsigned char ***lists)
{
    int emptied = 0;
    if (!lists) {
        return 0;
    }
    unsigned char ***at = lists;
    for (int i = 0; i < UNIT_TRANSITION_LISTS; i++, at++) {
        unsigned char **list = *at;
        if (list) {
            for (; *list; list++) {
                unsigned char *program = *list;
                if (!transition_program_holds(
                        program, transition_program_bound(lists, program))) {
                    emptied = 1;
                    *program = TRANSITION_COMMAND_END;
                }
            }
        }
    }
    return emptied;
}

// first byte beyond the program, bounded by the next program, list or table
unsigned char *transition_program_bound(unsigned char ***lists,
                                        unsigned char *program)
{
    unsigned char *end = (unsigned char *)DIRECTORY_START(lists);
    for (int i = 0; i < UNIT_TRANSITION_LISTS; i++, lists++) {
        unsigned char **list = *lists;
        if (list) {
            if (program < (unsigned char *)DIRECTORY_START(list) &&
                end > (unsigned char *)DIRECTORY_START(list)) {
                end = (unsigned char *)DIRECTORY_START(list);
            }
            for (; *list; list++) {
                if (program < *list && end > *list) {
                    end = *list;
                }
            }
        }
    }
    return end;
}

// the program must choose a move and terminate before end. ignore END inside an
// alternatives block
int transition_program_holds(unsigned char *program, unsigned char *end)
{
    // @hack spelling: set result and leave the loop by goto instead of
    // returning immediately
    int result = 0;
    int bracket_open = 0;
    int chosen = 0;
    while (end > program) {
        switch (*program) {
        case TRANSITION_COMMAND_END:
            if (!bracket_open) {
                result = 1;
                if (!chosen) {
                    result = 0;
                }
                goto done;
            }
            break;
        case TRANSITION_COMMAND_ALTERNATIVE:
            bracket_open = 1;
            break;
        case TRANSITION_COMMAND_ALTERNATIVES_END:
            bracket_open = 0;
            break;
        // @bug logic: the validator ignores
        // TRANSITION_COMMAND_CHOOSE_RULE_MOVE. it discards programs that choose
        // a move only through rule_move
        case TRANSITION_COMMAND_CHOOSE:
        case TRANSITION_COMMAND_CHOOSE_AGAIN:
        case TRANSITION_COMMAND_BLOW:
            chosen = 1;
            break;
        }
        program += transition_command_lengths[*program];
    }
done:
    return result;
}

// rejected groups start with an unconditional REACTION_NONE
int reaction_groups_check(GroupReactionsTable *table)
{
    int emptied = 0;
    if (!table) {
        return 0;
    }
    GroupReactions *groups = table->groups;
    if (groups->reactions) {
        GroupReactions *group = groups;
        do {
            Reaction *end = (Reaction *)DIRECTORY_START(table);
            for (int i = 0; groups[i].reactions; i++) {
                if (group->reactions < groups[i].reactions &&
                    end > groups[i].reactions) {
                    end = groups[i].reactions;
                }
            }
            if (!reactions_hold(group->reactions, end)) {
                // @hack redundant: compiler barrier before the stores
                _ReadWriteBarrier();
                emptied = 1;
                group->reactions->condition = UNIT_CONDITION_ALWAYS;
                group->reactions->strike_test = REACTION_STRIKE_ANY;
                group->reactions->final_test = 0;
                group->reactions->move = REACTION_NONE;
            }
            ++group;
        } while (group->reactions);
    }
    return emptied;
}

// require a catch-all before end. it must reject hits unless an unconditional
// class 6 rule already rejects them. reject any class 6 test after a wildcard
// strike test, even if the wildcard has other conditions
int reactions_hold(Reaction *reaction, Reaction *end)
{
    // @hack spelling: store the result and exit via goto instead of returning
    // the test directly
    int result = 0;
    int class_6_refused = 0;
    int fails = 0;
    int untested_seen = 0;
    for (; end > reaction; reaction++) {
        int test = reaction->strike_test;
        switch (test) {
        case REACTION_STRIKE_ANY:
            untested_seen = 1;
            break;
        case REACTION_STRIKE_CLASS:
            if (untested_seen && reaction->strike == 6) {
                fails = 1;
            }
            break;
        }
        if (reaction->condition == UNIT_CONDITION_ALWAYS &&
            reaction->final_test == 0) {
            switch (test) {
            case REACTION_STRIKE_ANY:
                if ((reaction->move == REACTION_NONE || class_6_refused) &&
                    !fails) {
                    result = 1;
                }
                goto done;
            case REACTION_STRIKE_CLASS:
                if (reaction->strike == 6) {
                    if (reaction->move == REACTION_NONE) {
                        class_6_refused = 1;
                    } else {
                        fails = 1;
                    }
                }
                break;
            }
        }
    }
done:
    return result;
}

int move_lists_check(unsigned short **lists)
{
    int emptied = 0;
    if (!lists) {
        return 0;
    }
    for (unsigned short **list = lists; *list; list++) {
        unsigned short *end = (unsigned short *)DIRECTORY_START(lists);
        for (unsigned short **other = lists; *other; other++) {
            if (*list < *other && end > *other) {
                end = *other;
            }
        }
        if (!move_list_ended(*list, end)) {
            emptied = 1;
            **list = MOVE_NONE;
        }
    }
    return emptied;
}

int action_lists_check(ListedAction **lists)
{
    int emptied = 0;
    if (!lists) {
        return 0;
    }
    for (ListedAction **list = lists; *list; list++) {
        ListedAction *end = (ListedAction *)DIRECTORY_START(lists);
        for (ListedAction **other = lists; *other; other++) {
            if (*list < *other && end > *other) {
                end = *other;
            }
        }
        if (!action_list_ended(*list, end)) {
            emptied = 1;
            (*list)->action = ACTION_NONE;
        }
    }
    return emptied;
}
