// move steps for the list, window and message on the saves screen. only the
// window moves

#include "menu/band.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/transition.h"

static inline void save_summary_picture_set(SaveSummary *summary)
{
    if (summary->state == SAVE_SUMMARY_FAILED) {
        summary->picture = SAVE_PICTURE_FAILED;
    } else {
        summary->picture =
            save_picture_index(summary->kind, summary->variant, summary->mode);
    }
}

static inline void window_leave_step(Transition *transition)
{
}

static inline void transition_count_down(Transition *transition)
{
    if (transition->kind) {
        if (transition->remaining) {
            transition->remaining--;
        } else if (transition->kind == TRANSITION_LEAVE) {
            transition->kind = 0;
        } else {
            transition_stop_move(transition);
        }
    }
}

unsigned short saves_window_picture; // nothing reads it

unsigned short saves_picture_kept;

int saves_list_transition_step(Transition *transition, PageRequest *request)
{
    switch (request->state) {
    case TRANSITION_ENTER:
        transition_stop_move(transition);
    }
    transition_count_down(transition);
    return 0;
}

// the steps before the window takes the pictures of the cursor's new place
#define WINDOW_MOVE_STEPS 10

int saves_window_transition_step(Transition *transition, PageRequest *window)
{
    switch (window->state) {
    case TRANSITION_ENTER:
        transition_stop_move(transition);
        for (unsigned int i = 0; i < SAVE_SUMMARIES; i++) {
            save_summary_picture_set(&save_summaries[i]);
        }
        saves_window_picture = save_summaries[window->index].picture;
        if (window->index == 0) {
            saves_picture_kept = save_summaries[SAVE_SUMMARIES - 1].picture;
        } else {
            saves_picture_kept = save_summaries[window->index - 1].picture;
        }
        save_pictures_take(window);
        break;
    case SAVES_MOVE_SAVED:
        if (window->choice == SAVES_CHOICE_SAVE) {
            saves_picture_kept = save_summaries[window->index].picture;
            if (save_summaries[window->index].state == SAVE_SUMMARY_FAILED) {
                save_summaries[window->index].picture = SAVE_PICTURE_FAILED;
            } else {
                save_summaries[window->index].picture =
                    save_picture_index(save_summaries[window->index].kind,
                                       save_summaries[window->index].variant,
                                       save_summaries[window->index].mode);
            }
            saves_window_picture = save_summaries[window->index].picture;
            save_pictures_take(window);
        }
        break;
    case SAVES_MOVE_CURSOR:
        saves_window_picture = save_summaries[window->index].picture;
        saves_picture_kept = save_summaries[window->index_before].picture;
        transition->kind = SAVES_MOVE_CURSOR;
        transition->remaining = WINDOW_MOVE_STEPS;
        transition->wait = WINDOW_MOVE_STEPS;
        break;
    case TRANSITION_LEAVE:
        window_leave_step(transition);
        break;
    }
    if (transition->kind == SAVES_MOVE_CURSOR && transition->wait-- == 0) {
        save_pictures_take(window);
    }
    transition_count_down(transition);
    return 0;
}

int saves_message_transition_step(Transition *transition,
                                  PromptRequest *request)
{
    switch (request->transition_kind) {
    case TRANSITION_ENTER:
        transition_stop_move(transition);
    }
    transition_count_down(transition);
    return 0;
}
