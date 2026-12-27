// drawing code for the inventory pages and band, and list scrolling

#include "game/boot.h"
#include "game/chapter.h"
#include "game/mode.h"
#include "game/world.h"
#include "input/pad.h"
#ifdef NGB_ARM64
#include "item/table.h"
#endif
#include "map/link.h"
#include "menu/band.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/item_view.h"
#include "menu/level.h"
#include "menu/list_page.h"
#include "menu/map_view.h"
#include "menu/request.h"
#include "menu/stage_voice.h"
#include "menu/tabs.h"
#include "menu/text_cards.h"
#include "menu/transition.h"
#include "save/saved_game.h"
#include "sound/stream.h"
#include "ui/bank_slots.h"
#include "ui/technique_list.h"

// the shown rows the cursor stops at while the list scrolls, from the top
#define STOP_DOWN 4
#define STOP_UP 2
#define USABLE_STOP_DOWN 2
#define USABLE_STOP_UP 3

// the ways held over a map, in PageRequest.moved
#define MOVED_LEFT 1
#define MOVED_RIGHT 2
#define MOVED_UP 4
#define MOVED_DOWN 8
// change in map zoom per step with a trigger held
#define ZOOM_STEP 0.01F

// the marks of tab 0's list 0 or of tab 3's list 0, as the draws show them
unsigned char inventory_marks_shown[INVENTORY_LIST_SIZE];

