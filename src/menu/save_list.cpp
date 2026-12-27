// load and save lists, and saved game summaries. nothing runs the list requests
// (menu/request.h)

#include <string.h>
#include <winbase.h>
#include <xbox.h>
#include "game/mode.h"
#include "game/world.h"
#include "menu/band.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/pad_bindings.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/transition.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "sound/play.h"

// the states of a list's level
#define LIST_STATE_CHOOSING 0
#define LIST_STATE_ASKING 1 // whether to load or save the slot
#define LIST_STATE_SAVED_OVER 2 // a save over a saved game is told
#define LIST_STATE_SAVED_NEW 3 // a save into an empty slot is told
#define LIST_STATE_EMPTY_TOLD 4 // the slot to load isn't SAVE_SUMMARY_USED
#define LIST_STATE_REFUSED 5 // one step after a load refusal

#define LIST_CONFIRMED 0xfe // the action of every item of the lists' pages

// the flags of menu_levels_set_flag that the screen's parts hold
#define LIST_FLAG_SCREEN 0
#define LIST_FLAG_TRANSITION 1
#define LIST_FLAG_WINDOW 2
#define LIST_FLAG_MESSAGE 3

// the screens save_list_screen_draw draws
#define LIST_SCREEN_LOAD 0
#define LIST_SCREEN_SAVE_EMPTY 1 // at an empty slot
#define LIST_SCREEN_SAVE_USED 2 // at a saved game

void save_list_screen_draw(MenuLevel *level, int screen);
int save_has_room_for_new(void);

#define SAVES_MADE_SLOTS 12

// by slot, the bit a save sets in saves_made
unsigned int save_summary_bits[SAVES_MADE_SLOTS] = {
#include "menu/save_list/save_summary_bits.inc"
};

unsigned int menu_level_flag_bits[8] = {
#include "menu/save_list/menu_level_flag_bits.inc"
};

unsigned int menu_level_flag_masks[8] = {
#include "menu/save_list/menu_level_flag_masks.inc"
};

SaveSummary save_summaries[SAVE_SUMMARIES];

Transition saves_list_transition;

int saves_made;

SavedGame *save_entry;

// by slot. nothing reads them
unsigned char save_summary_marks[SAVE_SUMMARIES];

int save_entry_size;

// PageRequest.marks for the screen's draws. nothing writes or reads them
unsigned char save_list_marks[SAVE_SUMMARIES];

