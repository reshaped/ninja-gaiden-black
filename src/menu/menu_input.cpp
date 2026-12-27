// finds menu pages and items, moves the cursor and reads the pad's commands

#include "menu/level.h"
#include "menu/pad_bindings.h"
#include "sound/play.h"

// take the page's way back if the pad asks for it. it sets level's back, code
// and back_item and returns 1, or clears back and returns 0
int menu_back_take(MenuLevel *level)
{
    int taken = 0;
    level->back = 0;
    MenuPage *page = level->page_entry;
    if (page->back_page != MENU_BACK_NONE) {
        int command = pad_bindings_command(menu_bindings[page->bindings]);
        if (command == MENU_COMMAND_CONFIRM ||
            (command == MENU_COMMAND_BACK_FROM_ROW && level->row == 0 &&
             level->state == 0) ||
            (command == MENU_COMMAND_BACK_FROM_TOP && level->item == 0 &&
             level->item_before == 0 && level->state == 0)) {
            taken = 1;
            level->back = 1;
            level->code = page->back_page;
            level->back_item = page->back_item;
        }
    }
    return taken;
}

void menu_cursor_step(MenuLevel *level)
{
    level->item_before = level->item;
    if (level->flags) {
        return;
    }
    MenuPage *page = level->page_entry;
    if (page->kind == MENU_BINDING_NONE) {
        return;
    }
    PadBinding *bindings;
    if (!page->alternate) {
        bindings = menu_bindings[page->kind];
    } else {
        bindings = menu_alternate_bindings[page->kind];
    }
    unsigned char first = page->first;
    unsigned char last = page->last;
    if (last == MENU_LIST_LAST) {
        last = menu_levels.list_last;
    }
    int command = pad_bindings_command(bindings);
    switch (command) {
    case MENU_COMMAND_NEXT:
    case MENU_COMMAND_NEXT_CONFIRM:
        if (level->item < last) {
            level->item++;
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        } else if (page->wrap && level->item != first) {
            level->item = first;
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
        if (command == MENU_COMMAND_NEXT_CONFIRM) {
            level->confirm_pending = 1;
        }
        break;
    case MENU_COMMAND_PREVIOUS:
    case MENU_COMMAND_PREVIOUS_CONFIRM:
        if (level->item > first) {
            level->item--;
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        } else if (page->wrap && level->item != last) {
            level->item = last;
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
        if (command == MENU_COMMAND_PREVIOUS_CONFIRM) {
            level->confirm_pending = 1;
        }
        break;
    }
}

MenuPage *menu_page_find(unsigned char key, MenuPage *pages)
{
    // @hack link: break with a null page to keep this search inline in menu_run
    MenuPage *page = pages;
    while (key != page->key) {
        if (page->key == MENU_END_KEY) {
            page = 0;
            break;
        }
        page++;
    }
    return page;
}

MenuItem *menu_item_find(unsigned char key, MenuItem *items)
{
    // @hack link: break on MENU_ANY_KEY or a null item to keep this search
    // inline in menu_run
    MenuItem *item = items;
    while (key != item->key) {
        if (item->key == MENU_ANY_KEY) {
            break;
        }
        if (item->key == MENU_END_KEY) {
            item = 0;
            break;
        }
        item++;
    }
    return item;
}

int value_move_in_range(int value, int delta, int wrap, int high, int low)
{
    int result = value;
    int sum = value + delta;
    if (delta > 0) {
        if (sum <= high) {
            result = sum;
        } else if (wrap) {
            result = sum - high + low - 1;
        } else {
            result = high;
        }
    } else if (delta < 0) {
        if (sum >= low) {
            result = sum;
        } else if (wrap) {
            result = sum - low + high + 1;
        } else {
            result = low;
        }
    }
    return result;
}

void menu_command_take(MenuLevel *level)
{
    MenuItem *item = level->item_entry;
    level->code = MENU_CODE_NONE;
    level->delta = 0;
    if (item->input.kind == MENU_BINDING_A_X_UNHELD ||
        item->input.kind == MENU_BINDING_CONFIRM_UNHELD) {
        level->confirm_pending = 0;
    }
    if (!(level->flags & MENU_LEVEL_BUSY) || level->confirm_pending) {
        if (!menu_back_take(level)) {
            // unset for MENU_BINDING_NONE. no case below reads it then
            int command;
            if (level->confirm_pending) {
                command = MENU_COMMAND_CONFIRM;
            } else if (item->input.kind != MENU_BINDING_NONE) {
                if (!item->input.alternate) {
                    command =
                        pad_bindings_command(menu_bindings[item->input.kind]);
                } else {
                    command = pad_bindings_command(
                        menu_alternate_bindings[item->input.kind]);
                }
            }
            switch (item->input.kind) {
            case MENU_BINDING_CONFIRM:
            case MENU_BINDING_A_X:
            case MENU_BINDING_A_X_UNHELD:
            case MENU_BINDING_CONFIRM_OR_DOWN:
            case MENU_BINDING_CONFIRM_UNHELD:
                if (command == MENU_COMMAND_CONFIRM) {
                    level->code = item->action_unsigned;
                }
                break;
            case MENU_BINDING_LEFT_RIGHT:
            case MENU_BINDING_UP_DOWN:
                if (command == MENU_COMMAND_NEXT) {
                    level->delta = 1;
                } else if (command == MENU_COMMAND_PREVIOUS) {
                    level->delta = -1;
                } else if (command == MENU_COMMAND_NEXT_FAR) {
                    level->delta = 2;
                } else if (command == MENU_COMMAND_PREVIOUS_FAR) {
                    level->delta = -2;
                }
                break;
            }
        }
    }
    level->confirm_pending = 0;
}