void inventory_equip_draw(MenuLevel *level, int at_first)
{
    PageRequest page;
    page.mode = PAGE_CURSOR_IN_LIST;
    if (at_first) {
        page.mode = PAGE_CURSOR_ON_TABS;
    }
    if (level->item == EQUIP_WEAPONS) {
        page.ids = inventory_slot_0_ids;
        page.levels = inventory_slot_0_levels;
        page.held = 0;
        page.kinds = inventory_slot_0_marks;
        if (level->state == INVENTORY_TECHNIQUES) {
            // hide the ready mark. a visible ROW_KIND_TECHNIQUES_OPEN tells
            // equip_page_step_draw to hide the list behind the techniques
            for (int i = 0; i < INVENTORY_LIST_SIZE; i++) {
                if (inventory_slot_0_marks[i] == INVENTORY_MARK_READY) {
                    inventory_marks_shown[i] = INVENTORY_MARK_LISTED;
                } else {
                    inventory_marks_shown[i] = inventory_slot_0_marks[i];
                }
                // @hack redundant: retests level->state. the condition needs
                // only i == level->row
                if (level->state && i == level->row) {
                    inventory_marks_shown[i] = ROW_KIND_TECHNIQUES_OPEN;
                }
            }
            page.kinds = inventory_marks_shown;
        }
        page.count = inventory_slot_0_count;
        page.choice = INVENTORY_CHOICE_SLOT_0;
    } else if (level->item == EQUIP_PROJECTILES) {
        page.count = inventory_slot_1_count;
        page.ids = inventory_slot_1_ids;
        page.levels = 0;
        page.held = inventory_slot_1_flags;
        page.kinds = inventory_slot_1_marks;
        page.choice = INVENTORY_CHOICE_SLOT_1;
    } else {
        page.count = inventory_slot_7_count;
        page.ids = inventory_slot_7_ids;
        page.levels = 0;
        page.held = inventory_slot_7_flags;
        page.kinds = inventory_slot_7_marks;
        page.choice = INVENTORY_CHOICE_SLOT_7;
    }
    ItemViewRequest view;
    view.kind = view.choice = page.choice;
    page.index = level->row;
    page.index_before = level->row_before;
    // @hack redundant: separate arms make the same move here and in the other
    // tabs instead of one arm testing either condition
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        page.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        page.state = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        page.state = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        page.state = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_ASKING &&
               level->state_before != INVENTORY_ASKING) {
        page.state = PAGE_PICK;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        page.state = PAGE_PICK;
    } else {
        page.state = 0;
    }
    page.items = INVENTORY_ROWS_SHOWN;
    page.first = 0;
    if (page.count > INVENTORY_ROWS_SHOWN) {
        ScrollWindow window = {INVENTORY_ROWS_SHOWN, STOP_DOWN, STOP_UP};
        level->first_row = list_scroll_top(level, &window, level->row,
                                           level->row_before, page.count);
        page.first = level->first_row;
    }
    menu_levels_set_flag(equip_page_step_draw(&page), MENU_FLAG_PAGE);
    if (level->item == EQUIP_WEAPONS) {
        view.item = inventory_slot_0_ids[level->row];
        view.item_before = inventory_slot_0_ids[level->row_before];
        view.level = inventory_slot_0_levels[level->row];
        view.level_before = inventory_slot_0_levels[level->row_before];
    } else if (level->item == EQUIP_PROJECTILES) {
        view.item = inventory_slot_1_ids[level->row];
        view.item_before = inventory_slot_1_ids[level->row_before];
        view.held = inventory_slot_1_flags[level->row];
        view.held_before = inventory_slot_1_flags[level->row_before];
    } else {
        view.item = inventory_slot_7_ids[level->row];
        view.item_before = inventory_slot_7_ids[level->row_before];
        view.held = inventory_slot_7_flags[level->row];
        view.held_before = inventory_slot_7_flags[level->row_before];
    }
    view.mode = page.mode;
    if (menu_levels.levels[0].item_before != menu_levels.levels[0].item) {
        view.transition_kind = PAGE_TAB_CHANGE;
    } else if (menu_levels.phase == MENU_PHASE_ENTER) {
        view.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        view.transition_kind = TRANSITION_LEAVE;
    } else if (level->opened) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        view.transition_kind = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        view.transition_kind = PAGE_PICK;
    } else {
        view.transition_kind = 0;
    }
    menu_levels_set_flag(item_view_step_draw(&view), MENU_FLAG_ITEM_VIEW);
    if (level->state == INVENTORY_TECHNIQUES) {
        PageRequest techniques = page;
        if (level->state_before != INVENTORY_TECHNIQUES) {
            techniques.state = TECHNIQUE_LIST_OPENING;
            unsigned short key = TECHNIQUES_KEY;
            if (language == LANGUAGE_JAPANESE &&
                !key_slot_is_loaded(TECHNIQUES_KEY)) {
                key_slots_take(1, &key, 1);
            }
        }
        // @hack redundant: copies the list again and changes choice.
        // technique_list_draw reads only state and scroll, so only scroll
        // needs setting
        techniques.count = inventory_slot_0_count;
        techniques.choice = INVENTORY_CHOICE_TECHNIQUES;
        techniques.ids = inventory_slot_0_ids;
        techniques.levels = inventory_slot_0_levels;
        techniques.held = 0;
        techniques.kinds = inventory_marks_shown;
        techniques.scroll = level->page_value;
        technique_list_draw(&techniques, inventory_slot_0_ids[level->row]);
    } else if (level->state_before == INVENTORY_TECHNIQUES) {
        item_names_key_take();
    }
}

