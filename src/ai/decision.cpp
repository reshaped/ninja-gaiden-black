#include "ai/aim.h"
#include "ai/decision.h"
#include "ai/decision_codes.h"
#include "ai/group.h"
#include "ai/route.h"
#include "ai/staged_program.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/file.h"
#include "character/info.h"
#include "character/input.h"
#include "character/reset.h"
#include "character/state.h"
#include "game/pads.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/unit.h"

void decision_program_run(unsigned char *program);

unsigned char decision_command_lengths[DECISION_COMMANDS] = {
#include "ai/decision/decision_command_lengths.inc"
};

// each call saves the return address and caller's block depth on parallel
// stacks. decision_programs also tracks the main program, but nothing reads it
unsigned char *decision_returns[DECISION_STACK_DEPTH];

unsigned short decision_latch_value;

DecisionBlock *decision_block_current;

int decision_invert_next;

int decision_level_waits;

SavedVariable *decision_saved_top;

int *decision_open_counts_top;

const unsigned char *decision_latch_before;

int decision_open_counts[DECISION_STACK_DEPTH];

int decision_latch_taken;

unsigned char **decision_programs_top;

unsigned char **decision_returns_top;

int decision_open_count;

// the command being run. nothing reads it
unsigned char *decision_command;

SavedVariable decision_saved[DECISION_STACK_DEPTH];

DecisionMeasure decision_measures[DECISION_MEASURES];

unsigned char *decision_programs[DECISION_STACK_DEPTH];

// declared in math/matrix_stack.h. precedes the interpreter in the executable
void matrix_multiply(const Matrix *matrix)
{
    matrix_product(&matrix_current, matrix, &matrix_current);
}

void decision_reset(void)
{
    decision_returns_top = decision_returns;
    decision_open_counts_top = decision_open_counts;
    decision_open_count = 0;
    decision_invert_next = 0;
    decision_saved_top = decision_saved;
    decision_level_waits = 0;
    for (int i = 0; i < DECISION_MEASURES; i++) {
        decision_measure_clear(i);
    }
}

void decision_update(void)
{
    CharacterState *state = current_state;
    if (state->pad < PAD_STAND_IN) {
        return;
    }
    DecisionBlock *block = &state->decision;
    decision_block_current = block;
    decision_reset();
    pad_stand_in_reset(&state->stand_in);
    block->raised = 0;
    if (!state->enabled) {
        return;
    }
    if (block->mode == DECISION_MODE_HOLD) {
        current_stand_in_hold(PAD_KEY_GUARD);
    }
    if (block->mode != DECISION_MODE_RUN) {
        return;
    }
    // @hack spelling: compare state->decision.staged.running to 1 instead of
    // testing block->staged.running directly
    if (state->decision.staged.running == 1) {
        staged_program_run();
        return;
    }
    Unit *unit = current_unit;
    unsigned char **programs =
        (unsigned char **)unit_section(unit, UNIT_DECISIONS);
    if (!programs) {
        return;
    }
    block->area = group_area_at(current_info->group, unit->position);
    for (int i = 0; i < DECISION_MEASURES; i++) {
        decision_code_measure(i);
    }
    // @hack spelling: use the globals here instead of the local block, state
    // and unit pointers. start_point also goes through current_state
    if (decision_block_current->area != ROUTE_NONE) {
        floats3_copy(&decision_block_current->area_point.x,
                     current_unit->position);
        decision_block_current->variables[DECISION_VARIABLE_OUTSIDE] = 0;
    } else {
        if (!decision_block_current->started) {
            Vector point;
            if (group_formation_point(&point.x, current_info->group, 0)) {
                vector_copy3(&decision_block_current->area_point, &point);
            } else {
                vector_copy3(&decision_block_current->area_point,
                             &current_state->decision.start_point);
            }
        }
        count_step(
            &decision_block_current->variables[DECISION_VARIABLE_OUTSIDE]);
    }
    decision_program_run(programs[0]);
    if (decision_block_current
            ->values[DECISION_VALUE_AIM - DECISION_VALUE_FIRST]
            .code != DECISION_CODE_NONE) {
        current_state->aim.state = AIM_POINT;
        decision_code_point(&current_state->aim.point.x, DECISION_VALUE_AIM);
    } else {
        aim_reset(&current_state->aim);
    }
    decision_block_current->aim_reset = 0;
    if (decision_block_current
            ->values[DECISION_VALUE_FACE - DECISION_VALUE_FIRST]
            .code != DECISION_CODE_NONE) {
        current_state->face_point_set = 1;
        decision_code_point(&current_state->face_point.x, DECISION_VALUE_FACE);
    } else if (!current_state->face_point_kept) {
        current_state->face_point_set = 0;
        // @hack redundant: face_point_kept is already clear
        current_state->face_point_kept = 0;
        current_state->face_turn_speed = 0.0F;
        floats4_clear(&current_state->face_point.x);
    }
    if (decision_block_current
            ->values[DECISION_VALUE_GOAL - DECISION_VALUE_FIRST]
            .code != DECISION_CODE_NONE) {
        current_state->goal_set = 1;
        decision_code_point(&current_state->goal.x, DECISION_VALUE_GOAL);
    } else if (!current_state->goal_kept) {
        current_state->goal_set = 0;
        floats4_clear(&current_state->goal.x);
    }
    count_step(&decision_block_current->variables[DECISION_VARIABLE_UP]);
    if (decision_block_current->variables[DECISION_VARIABLE_DOWN] > 0) {
        decision_block_current->variables[DECISION_VARIABLE_DOWN]--;
    }
    for (int i = 0; i < DECISION_SITES; i++) {
        DecisionSite *site = &decision_block_current->sites[i];
        if (site->reached) {
            switch (site->variable) {
            case DECISION_VARIABLE_SITE_UP:
                count_step(&site->value);
                break;
            case DECISION_VARIABLE_SITE_DOWN:
                if (site->value > 0) {
                    site->value--;
                }
                break;
            }
        }
    }
    if (!decision_level_waits) {
        decision_block_current->level_ready = 1;
    }
    decision_block_current->started = 1;
    decision_block_current->settled = 1;
}