int load_list_handler(MenuLevel *level)
{
    MenuPage *page = level->page_entry;
    SavedGame *saved = save_entry;
    level->state_before = level->state;
    if (level->flags & MENU_LEVEL_BUSY) {
        menu_level_wait_step(level);
    } else {
        if (level->state == LIST_STATE_REFUSED) {
            level->state = LIST_STATE_CHOOSING;
        }
        if (level->back) {
            if (level->state != LIST_STATE_EMPTY_TOLD) {
                bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
                if (level->state != LIST_STATE_ASKING) {
                    level->next_mode = page->next_mode;
                    menu_levels.phase = MENU_PHASE_LEAVE;
                } else {
                    level->state = LIST_STATE_CHOOSING;
                    level->flags &= ~MENU_LEVEL_CURSOR_STILL;
                }
            }
        } else if (level->code == LIST_CONFIRMED) {
            if (level->state == LIST_STATE_ASKING) {
                bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
                if (save_read(SAVE_FILE_GAME,
                              save_slots.entries[level->item].name, saved,
                              save_entry_size, 0, 0, 0) == SAVE_OK) {
                    level->next_mode = level->item | NEXT_MODE_SAVE_SLOT;
                    menu_levels.phase = MENU_PHASE_LEAVE;
                    level->flags &= ~MENU_LEVEL_CURSOR_STILL;
                }
            } else if (level->state == LIST_STATE_EMPTY_TOLD) {
                level->state = LIST_STATE_CHOOSING;
                level->flags = 0;
            } else if (save_summaries[level->item].state == SAVE_SUMMARY_USED &&
                       (!save_summaries[level->item].whole_game_ranked ||
                        !save_summaries[level->item].tournament)) {
                level->state = LIST_STATE_ASKING;
                level->flags |= MENU_LEVEL_CURSOR_STILL;
                bank_sound_start(MENU_ASK_SOUND, SOUND_NO_UNIT);
            } else {
                bank_sound_start(MENU_REFUSED_SOUND, SOUND_NO_UNIT);
                if (save_summaries[level->item].state != SAVE_SUMMARY_USED) {
                    level->state = LIST_STATE_EMPTY_TOLD;
                    level->flags |= MENU_LEVEL_CURSOR_STILL;
                } else {
                    level->state = LIST_STATE_REFUSED;
                }
            }
        } else if (level->state == LIST_STATE_CHOOSING) {
            int command = pad_bindings_command(
                menu_alternate_bindings[MENU_BINDING_LEFT_RIGHT]);
            int i;
            // the cursor skips the empty slots, and wraps at either end
            //
            // @bug logic: the page's items end at slot 19, and the searches
            // reach slot 29. when the cursor lands past 19, menu_run finds
            // no item for it and ends the request
            if (command == MENU_COMMAND_NEXT) {
                int from =
                    level->item < SAVE_SUMMARIES - 1 ? level->item + 1 : 0;
                for (int pass = 0; pass < 2; pass++) {
                    for (i = from; i < SAVE_SUMMARIES; i++) {
                        if (save_summaries[i].state != SAVE_SUMMARY_EMPTY) {
                            goto found;
                        }
                    }
                    from = 0;
                }
            } else if (command == MENU_COMMAND_PREVIOUS) {
                int from =
                    level->item > 0 ? level->item - 1 : SAVE_SUMMARIES - 1;
                for (int pass = 0; pass < 2; pass++) {
                    for (i = from; i >= 0; i--) {
                        if (save_summaries[i].state != SAVE_SUMMARY_EMPTY) {
                            goto found;
                        }
                    }
                    from = SAVE_SUMMARIES - 1;
                }
            }
            goto moved;
        found:
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
            level->item = i;
        moved:
            if (level->item_before != level->item) {
                level->row = level->item_before;
            }
        }
    }
    save_list_screen_draw(level, LIST_SCREEN_LOAD);
    if (level->flags || level->next_mode == MENU_NEXT_MODE_NONE ||
        level->wait) {
        return MENU_NEXT_MODE_NONE;
    }
    return level->next_mode;
}

#define SAVE_LIST_SAVED_STEPS 30 // duration of the save confirmation