void inventory_prompt_draw(unsigned char event)
{
    PromptRequest request;
    unsigned char tab = menu_levels.levels[0].item;
    request.message = 0;
    if (tab == MENU_TAB_USABLE) {
        if (event == PROMPT_ASKING) {
            request.message = INVENTORY_USABLE_ASKING_TEXT_ID;
        } else if (event == PROMPT_LIST_OPEN) {
            request.message = INVENTORY_LIST_OPEN_TEXT_ID;
        } else if (event == PROMPT_NOT_USED) {
            request.message = INVENTORY_NOT_USED_TEXT_ID;
        } else if (event == PROMPT_LIST_ASKING) {
            request.message = INVENTORY_LIST_ASKING_TEXT_ID;
        }
    } else if (tab == MENU_TAB_NINPO) {
        if (event == PROMPT_ASKING) {
            request.message = INVENTORY_ASKING_TEXT_ID;
        } else if (event == PROMPT_LIST_OPEN) {
            request.message = INVENTORY_NINPO_LIST_OPEN_TEXT_ID;
        } else if (event == PROMPT_TAKEN) {
            request.message = INVENTORY_TAKEN_TEXT_ID;
        } else if (event == PROMPT_HELD) {
            request.message = INVENTORY_HELD_TEXT_ID;
        }
    } else if (tab == MENU_TAB_EQUIP) {
        if (event == PROMPT_ASKING) {
            request.message = INVENTORY_ASKING_TEXT_ID;
        } else if (event == PROMPT_TAKEN) {
            request.message = INVENTORY_TAKEN_TEXT_ID;
        } else if (event == PROMPT_HELD) {
            request.message = INVENTORY_HELD_TEXT_ID;
        }
    } else {
        request.message = event ? INVENTORY_ASKING_TEXT_ID : 0;
    }
    unsigned char state = menu_levels.levels[1].state;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        request.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        request.transition_kind = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before != tab) {
        request.transition_kind = PAGE_TAB_CHANGE;
    } else if (menu_levels.levels[1].opened) {
        request.transition_kind = PAGE_LIST_CHANGE;
    } else if (menu_levels.levels[1].page == INVENTORY_PAGE_USABLE &&
               menu_levels.levels[1].state_before != state && !state &&
               (menu_levels.levels[1].state_before & INVENTORY_LIST_OPEN)) {
        request.transition_kind = PAGE_LEVEL_UP_CLOSE;
    } else if (menu_levels.levels[1].page == INVENTORY_PAGE_USABLE &&
               (state == INVENTORY_SLOT_2_OPEN ||
                state == INVENTORY_SLOT_0_OPEN) &&
               menu_levels.levels[1].state_before != state) {
        request.transition_kind = PAGE_LEVEL_UP_OPEN;
    } else if (tab != MENU_TAB_MAPS && state == INVENTORY_LOADING &&
               menu_levels.levels[1].state_before != state) {
        // on MENU_TAB_USABLE this also matches INVENTORY_USING
        request.transition_kind = PAGE_PICK;
    } else {
        request.transition_kind = 0;
    }
    int current = menu_levels.current;
    request.level = current ? PROMPT_SECOND_LEVEL : PROMPT_FIRST_LEVEL;
    switch (tab) {
    case MENU_TAB_EQUIP:
        if (menu_levels.levels[1].item == EQUIP_WEAPONS) {
            request.list = INVENTORY_CHOICE_SLOT_0;
            request.mark = inventory_slot_0_marks[menu_levels.levels[1].row];
            if (state == INVENTORY_TECHNIQUES) {
                request.mark = PROMPT_MARK_TECHNIQUES;
            }
        } else if (menu_levels.levels[1].item == EQUIP_PROJECTILES) {
            request.list = INVENTORY_CHOICE_SLOT_1;
            request.mark = inventory_slot_1_marks[menu_levels.levels[1].row];
        } else {
            request.list = INVENTORY_CHOICE_SLOT_7;
            request.mark = inventory_slot_7_marks[menu_levels.levels[1].row];
        }
        break;
    case MENU_TAB_NINPO:
        request.list = INVENTORY_CHOICE_SLOT_2;
        request.mark = inventory_slot_2_marks[menu_levels.levels[1].row];
        break;
    case MENU_TAB_USABLE:
        request.list = INVENTORY_CHOICE_USABLE;
        break;
    case MENU_TAB_CARDS:
        switch (menu_levels.levels[1].item) {
        case CARDS_ITEMS:
            request.list = INVENTORY_CHOICE_DESCRIBED;
            if (state) {
                request.list = INVENTORY_CHOICE_DESCRIPTION;
            }
            break;
        case CARDS_CHAPTER:
            request.list = INVENTORY_CHOICE_CHAPTER;
            break;
        case CARDS_TITLE:
            request.list = INVENTORY_CHOICE_TITLE;
            break;
        }
        break;
    case MENU_TAB_MAPS:
        if (request.transition_kind == TRANSITION_ENTER) {
            // @hack redundant: the switch already matched MENU_TAB_MAPS
            if (menu_levels.levels[0].item == MENU_TAB_MAPS && state) {
                request.transition_kind = PAGE_ENTER_MAP_OPEN;
            }
        } else if (state) {
            if (!menu_levels.levels[1].state_before && current) {
                request.transition_kind = TRANSITION_MAP_OPEN;
            }
        } else {
            if (menu_levels.levels[1].state_before && current) {
                request.transition_kind = TRANSITION_MAP_CLOSE;
            }
        }
        request.list = INVENTORY_CHOICE_MAPS;
        break;
    default:
        request.list = INVENTORY_CHOICE_LEAVING_TAB;
        break;
    }
    // @bug uninitialized: on MENU_TAB_CARDS only MENU_REQUEST_INVENTORY_CARDS
    // sets request.mark. if the unset mark matches PROMPT_MARK_CARDS, list 2
    // shows that request's prompt in another request
    if (menu_task_request == MENU_REQUEST_INVENTORY_CARDS) {
        request.mark = PROMPT_MARK_CARDS;
    }
    menu_levels_set_flag(menu_band_step_draw(&request), MENU_FLAG_BAND);
}