// a STOP ends the whole run even inside a call. cleanup then releases the sites
// the program never reached
void decision_program_run(unsigned char *program)
{
    for (int i = 0; i < DECISION_SITES; i++) {
        decision_block_current->sites[i].reached = 0;
    }
    decision_latch_value =
        decision_block_current->variables[DECISION_VARIABLE_LATCH];
    decision_block_current->variables[DECISION_VARIABLE_LATCH] = 0;
    decision_latch_before = decision_block_current->latch;
    decision_block_current->latch = 0;
    decision_latch_taken = 0;
    decision_programs[0] = program;
    decision_programs_top = &decision_programs[1];
    unsigned char *command = program;
    while (*command) {
        decision_command = command;
        int result = decision_command_run(command);
        if (decision_block_current->mode != DECISION_MODE_RUN) {
            return;
        }
        command += decision_command_lengths[*command];
        switch (result) {
        case DECISION_RUN_RETURN:
            if (decision_returns_top != decision_returns) {
                command = *--decision_returns_top;
                decision_open_count = *--decision_open_counts_top;
                decision_programs_top--;
            }
            break;
        case DECISION_RUN_PAST_ELSE_IF:
        case DECISION_RUN_PAST_ORS:
        case DECISION_RUN_FAILED: {
            // an intervening STOP or RETURN prevents the skip, so even a failed
            // test falls through
            unsigned char *resume = decision_block_skip(command, result);
            if (resume) {
                command = resume;
                // a failed test skips the command that closes its block. after
                // a successful OR, reopen the block for the body
                if (result == DECISION_RUN_FAILED) {
                    if (--decision_open_count < 0) {
                        decision_open_count = 0;
                    }
                } else if (result == DECISION_RUN_PAST_ORS) {
                    decision_open_count++;
                }
            }
            break;
        }
        case DECISION_RUN_NEXT:
            break;
        default:
            if (result >= 0) {
                unsigned char **programs = (unsigned char **)unit_section(
                    current_unit, UNIT_DECISIONS);
                unsigned char *called = programs[result];
                if (called && decision_returns_top !=
                                  &decision_returns[DECISION_STACK_DEPTH]) {
                    *decision_returns_top++ = command;
                    *decision_open_counts_top++ = decision_open_count;
                    // @bug memory: the main program takes slot 0. the 32nd
                    // nested call writes past decision_programs into an unused
                    // int
                    // @hack spelling: increment decision_programs_top
                    // separately instead of using *decision_programs_top++ =
                    // called
                    *decision_programs_top = called;
                    command = called;
                    decision_open_count = 0;
                    decision_programs_top++;
                }
            }
            break;
        }
        // @hack redundant: nothing has changed mode since the previous test
        if (decision_block_current->mode != DECISION_MODE_RUN) {
            return;
        }
    }
    for (int i = 0; i < DECISION_SITES; i++) {
        if (decision_block_current->sites[i].command &&
            !decision_block_current->sites[i].reached) {
            decision_block_current->sites[i].command = 0;
        }
    }
}