int save_list_handler(MenuLevel *level)
{
    // @hack redundant: saved and data both name save_entry, though one
    // name is enough
    SavedGame *saved = save_entry;
    void *data = save_entry;
    level->state_before = level->state;
    if (level->item_before != level->item) {
        level->row = level->item_before;
    }
    MenuPage *page = level->page_entry;
    if (level->flags & MENU_LEVEL_BUSY) {
        if (level->wait) {
            level->wait--;
        }
        if (!level->wait) {
            level->flags &= ~MENU_LEVEL_WAITING;
            if (level->state == LIST_STATE_SAVED_OVER ||
                level->state == LIST_STATE_SAVED_NEW) {
                level->state = LIST_STATE_CHOOSING;
            }
        }
    } else if (level->back) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        if (level->state == LIST_STATE_CHOOSING) {
            level->next_mode = page->next_mode;
            menu_levels.phase = MENU_PHASE_LEAVE;
        } else if (level->state == LIST_STATE_ASKING) {
            level->state = LIST_STATE_CHOOSING;
            level->flags &= ~MENU_LEVEL_CURSOR_STILL;
        }
    } else if (level->code == LIST_CONFIRMED) {
        if (level->state == LIST_STATE_ASKING) {
            unsigned char was_empty = 0;
            if (save_summaries[level->item].state == SAVE_SUMMARY_EMPTY) {
                was_empty = 1;
            }
            saved_game.save_slot = level->item;
            if (saved_game.player_kept) {
                slot_play_time_set(saved_game.save_slot);
            }
            // @hack redundant: slot copies level->item. the uses of slot can
            // read level->item directly
            unsigned char slot = level->item;
            save_summary_fill(saved, &save_summaries[slot], slot);
            bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
            int written =
                save_write(SAVE_FILE_GAME, save_slots.entries[level->item].name,
                           data, save_entry_size, 0, 0, 0);
            unsigned char state;
            // @hack spelling: state is SAVE_SUMMARY_USED plus (written !=
            // SAVE_OK). the ternary written == SAVE_OK ? SAVE_SUMMARY_USED :
            // SAVE_SUMMARY_FAILED says the same
            if (written != SAVE_NOT_FOUND) {
                state = (written != SAVE_OK) + SAVE_SUMMARY_USED;
            } else {
                state = SAVE_SUMMARY_EMPTY;
            }
            save_summaries[level->item].state = state;
            if (save_summaries[level->item].state == SAVE_SUMMARY_USED) {
                // @bug memory: the page's cursor reaches slot 19. a slot of
                // SAVES_MADE_SLOTS or more takes its bit from past
                // save_summary_bits
                saves_made |= save_summary_bits[level->item];
                last_saved_slot = level->item;
                level->state =
                    was_empty ? LIST_STATE_SAVED_NEW : LIST_STATE_SAVED_OVER;
                level->flags = (level->flags & ~MENU_LEVEL_CURSOR_STILL) |
                               MENU_LEVEL_PAUSED;
                level->wait = SAVE_LIST_SAVED_STEPS;
            } else {
                level->state = LIST_STATE_CHOOSING;
                level->flags &= ~MENU_LEVEL_CURSOR_STILL;
            }
        } else {
            int can_save = 1;
            if (save_summaries[level->item].state == SAVE_SUMMARY_EMPTY) {
                can_save = save_has_room_for_new();
            }
            if (can_save) {
                bank_sound_start(MENU_ASK_SOUND, SOUND_NO_UNIT);
                level->state = LIST_STATE_ASKING;
                level->flags |= MENU_LEVEL_CURSOR_STILL;
            } else {
                bank_sound_start(MENU_REFUSED_SOUND, SOUND_NO_UNIT);
            }
        }
    }
    int screen = LIST_SCREEN_SAVE_EMPTY;
    if (save_summaries[level->item].state != SAVE_SUMMARY_EMPTY) {
        screen = LIST_SCREEN_SAVE_USED;
    }
    save_list_screen_draw(level, screen);
    if (level->flags || level->next_mode == MENU_NEXT_MODE_NONE) {
        return MENU_NEXT_MODE_NONE;
    }
    return level->next_mode;
}

// draw a LIST_SCREEN_, holding each part's flag while its step returns 1
void save_list_screen_draw(MenuLevel *level, int screen)
{
    PageRequest request;
    request.index = level->item;
    request.index_before = level->row;
    request.choice =
        screen != LIST_SCREEN_LOAD ? SAVES_CHOICE_SAVE : SAVES_CHOICE_LOAD;
    request.count = 0;
    request.items = SAVE_SUMMARIES;
    request.first = 0;
    request.marks = save_list_marks;
    request.moved = 0;
    if (level->item_before != level->item) {
        request.moved = level->item_before < level->item ? PAGE_MOVED_NEXT
                                                         : PAGE_MOVED_PREVIOUS;
    }
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.state = TRANSITION_LEAVE;
    } else if (level->state_before != level->state) {
        if (level->state == LIST_STATE_SAVED_OVER ||
            level->state == LIST_STATE_SAVED_NEW) {
            request.state = SAVES_MOVE_SAVED;
        } else {
            request.state = SAVES_MOVE_STATE;
        }
    } else {
        request.state = request.moved ? SAVES_MOVE_CURSOR : 0;
    }
    menu_levels_set_flag(saves_screen_step_draw(&request), LIST_FLAG_SCREEN);
    menu_levels_set_flag(
        saves_list_transition_step(&saves_list_transition, &request),
        LIST_FLAG_TRANSITION);
    menu_levels_set_flag(saves_window_step_draw(&request), LIST_FLAG_WINDOW);
    PromptRequest message;
    message.message = 0;
    if (level->state != LIST_STATE_CHOOSING) {
        if (screen == LIST_SCREEN_LOAD) {
            if (level->state == LIST_STATE_EMPTY_TOLD) {
                message.message = SAVES_EMPTY_TEXT_ID;
            } else if (level->state == LIST_STATE_REFUSED) {
                if (level->state_before != LIST_STATE_REFUSED) {
                    message.message = SAVES_REFUSED_TEXT_ID;
                }
            } else {
                message.message = SAVES_ASK_LOAD_TEXT_ID;
            }
        } else if (level->state == LIST_STATE_ASKING) {
            message.message = screen == LIST_SCREEN_SAVE_EMPTY
                                  ? SAVES_ASK_SAVE_NEW_TEXT_ID
                                  : SAVES_ASK_SAVE_OVER_TEXT_ID;
        } else if (level->state == LIST_STATE_SAVED_OVER) {
            message.message = SAVES_SAVED_OVER_TEXT_ID;
        } else if (level->state == LIST_STATE_SAVED_NEW) {
            message.message = SAVES_SAVED_NEW_TEXT_ID;
        }
    }
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        message.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        message.transition_kind = TRANSITION_LEAVE;
    } else if (level->state == LIST_STATE_SAVED_OVER ||
               level->state == LIST_STATE_SAVED_NEW) {
        message.transition_kind = SAVES_MOVE_SAVED;
    } else if (level->state_before != level->state &&
               level->state == LIST_STATE_CHOOSING) {
        message.transition_kind = SAVES_MOVE_STATE;
    } else {
        message.transition_kind = request.moved ? SAVES_MOVE_CURSOR : 0;
    }
    menu_levels_set_flag(saves_message_bar_step_draw(&message),
                         LIST_FLAG_MESSAGE);
}