void inventory_usable_draw(MenuLevel *level, int at_first)
{
    PageRequest page;
    page.mode = PAGE_CURSOR_IN_LIST;
    if (at_first) {
        page.mode = PAGE_CURSOR_ON_TABS;
    }
    if (level->state & INVENTORY_SLOT_2_OPEN) {
        page.ids = inventory_slot_2_ids;
        page.levels = inventory_slot_2_levels;
        page.held = 0;
        page.kinds = inventory_slot_2_marks;
        page.choice = INVENTORY_CHOICE_USABLE;
        page.index = level->row;
        page.index_before = level->row_before;
        page.count = inventory_slot_2_count;
    } else if (level->state & INVENTORY_SLOT_0_OPEN) {
        page.ids = inventory_slot_0_ids;
        page.levels = inventory_slot_0_levels;
        page.held = 0;
        page.kinds = inventory_slot_0_marks;
        page.choice = INVENTORY_CHOICE_USABLE;
        page.index = level->row;
        page.index_before = level->row_before;
        page.count = inventory_slot_0_count;
    } else {
        page.ids = inventory_usable_ids;
        page.levels = 0;
        page.held = inventory_usable_held;
        page.kinds = inventory_usable_marks;
        page.choice = INVENTORY_CHOICE_USABLE;
        page.index = level->row;
        page.index_before = level->row_before;
        page.count = inventory_usable_count;
    }
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        page.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        page.state = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        page.state = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        page.state = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_ASKING &&
               level->state_before != INVENTORY_ASKING) {
        page.state = PAGE_PICK;
    } else if (level->state == INVENTORY_USING &&
               level->state_before != INVENTORY_USING) {
        page.state = PAGE_PICK;
    } else if (level->state == INVENTORY_SLOT_2_OPEN &&
               level->state_before != INVENTORY_SLOT_2_OPEN) {
        page.state = PAGE_LEVEL_UP_OPEN;
    } else if (level->state == INVENTORY_SLOT_0_OPEN &&
               level->state_before != INVENTORY_SLOT_0_OPEN) {
        page.state = PAGE_LEVEL_UP_OPEN;
    } else if (level->state_before != level->state && !level->state &&
               (level->state_before & INVENTORY_SLOT_2_OPEN)) {
        page.state = PAGE_LEVEL_UP_CLOSE;
    } else if (level->state_before != level->state && !level->state &&
               (level->state_before & INVENTORY_SLOT_0_OPEN)) {
        page.state = PAGE_LEVEL_UP_CLOSE;
    } else {
        page.state = 0;
    }
    page.items = INVENTORY_USABLE_ROWS_SHOWN;
    page.first = 0;
    if (page.count > INVENTORY_USABLE_ROWS_SHOWN) {
        ScrollWindow window = {INVENTORY_USABLE_ROWS_SHOWN, USABLE_STOP_DOWN,
                               USABLE_STOP_UP};
        level->first_row = list_scroll_top(level, &window, page.index,
                                           page.index_before, page.count);
        page.first = level->first_row;
    }
    menu_levels_set_flag(usable_page_step_draw(&page), MENU_FLAG_PAGE);
    ItemViewRequest view;
