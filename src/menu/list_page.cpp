// draws the pages of inventory tabs 0 to 3, whose lists list_page_step moves

#include "game/chapter.h"
#include "item/table.h"
#include "math/float.h"
#include "menu/inventory.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/pages.h"
#include "menu/status.h"
#include "menu/tabs.h"
#include "menu/transition.h"
#include "system/compiler.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "menu/list_page/values.inc"

unsigned short level_up_spent_item = LEVEL_UP_ITEM_INITIAL;

unsigned short list_page_choice;

PageRequest list_page_request;

// fade_other reaches 0 this many steps before a TRANSITION_LEAVE ends
#define LEAVE_LEAD_STEPS 4
#define NIN_UP_LEVEL_UP_IMAGE 0x44e
#define GRW_WEP_LEVEL_UP_IMAGE 0x7dc

// start the requested move and advance the current one. return 1 while
// the page blocks input (menu/list_page.h).
//
// request keys and pictures on entry or when a tab or list change finishes
// waiting. row changes and upgrade moves need only pictures. at rest,
// remember the page request and choice
int list_page_step(Transition *transition, PageRequest *request)
{
    int result = 0;
    list_page_choice = request->choice;
    switch (request->state) {
    case TRANSITION_ENTER:
        transition_stop(transition);
        // @hack redundant: steps cleared again after transition_stop
        transition->steps = 0;
        transition->kind = request->state;
        transition->remaining = TRANSITION_STEPS;
        // @hack redundant: list_page_choice set again to what it holds
        list_page_choice = request->choice;
        list_page_choice_settled = request->choice;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        // @hack redundant: the slot cases repeat the default
        switch (request->choice) {
        case INVENTORY_CHOICE_CHAPTER: {
            unsigned short id = chapter_current;
            item_slots_take(&id, CATALOG_CHAPTER_IMAGE, 0, 1);
            item_names_key_take();
            chapter_screen_key_take();
            break;
        }
        case INVENTORY_CHOICE_TITLE: {
            unsigned short id = 0;
            item_slots_take(&id, CATALOG_TITLE_LOGO, 0, 1);
            item_names_key_take();
            card_titles_key_take();
            break;
        }
        case INVENTORY_CHOICE_DESCRIBED:
            item_names_key_take();
            description_key_take();
            list_pictures_take(request->ids, request->count, request->index);
            break;
        case INVENTORY_CHOICE_MAPS:
            item_names_key_take();
            map_picture_take(request);
            break;
        case INVENTORY_CHOICE_SLOT_0:
        case INVENTORY_CHOICE_SLOT_1:
        case INVENTORY_CHOICE_SLOT_7:
        case INVENTORY_CHOICE_SLOT_2:
            item_names_key_take();
            list_pictures_take(request->ids, request->count, request->index);
            break;
        default:
            item_names_key_take();
            list_pictures_take(request->ids, request->count, request->index);
            break;
        }
        break;
    case TRANSITION_LEAVE:
        transition->kind = request->state;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_MAP_CLOSE:
        transition->kind = TRANSITION_MAP_CLOSE;
        transition->remaining = TRANSITION_STEPS;
        break;
    case TRANSITION_MAP_OPEN:
        transition->kind = TRANSITION_MAP_OPEN;
        transition->remaining = TRANSITION_STEPS;
        break;
    case PAGE_ROW_CHANGE:
        page_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_ROW_CHANGE;
        transition->remaining = PAGE_HALF_MOVE_STEPS;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        transition->second_fade_on = 1;
        transition->wait = PAGE_PICTURE_WAIT;
        transition->busy_steps = PAGE_BUSY_STEPS;
        break;
    case PAGE_LIST_CHANGE:
        page_change_from_rest = 1;
        if (!menu_page_focused_before && menu_page_focused) {
            page_change_from_rest = 0;
        }
        transition->kind = PAGE_LIST_CHANGE;
        transition->remaining = 2 * PAGE_HALF_MOVE_STEPS;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        transition->wait = PAGE_PICTURE_WAIT;
        transition->busy_steps = PAGE_BUSY_STEPS;
        break;
    case PAGE_TAB_CHANGE:
        page_change_from_rest = transition->remaining == 0;
        transition->kind = PAGE_TAB_CHANGE;
        if (menu_tab == MENU_TAB_PAGELESS) {
            transition->remaining = PAGE_HALF_MOVE_STEPS;
            // @hack redundant: the barrier after setting remaining
            _ReadWriteBarrier();
        } else {
            transition->remaining = 2 * PAGE_HALF_MOVE_STEPS;
        }
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        level_up_raised_item = ITEM_NONE;
        item_level_up_mode = ITEM_LEVEL_UP_NONE;
        level_up_steps = 0;
        level_up_lit = 0;
        transition->second_fade_on = 1;
        transition->wait = PAGE_PICTURE_WAIT;
        transition->busy_steps = PAGE_BUSY_STEPS;
        break;
    case PAGE_LEVEL_UP_OPEN:
        transition->kind = PAGE_LEVEL_UP_OPEN;
        transition->remaining = 2 * PAGE_HALF_MOVE_STEPS;
        transition->wait = PAGE_PICTURE_WAIT;
        transition->busy_steps = 0;
        transition->second_fade_on = 1;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        page_change_from_rest = 1;
        if (item_inventory_list(request->ids[request->index]) ==
            INVENTORY_LIST_SLOT_2) {
            level_up_spent_item = ITEM_NIN_UP;
            item_level_up_prepare(NIN_UP_LEVEL_UP_IMAGE);
        } else {
            level_up_spent_item = ITEM_GRW_WEP;
            item_level_up_prepare(GRW_WEP_LEVEL_UP_IMAGE);
        }
        break;
    case PAGE_LEVEL_UP_CLOSE:
        transition->kind = PAGE_LEVEL_UP_CLOSE;
        transition->remaining = 2 * PAGE_HALF_MOVE_STEPS;
        transition->second_fade_steps = PAGE_SECOND_FADE_STEPS;
        level_up_raised_item = ITEM_NONE;
        item_level_up_mode = ITEM_LEVEL_UP_NONE;
        level_up_steps = 0;
        level_up_lit = 0;
        transition->second_fade_on = 1;
        transition->wait = PAGE_PICTURE_WAIT;
        transition->busy_steps = PAGE_BUSY_STEPS;
        break;
    }
    transition->steps++;
    float level;
    unsigned int elapsed;
    switch (transition->kind) {
    case TRANSITION_ENTER: {
        // @hack spelling: TRANSITION_PROGRESS written out without the cast
        level = (TRANSITION_STEPS - transition->remaining) *
                (1.0F / TRANSITION_STEPS);
        float away = 1.0F - level;
        transition->progress = level;
        transition->fade = away;
        transition->fade_other = 1.0F - away;
        transition->offset = ROWS_IN_OFFSET - float_to_int(away * ROWS_SLIDE);
        result = 1;
        break;
    }
    case TRANSITION_LEAVE:
        elapsed = TRANSITION_STEPS - transition->remaining;
        level = TRANSITION_FRACTION(elapsed);
        transition->fade = level;
        transition->fade_other =
            1.0F - TRANSITION_FRACTION(elapsed + LEAVE_LEAD_STEPS);
        LEVEL_CLAMP_IN_PLACE(transition->fade_other);
        transition->progress = level;
        // @hack redundant: rereads fade after a barrier, though the offset
        // calculation can use level
        _ReadWriteBarrier();
        transition->offset =
            ROWS_IN_OFFSET - float_to_int(transition->fade * ROWS_SLIDE);
        result = 1;
        break;
    case TRANSITION_MAP_CLOSE: {
        // @hack redundant: the barrier after elapsed
        elapsed = TRANSITION_STEPS - transition->remaining;
        _ReadWriteBarrier();
        result = 1;
        // @hack spelling: TRANSITION_FRACTION written out without the cast
        level = elapsed * (1.0F / TRANSITION_STEPS);
        float away = 1.0F - level;
        transition->progress = level;
        transition->fade = away;
        transition->fade_other = 1.0F - away;
        transition->offset = ROWS_IN_OFFSET - float_to_int(away * ROWS_SLIDE);
        break;
    }
    case TRANSITION_MAP_OPEN: {
        result = 1;
        level = TRANSITION_PROGRESS(transition);
        transition->fade = level;
        // @hack redundant: read fade back between the barriers even though
        // level holds the same value
        _ReadWriteBarrier();
        float fade = transition->fade;
        _ReadWriteBarrier();
        transition->fade_other = 1.0F - level;
        transition->progress = level;
        transition->offset = ROWS_IN_OFFSET - float_to_int(fade * ROWS_SLIDE);
        break;
    }
    case PAGE_ROW_CHANGE:
        if (transition->wait-- == 0) {
            list_pictures_take(request->ids, request->count, request->index);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            // @hack redundant: sets result to 0 here and below, though it
            // already holds 0
            result = 0;
        }
        break;
    case PAGE_TAB_CHANGE:
        // menu_tab keeps the old tab until the tabs settle. leaving
        // MENU_TAB_PAGELESS skips the outgoing half and finishes before
        // the tabs settle. otherwise fade runs twice and progress stays
        // at 1 throughout the incoming half
        if (menu_tab != MENU_TAB_PAGELESS) {
            elapsed = 2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
            if (elapsed < PAGE_HALF_MOVE_STEPS) {
                transition->fade = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
            } else {
                transition->fade = (elapsed - PAGE_HALF_MOVE_STEPS) *
                                   (1.0F / PAGE_HALF_MOVE_STEPS);
            }
            transition->progress = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
            LEVEL_CLAMP_IN_PLACE(transition->progress);
        } else {
            level = (PAGE_HALF_MOVE_STEPS - transition->remaining) *
                    (1.0F / PAGE_HALF_MOVE_STEPS);
            transition->fade = level;
            transition->progress = level;
        }
        if (transition->wait-- == 0) {
            // @hack redundant: described and slot lists repeat the default
            switch (request->choice) {
            case INVENTORY_CHOICE_CHAPTER: {
                unsigned short id = chapter_current;
                item_slots_take(&id, CATALOG_CHAPTER_IMAGE, 0, 1);
                item_names_key_take();
                chapter_screen_key_take();
                break;
            }
            case INVENTORY_CHOICE_TITLE: {
                unsigned short id = 0;
                item_slots_take(&id, CATALOG_TITLE_LOGO, 0, 1);
                item_names_key_take();
                card_titles_key_take();
                break;
            }
            case INVENTORY_CHOICE_DESCRIBED:
                item_names_key_take();
                list_pictures_take(request->ids, request->count,
                                   request->index);
                break;
            case INVENTORY_CHOICE_SLOT_0:
            case INVENTORY_CHOICE_SLOT_1:
            case INVENTORY_CHOICE_SLOT_7:
            case INVENTORY_CHOICE_SLOT_2:
                item_names_key_take();
                list_pictures_take(request->ids, request->count,
                                   request->index);
                break;
            default:
                item_names_key_take();
                list_pictures_take(request->ids, request->count,
                                   request->index);
                break;
            }
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    case PAGE_LIST_CHANGE:
        elapsed = 2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
        if (elapsed < PAGE_HALF_MOVE_STEPS) {
            transition->fade = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
        } else {
            transition->fade = (elapsed - PAGE_HALF_MOVE_STEPS) *
                               (1.0F / PAGE_HALF_MOVE_STEPS);
        }
        transition->progress = elapsed * (1.0F / (2 * PAGE_HALF_MOVE_STEPS));
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        if (transition->wait-- == 0) {
            // @hack redundant: the cases past the title's repeat the default
            switch (request->choice) {
            case INVENTORY_CHOICE_CHAPTER: {
                unsigned short id = chapter_current;
                item_slots_take(&id, CATALOG_CHAPTER_IMAGE, 0, 1);
                item_names_key_take();
                chapter_screen_key_take();
                break;
            }
            case INVENTORY_CHOICE_TITLE: {
                unsigned short id = 0;
                item_slots_take(&id, CATALOG_TITLE_LOGO, 0, 1);
                item_names_key_take();
                card_titles_key_take();
                break;
            }
            case INVENTORY_CHOICE_DESCRIBED:
                item_names_key_take();
                list_pictures_take(request->ids, request->count,
                                   request->index);
                break;
            case INVENTORY_CHOICE_SLOT_0:
            case INVENTORY_CHOICE_SLOT_1:
            case INVENTORY_CHOICE_SLOT_7:
            case INVENTORY_CHOICE_SLOT_2:
            case INVENTORY_CHOICE_MAPS:
            case INVENTORY_CHOICE_MAP_ALT:
            case INVENTORY_CHOICE_MAP:
                item_names_key_take();
                list_pictures_take(request->ids, request->count,
                                   request->index);
                break;
            default:
                item_names_key_take();
                list_pictures_take(request->ids, request->count,
                                   request->index);
                break;
            }
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    case PAGE_LEVEL_UP_OPEN:
        elapsed = 2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
        if (elapsed < PAGE_HALF_MOVE_STEPS) {
            transition->fade = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
        } else {
            transition->fade = (elapsed - PAGE_HALF_MOVE_STEPS) *
                               (1.0F / PAGE_HALF_MOVE_STEPS);
        }
        transition->progress = elapsed * (1.0F / (2 * PAGE_HALF_MOVE_STEPS));
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        if (transition->wait-- == 0) {
            list_pictures_take(request->ids, request->count, request->index);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    case PAGE_LEVEL_UP_CLOSE:
        elapsed = 2 * PAGE_HALF_MOVE_STEPS - transition->remaining;
        if (elapsed < PAGE_HALF_MOVE_STEPS) {
            transition->fade = elapsed * (1.0F / PAGE_HALF_MOVE_STEPS);
        } else {
            transition->fade = (elapsed - PAGE_HALF_MOVE_STEPS) *
                               (1.0F / PAGE_HALF_MOVE_STEPS);
        }
        transition->progress = elapsed * (1.0F / (2 * PAGE_HALF_MOVE_STEPS));
        LEVEL_CLAMP_IN_PLACE(transition->progress);
        if (transition->wait-- == 0) {
            list_pictures_take(request->ids, request->count, request->index);
        }
        if (transition->busy_steps) {
            transition->busy_steps--;
            result = 1;
        } else {
            result = 0;
        }
        break;
    default:
        if (page_record_pending) {
            list_page_choice_settled = list_page_choice;
            page_record_pending = 0;
            list_page_request = *request;
        }
        break;
    }
    if (transition->kind) {
        if (transition->remaining) {
            transition->remaining--;
        } else if (transition->kind == TRANSITION_LEAVE ||
                   transition->kind == TRANSITION_MAP_OPEN ||
                   transition->kind == PAGE_LEAVE_MAP_OPEN) {
            // fade_other stays 0, and keeps the page out of sight
            transition->kind = 0;
            transition->steps = 0;
            return 0;
        } else {
            transition_stop(transition);
            return 0;
        }
    }
    return result;
}

int equip_page_step_draw(PageRequest *request)
{
    int result = list_page_step(&equip_page_transition, request);
    int techniques_open = 0;
    equip_techniques_open = 0;
    if (request->choice == INVENTORY_CHOICE_SLOT_0) {
        for (unsigned int i = request->first;
             i < request->first + request->items; i++) {
            if (request->kinds[i] == ROW_KIND_TECHNIQUES_OPEN) {
                techniques_open = 1;
                item_detail_shown = 0;
                tabs_sides_lit = 0;
                // @hack redundant: text_key_taken cleared in the loop, where
                // the arm below clears it too
                text_key_taken = 0;
                equip_techniques_open = 1;
            }
        }
    }
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    list_page_tabs_draw(&equip_page_transition, request);
    // the list asks for its key again once the techniques close
    if (!techniques_open) {
        list_rows_draw(&equip_page_transition, request);
        if (!text_key_taken) {
            item_list_key_take(request->ids[request->index]);
            text_key_taken = 1;
        }
    } else {
        text_key_taken = 0;
    }
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}

int usable_page_step_draw(PageRequest *request)
{
    int result = list_page_step(&usable_page_transition, request);
    if (collection_raise_active) {
        result |= 1;
    }
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    list_page_tabs_draw(&usable_page_transition, request);
    list_rows_draw(&usable_page_transition, request);
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}

int ninpo_page_step_draw(PageRequest *request)
{
    int result = list_page_step(&ninpo_page_transition, request);
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    list_page_tabs_draw(&ninpo_page_transition, request);
    list_rows_draw(&ninpo_page_transition, request);
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}

int cards_page_step_draw(PageRequest *request)
{
    int result = list_page_step(&cards_page_transition, request);
    int focused = 0;
    if (request->choice == INVENTORY_CHOICE_DESCRIBED ||
        request->choice == INVENTORY_CHOICE_TECHNIQUES) {
        for (unsigned int i = request->first;
             i < request->first + request->items; i++) {
            if (request->kinds[i] == ROW_KIND_FOCUSED) {
                focused = 1;
                item_detail_shown = 0;
                tabs_sides_lit = 0;
            }
        }
    }
    if (!menu_page_focused) {
        draw_list_color_scale = PAGE_UNFOCUSED_SCALE;
    }
    list_page_tabs_draw(&cards_page_transition, request);
    if (!focused) {
        list_rows_draw(&cards_page_transition, request);
    }
    if (!menu_page_focused) {
        draw_list_color_scale = 1.0F;
    }
    return result;
}