void save_summaries_mark(void)
{
    int found = 0;
    memset(save_summary_marks, 0, sizeof(save_summary_marks));
    for (int i = 0; i < SAVE_SUMMARIES; i++) {
        if (save_summaries[i].state != SAVE_SUMMARY_EMPTY) {
            save_summary_marks[i] = 1;
        } else if (!found) {
            found = 1;
            save_summary_marks[i] = 1;
        }
    }
}

int save_has_room_for_new(void)
{
    int room = 0;
    if (save_game_count() < SAVE_SLOTS) {
        ULARGE_INTEGER free_bytes;
        // @bug uninitialized: if GetDiskFreeSpaceExA fails, the room test
        // uses whatever the stack held in free_bytes
        GetDiskFreeSpaceExA(saves_root, &free_bytes, 0, 0);
        unsigned int free_blocks =
            (unsigned int)(free_bytes.QuadPart / SAVE_BLOCK_SIZE);
        // @bug arithmetic: XGetDiskClusterSizeA returns 0 on failure.
        // saved_game_blocks then divides by zero
        unsigned int cluster_size = XGetDiskClusterSizeA(saves_root);
        if (free_blocks >= saved_game_blocks(cluster_size)) {
            room = 1;
        }
    }
    return room;
}

void save_summary_fill(SavedGame *saved, SaveSummary *summary, int slot)
{
    summary->play_time = saved->play_time;
    if (summary->play_time < system_save.slot_play_times[slot]) {
        summary->play_time = system_save.slot_play_times[slot];
    }
    summary->money = saved->money;
    summary->health_max = saved->player_health_max_total;
    summary->health = saved->player_health_total;
    summary->points_max = saved->player_points_max;
    summary->points = saved->player_points;
    summary->kind = (unsigned char)saved->install_list;
    summary->variant = saved->kept_chapter_current;
    summary->story_chapter = saved->story_chapter;
    summary->slot_2_item = saved->player_slot_items[2];
    summary->state = SAVE_SUMMARY_USED;
    summary->score = saved->score;
    summary->difficulty = saved->difficulty;
    summary->tournament = saved->tournament;
    summary->whole_game_ranked = saved->whole_game_ranked;
    summary->unk_20 = saved->unk_1744f;
    summary->chapter = saved->chapter;
    summary->mode = saved->play_mode;
    summary->row_position = saved->row_position;
    summary->picture =
        save_picture_index(summary->kind, summary->variant, summary->mode);
    for (int i = 0; i < (int)sizeof(summary->name); i++) {
        summary->name[i] = saved->user_name[i];
    }
    for (int i = 0; i < (int)sizeof(summary->title); i++) {
        summary->title[i] = saved->summary_title[i];
    }
}