#ifdef NGB_ARM64
    // as tab 0 does. neither is a shop list or a card
    view.kind = view.choice = page.choice;
    view.mode = page.mode;
#endif
    if (level->state & INVENTORY_SLOT_2_OPEN) {
        view.item = inventory_slot_2_ids[level->row];
        view.item_before = inventory_slot_2_ids[level->row_before];
    } else if (level->state & INVENTORY_SLOT_0_OPEN) {
        view.item = inventory_slot_0_ids[level->row];
        view.item_before = inventory_slot_0_ids[level->row_before];
    } else {
        view.item = inventory_usable_ids[level->row];
        view.held = inventory_usable_held[level->row];
        view.item_before = inventory_usable_ids[level->row_before];
        view.held_before = inventory_usable_held[level->row_before];
        view.mode = page.mode;
    }
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        view.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        view.transition_kind = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        view.transition_kind = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        view.transition_kind = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_USING &&
               level->state_before != INVENTORY_USING) {
        view.transition_kind = PAGE_PICK;
    } else if (level->state == INVENTORY_SLOT_2_OPEN &&
               level->state_before != INVENTORY_SLOT_2_OPEN) {
        view.transition_kind = PAGE_LEVEL_UP_OPEN;
    } else if (level->state == INVENTORY_SLOT_0_OPEN &&
               level->state_before != INVENTORY_SLOT_0_OPEN) {
        view.transition_kind = PAGE_LEVEL_UP_OPEN;
    } else if (level->state_before != level->state && !level->state &&
               (level->state_before & INVENTORY_SLOT_2_OPEN)) {
        view.transition_kind = PAGE_LEVEL_UP_CLOSE;
    } else if (level->state_before != level->state && !level->state &&
               (level->state_before & INVENTORY_SLOT_0_OPEN)) {
        view.transition_kind = PAGE_LEVEL_UP_CLOSE;
    } else {
        view.transition_kind = 0;
    }
    // @bug uninitialized: view.kind and view.choice are unset. a shop list
    // kind stops the view sliding in and out. INVENTORY_CHOICE_CHAPTER and
    // INVENTORY_CHOICE_TITLE suppress the draw. while a slot list is open
    // view.mode is unset too, dimming the item unless it happens to be
    // ITEM_VIEW_LIT
    menu_levels_set_flag(item_view_step_draw(&view), MENU_FLAG_ITEM_VIEW);
}

void inventory_ninpo_draw(MenuLevel *level, int at_first)
{
    PageRequest page;
    page.mode = PAGE_CURSOR_IN_LIST;
    if (at_first) {
        page.mode = PAGE_CURSOR_ON_TABS;
    }
    page.index = level->row;
    page.index_before = level->row_before;
    page.ids = inventory_slot_2_ids;
    page.levels = inventory_slot_2_levels;
    page.held = 0;
    page.kinds = inventory_slot_2_marks;
    page.choice = INVENTORY_CHOICE_SLOT_2;
    page.count = inventory_slot_2_count;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        page.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        page.state = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        page.state = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        page.state = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_ASKING &&
               level->state_before != INVENTORY_ASKING) {
        page.state = PAGE_PICK;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        page.state = PAGE_PICK;
    } else {
        page.state = 0;
    }
    page.items = INVENTORY_ROWS_SHOWN;
    page.first = 0;
    if (page.count > INVENTORY_ROWS_SHOWN) {
        ScrollWindow window = {INVENTORY_ROWS_SHOWN, STOP_DOWN, STOP_UP};
        level->first_row = list_scroll_top(level, &window, level->row,
                                           level->row_before, page.count);
        page.first = level->first_row;
    }
    menu_levels_set_flag(ninpo_page_step_draw(&page), MENU_FLAG_PAGE);
    ItemViewRequest view;
#ifdef NGB_ARM64
    // as tab 0 does. neither is a shop list or a card
    view.kind = view.choice = page.choice;
#endif
    view.item = inventory_slot_2_ids[level->row];
    view.item_before = inventory_slot_2_ids[level->row_before];
    view.mode = page.mode;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        view.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        view.transition_kind = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        view.transition_kind = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        view.transition_kind = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        view.transition_kind = PAGE_PICK;
    } else {
        view.transition_kind = 0;
    }
    // @bug uninitialized: view.kind and view.choice are unset. a shop list
    // kind stops the view sliding in and out. INVENTORY_CHOICE_CHAPTER and
    // INVENTORY_CHOICE_TITLE suppress the draw
    menu_levels_set_flag(item_view_step_draw(&view), MENU_FLAG_ITEM_VIEW);
}

void inventory_cards_draw(MenuLevel *level, int at_first)
{
    PageRequest page;
    unsigned short row_id;
    unsigned char row_kind;
    page.mode = PAGE_CURSOR_IN_LIST;
    if (at_first) {
        page.mode = PAGE_CURSOR_ON_TABS;
    }
    switch (level->item) {
    case CARDS_ITEMS:
        page.choice = INVENTORY_CHOICE_DESCRIBED;
        page.ids = inventory_described_ids;
        page.levels = 0;
        page.held = 0;
        // a visible ROW_KIND_FOCUSED hides the list behind the description
        for (unsigned short i = 0; i < INVENTORY_LIST_SIZE; i++) {
            if (level->state && i == level->row) {
                inventory_marks_shown[i] = ROW_KIND_FOCUSED;
            } else {
                inventory_marks_shown[i] = inventory_described_marks[i];
            }
            // @hack redundant: both stores set the same row kind
            if (level->state && i == level->row) {
                inventory_marks_shown[i] = ROW_KIND_FOCUSED;
            }
        }
        page.kinds = inventory_marks_shown;
        page.count = inventory_described_count;
        break;
    case CARDS_CHAPTER:
        row_id = chapter;
        page.choice = INVENTORY_CHOICE_CHAPTER;
        row_kind = ROW_KIND_FOCUSED;
        page.ids = &row_id;
        page.levels = 0;
        page.held = 0;
        page.kinds = &row_kind;
        page.count = 1;
        break;
    case CARDS_TITLE:
        row_id = saved_game.card_title;
        page.choice = INVENTORY_CHOICE_TITLE;
        row_kind = ROW_KIND_FOCUSED;
        page.ids = &row_id;
        page.levels = 0;
        page.held = 0;
        page.kinds = &row_kind;
        page.count = 1;
        break;
    }
    page.index = level->row;
    page.index_before = level->row_before;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        page.state = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        page.state = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        page.state = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        page.state = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_DESCRIBED &&
               level->state_before != INVENTORY_DESCRIBED) {
        page.state = PAGE_PICK;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        // neither the page nor the item view sees INVENTORY_LOADING here
        page.state = PAGE_PICK;
    } else {
        page.state = 0;
    }
    page.items = INVENTORY_ROWS_SHOWN;
    page.first = 0;
    if (page.count > INVENTORY_ROWS_SHOWN) {
        ScrollWindow window = {INVENTORY_ROWS_SHOWN, STOP_DOWN, STOP_UP};
        level->first_row = list_scroll_top(level, &window, level->row,
                                           level->row_before, page.count);
        page.first = level->first_row;
    }
    menu_levels_set_flag(cards_page_step_draw(&page), MENU_FLAG_PAGE);
    ItemViewRequest view;
#ifdef NGB_ARM64
    // no shop list, and no item for the cards
    view.kind = page.choice;
    view.item = view.item_before = ITEM_NONE;
#endif
    view.mode = page.mode;
    view.choice = page.choice;
    if (level->item == CARDS_ITEMS) {
        view.item = inventory_described_ids[level->row];
        view.item_before = inventory_described_ids[level->row_before];
    }
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        view.transition_kind = TRANSITION_ENTER;
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        view.transition_kind = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        view.transition_kind = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        view.transition_kind = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        view.transition_kind = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        view.transition_kind = PAGE_PICK;
    } else {
        view.transition_kind = 0;
    }
    // @bug uninitialized: view.kind can match a shop list and skip the
    // slide. chapter and title cards also leave both item IDs unset.
    // item_view_step can copy one to item_shown and pass it to
    // item_list_key_take on entry
    menu_levels_set_flag(item_view_step_draw(&view), MENU_FLAG_ITEM_VIEW);
    switch (level->item) {
    case CARDS_ITEMS:
        if (level->state) {
            PageRequest description = page;
            description.offset = level->description_scroll;
            // @hack redundant: description_draw needs only offset and never
            // reads index
            description.index = level->page_value;
            description_draw(inventory_described_ids[level->row], &description);
        }
        break;
    case CARDS_CHAPTER:
        if (saved_game.tournament != 3 &&
            game_mode_running != MODE_MISSION_PLAY) {
            chapter_card_step_draw(chapter_current);
        }
        break;
    case CARDS_TITLE:
        title_card_step_draw(saved_game.card_title,
                             saved_game.card_titles_dim[saved_game.card_title]);
        break;
    }
    // @hack redundant: two arms release the voice instead of one arm testing
    // either condition
    if (level->item != CARDS_TITLE) {
        if (stream_sound_is_playing(
                title_card_voice_number(title_card_voice_id()))) {
            title_card_voice_release();
        }
    } else if (page.mode != PAGE_CURSOR_IN_LIST) {
        if (stream_sound_is_playing(
                title_card_voice_number(title_card_voice_id()))) {
            title_card_voice_release();
        }
    } else if (page.state == PAGE_TAB_CHANGE ||
               page.state == PAGE_LIST_CHANGE ||
               page.state == TRANSITION_ENTER) {
        title_card_voice_play();
    }
}

void inventory_maps_draw(MenuLevel *level, int at_first)
{
    PageRequest page;
    page.mode = PAGE_CURSOR_IN_LIST;
    if (at_first) {
        page.mode = PAGE_CURSOR_ON_TABS;
    }
    if (level->state == 0) {
        page.ids = inventory_map_ids;
        page.index = level->row;
        page.index_before = level->row_before;
        page.count = inventory_map_count;
        page.kinds = inventory_map_marks;
        page.choice = INVENTORY_CHOICE_MAPS;
        page.items = INVENTORY_ROWS_SHOWN;
        page.first = 0;
        if (page.count > INVENTORY_ROWS_SHOWN) {
            ScrollWindow window = {INVENTORY_ROWS_SHOWN, STOP_DOWN, STOP_UP};
            level->first_row = list_scroll_top(level, &window, level->row,
                                               level->row_before, page.count);
            page.first = level->first_row;
        }
    } else if (level->state == INVENTORY_MAP_SHOWN) {
        page.ids = inventory_map_words;
        page.index = level->page_value;
        page.index_before = level->page_value_before;
        page.count = inventory_map_word_count;
        int dy = 0;
        int dx = 0;
        int held = pads[player_pads[0]].held;
        page.kinds = inventory_map_marks;
        page.choice = INVENTORY_CHOICE_MAP;
        page.items = INVENTORY_ROWS_SHOWN;
        page.first = 0;
        float zoom = 0.0F;
        // moved starts unset and no draw reads it
        if (held & PAD_WAY_RIGHT) {
            page.moved |= MOVED_RIGHT;
            dx = -1;
        } else if (held & PAD_WAY_LEFT) {
            page.moved |= MOVED_LEFT;
            dx = 1;
        }
        if (held & PAD_WAY_DOWN) {
            page.moved |= MOVED_DOWN;
            dy = -1;
        } else if (held & PAD_WAY_UP) {
            page.moved |= MOVED_UP;
            dy = 1;
        }
        if (held & PAD_RIGHT_TRIGGER) {
            zoom = ZOOM_STEP;
        } else if (held & PAD_LEFT_TRIGGER) {
            zoom = -ZOOM_STEP;
        }
        map_view_zoom(zoom);
        map_view_pan(dx, dy);
    }
#ifdef NGB_ARM64
    else {
        // the map stays up while it leaves
        page.ids = inventory_map_words;
        page.index = level->page_value;
        page.index_before = level->page_value_before;
        page.count = inventory_map_word_count;
        page.kinds = inventory_map_marks;
        page.choice = INVENTORY_CHOICE_MAP;
        page.items = INVENTORY_ROWS_SHOWN;
        page.first = 0;
    }
#endif
    // @bug uninitialized: neither arm runs when leaving a shown map in
    // INVENTORY_MAP_LEAVING. choice, ids, index, index_before, count, items
    // and first remain unset. only MENU_REQUEST_MAP_ITEM from a stage sets
    // page.kinds below. if choice selects the list or either map layout,
    // maps_page_step_draw reads those unset fields
    page.levels = 0;
    page.held = 0;
    if (menu_levels.phase == MENU_PHASE_ENTER) {
        page.state = TRANSITION_ENTER;
        if (level->state == INVENTORY_MAP_SHOWN) {
            page.state = PAGE_ENTER_MAP_OPEN;
        }
    } else if (menu_levels.phase == MENU_PHASE_LEAVE) {
        page.state = TRANSITION_LEAVE;
    } else if (menu_levels.levels[0].item_before !=
               menu_levels.levels[0].item) {
        page.state = PAGE_TAB_CHANGE;
    } else if (level->opened) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->item_before != level->item) {
        page.state = PAGE_LIST_CHANGE;
    } else if (level->row_before != level->row) {
        page.state = PAGE_ROW_CHANGE;
    } else if (level->state == INVENTORY_MAP_SHOWN &&
               level->page_value_before != level->page_value) {
        page.state = PAGE_ROW_CHANGE;
    } else if (level->state == 0 && level->state_before) {
        page.state = TRANSITION_MAP_CLOSE;
    } else if (level->state == INVENTORY_MAP_SHOWN && !level->state_before) {
        page.state = TRANSITION_MAP_OPEN;
    } else if (level->state == INVENTORY_LOADING &&
               level->state_before != INVENTORY_LOADING) {
        // this tab never enters INVENTORY_LOADING
        page.state = PAGE_PICK;
    } else {
        page.state = 0;
    }
    // map_page_draw looks up the label by word index. the stage label
    // replaces the map marks at those indices
    if (menu_task_request == MENU_REQUEST_MAP_ITEM && menu_from_stage) {
        for (int i = 0; i < inventory_map_word_count; i++) {
            inventory_map_marks[i] = ROW_KIND_MAP_FROM_STAGE;
        }
        page.kinds = inventory_map_marks;
    }
    // @bug uninitialized: the list of maps passes the unset page.view_choice
    // to the item view. INVENTORY_CHOICE_CHAPTER and INVENTORY_CHOICE_TITLE
    // suppress its draw
    menu_levels_set_flag(maps_page_step_draw(&page), MENU_FLAG_PAGE);
}

unsigned char list_scroll_top(MenuLevel *level, ScrollWindow *window,
                              unsigned char cursor, unsigned char previous,
                              unsigned char count)
{
    // count now gives the last row, or 0 for an empty list
    if (count > 0) {
        count--;
    }
    unsigned char top = level->first_row;
    unsigned char rows = window->rows;
    unsigned char bottom = rows + top - 1;
    if (bottom > count) {
        bottom = count;
    }
    if (cursor > previous) {
        if (bottom < count) {
            unsigned char lower = window->lower;
            if (lower + top < cursor && lower < cursor) {
                bottom = rows - lower + cursor - 1;
                if (bottom > count) {
                    bottom = count;
                    top = count - rows + 1;
                } else {
                    top = cursor - lower;
                    bottom = rows + top - 1;
                }
            }
        }
    } else if (cursor < previous) {
        if (top > 0) {
            unsigned char upper = window->upper;
            if (upper + top >= cursor && upper <= cursor) {
                bottom = rows - upper + cursor - 1;
                if (bottom > count) {
                    bottom = count;
                    // @bug logic: count - upper leaves the window past the end
                    // of the list. scrolling down uses count - rows + 1 to show
                    // the last full window
                    top = count - upper;
                } else {
                    top = cursor - upper;
                    bottom = rows + top - 1;
                }
            }
        }
    }
    if (cursor != previous && (top > cursor || bottom < cursor)) {
        top = cursor;
    }
    return top;
}
