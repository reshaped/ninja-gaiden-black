// bottom bar shared by the inventory and shop

#include <d3d8types.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "item/level.h"
#include "math/vector.h"
#include "menu/band.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/message_bar.h"
#include "menu/pages.h"
#include "menu/shop.h"
#include "menu/status.h"
#include "menu/style.h"
#include "menu/transition.h"
#include "render/color.h"
#include "render/graphics.h"
#include "screen/tint.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "unit/kinds.h"
#include "menu/band/values.inc"

#define BAND_ORDER 0x1d6
#define BAND_TEXT_ORDER 0x1e0

void menu_band_prompt_draw(const Transition *transition,
                           const PromptRequest *request);

// top left corner of the message in the bar
int menu_band_message_x = MESSAGE_X_INITIAL;
short menu_band_message_y = MESSAGE_Y_INITIAL;

int unread_43a04c = BAND_UNREAD_INITIAL;

#define BAND_MOVE_STEPS 15
#define BAND_DROP 150 // pixels to slide the bar offscreen
#define PICK_STEPS 10
#define PICK_FLASH_TINT 1
#define PICK_FLASH_ALPHA 0xa0

// start the requested transition, if any, then advance one step. return 1 while
// the transition is active, 0 when it finishes or the bar is idle. a hidden bar
// keeps its vertical offset
int menu_band_step(Transition *transition, const PromptRequest *request)
{
    int result = 0;
    unsigned short kind = request->transition_kind;
    switch (kind) {
    case TRANSITION_ENTER:
    case TRANSITION_MAP_CLOSE:
    case PAGE_ENTER_MAP_OPEN:
        transition_stop(transition);
        // @hack redundant: reread request->transition_kind instead of using the
        // local kind
        transition->kind = request->transition_kind;
        transition->remaining = BAND_MOVE_STEPS;
        break;
    case TRANSITION_LEAVE:
    case TRANSITION_MAP_OPEN:
    case PAGE_LEAVE_MAP_OPEN:
        transition->kind = kind;
        transition->remaining = BAND_MOVE_STEPS;
        break;
    case PAGE_PICK:
    case PAGE_LEVEL_UP_OPEN:
        transition->kind = PAGE_PICK;
        transition->remaining = PICK_STEPS;
        screen_tint_start(PICK_FLASH_TINT, SCREEN_TINT_WHITE,
                          transition->remaining, PICK_FLASH_ALPHA, 0, 0);
        screen_tint_fade_to(PICK_FLASH_TINT, transition->remaining, 0);
        screen_tints_blend_mode = BLEND_MODE_ADD_ALPHA;
        menu_status_counts_copy();
        break;
    }
    switch (transition->kind) {
    case TRANSITION_ENTER:
    case TRANSITION_MAP_CLOSE: {
        // @hack spelling: expand shop_list_is(list) in both transition cases
        unsigned short list = request->list;
        if (list == SHOP_LIST_BUY || list == SHOP_LIST_UPGRADE ||
            list == SHOP_LIST_REWARDS || list == SHOP_LIST_REMARK ||
            list == SHOP_LIST_NO_PICK) {
            transition->drop = 0;
        } else {
            transition->drop =
                BAND_DROP - (int)((BAND_MOVE_STEPS - transition->remaining) *
                                  ((float)BAND_DROP / BAND_MOVE_STEPS));
        }
        result = 1;
        break;
    }
    case TRANSITION_LEAVE:
    case TRANSITION_MAP_OPEN: {
        unsigned short list = request->list;
        if (list == SHOP_LIST_BUY || list == SHOP_LIST_UPGRADE ||
            list == SHOP_LIST_REWARDS || list == SHOP_LIST_REMARK ||
            list == SHOP_LIST_NO_PICK) {
            transition->drop = 0;
        } else {
            transition->drop = (int)((BAND_MOVE_STEPS - transition->remaining) *
                                     ((float)BAND_DROP / BAND_MOVE_STEPS));
        }
        result = 1;
        break;
    }
    case PAGE_PICK:
        result = 1;
        break;
    case PAGE_ENTER_MAP_OPEN:
    case PAGE_LEAVE_MAP_OPEN:
        transition->drop = BAND_DROP;
        result = 1;
        break;
    }
    if (transition->kind == 0) {
        return result;
    }
    if (transition->remaining != 0) {
        transition->remaining--;
        return result;
    }
    if (transition->kind == TRANSITION_LEAVE ||
        transition->kind == TRANSITION_MAP_OPEN ||
        transition->kind == PAGE_ENTER_MAP_OPEN ||
        transition->kind == PAGE_LEAVE_MAP_OPEN) {
        transition->kind = 0;
    } else {
        transition_stop(transition);
    }
    return 0;
}

#define BAND_SHADE 0x7f000000
#define BAND_RULE 0x7fbfa640 // BAND_GOLD at half alpha
#define BAND_GOLD 0xffbfa640
// the block stands on the band's left end, under the gold rule
#define BAND_HEIGHT 64
#define RULE_LEFT 164
#define RULE_LENGTH 557
#define BLOCK_WIDTH 150
#define BLOCK_HEIGHT 20
#define RULE_HEIGHT 2
#define BLACK_RULE_FOOT 87 // pixels above the bottom of the bar
#define GOLD_RULE_Y 393
#define SHOP_BAND_END_IMAGE 0x29d
#define BAND_END_IMAGE 0x189
#define SHOP_BAND_MARK_IMAGE 0x29e
#define BAND_MARK_IMAGE 0x18a
#define MARK_X 44
#define MARK_Y 401
#define MARK_ALPHA 0.5F
#define MARK_ORDER 0x1d7
// ITEM_GRW_WEP's own texts for a level-up
#define GRW_WEP_LIST_OPEN_TEXT_ID 0x10
#define GRW_WEP_LIST_ASKING_TEXT_ID 0x11
#define UNASKED_HELD_TEXT_ID 0xf // no page asks for it

int menu_band_step_draw(PromptRequest *request)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    Transition *transition = &menu_band_transition;
    int result = menu_band_step(transition, request);
    // @hack redundant: the initial alpha in gold[3] is never used
    float gold[4] = {191.0F, 166.0F, 64.0F, 127.5F};
    // @hack type: use unsigned short for bottom even though an int can
    // hold the sum
    unsigned short bottom =
        transition->drop + present_parameters.BackBufferHeight;
    Panel panel;
    panel_fill_queue(&panel, 0, bottom, present_parameters.BackBufferWidth,
                     BAND_HEIGHT, BAND_SHADE, ANCHOR(ANCHOR_START, ANCHOR_END),
                     BAND_ORDER);
    panel_fill_queue(&panel, RULE_LEFT, bottom - BAND_HEIGHT, RULE_LENGTH,
                     RULE_HEIGHT, BAND_RULE, ANCHOR(ANCHOR_START, ANCHOR_END),
                     BAND_ORDER);
    panel_fill_queue(&panel, 0, bottom - BAND_HEIGHT, BLOCK_WIDTH, BLOCK_HEIGHT,
                     BAND_SHADE, ANCHOR(ANCHOR_START, ANCHOR_END), BAND_ORDER);
    panel_fill_queue(&panel, 0, bottom - BLACK_RULE_FOOT, BLOCK_WIDTH,
                     RULE_HEIGHT, BAND_SHADE, ANCHOR(ANCHOR_START, ANCHOR_END),
                     BAND_ORDER);
    panel_fill_queue(&panel, 0, transition->drop + GOLD_RULE_Y, BLOCK_WIDTH,
                     RULE_HEIGHT, BAND_RULE, ANCHOR(ANCHOR_START, ANCHOR_START),
                     BAND_ORDER);
    Sprite sprite;
    // @hack spelling: expand shop_list_is(request->list) for the end cap and
    // the mark. the shop uses BAND_GOLD, the inventory packs the same color
    // with color_pack(gold)
    if (request->list == SHOP_LIST_BUY || request->list == SHOP_LIST_UPGRADE ||
        request->list == SHOP_LIST_REWARDS ||
        request->list == SHOP_LIST_REMARK ||
        request->list == SHOP_LIST_NO_PICK) {
        transition->drop = 0;
        sprite_init(&sprite, SHOP_BAND_END_IMAGE, BLOCK_WIDTH,
                    transition->drop + GOLD_RULE_Y, BAND_ORDER);
        sprite.color = BAND_GOLD;
        sprite_queue(&sprite);
    } else {
        gold[3] = 255.0F;
        sprite_init(&sprite, BAND_END_IMAGE, BLOCK_WIDTH,
                    transition->drop + GOLD_RULE_Y, BAND_ORDER);
        sprite.color = color_pack(gold);
        sprite_queue(&sprite);
    }
    if (request->message == INVENTORY_LIST_OPEN_TEXT_ID &&
        level_up_spent_item == ITEM_GRW_WEP) {
        request->message = GRW_WEP_LIST_OPEN_TEXT_ID;
    } else if (request->message == INVENTORY_LIST_ASKING_TEXT_ID &&
               level_up_spent_item == ITEM_GRW_WEP) {
        request->message = GRW_WEP_LIST_ASKING_TEXT_ID;
    }
    if (!(request->message == INVENTORY_ASKING_TEXT_ID ||
          request->message == INVENTORY_USABLE_ASKING_TEXT_ID ||
          request->message == SHOP_BUY_ASKING_TEXT_ID ||
          request->message == INVENTORY_NINPO_LIST_OPEN_TEXT_ID ||
          request->message == SHOP_UPGRADE_ASKING_TEXT_ID)) {
#ifdef NGB_ARM64
        shape.about(ngb::KeptShape::right);
#endif
        menu_band_prompt_draw(transition, request);
#ifdef NGB_ARM64
        shape.about(ngb::KeptShape::left);
#endif
    }
    if (request->list == SHOP_LIST_BUY || request->list == SHOP_LIST_UPGRADE ||
        request->list == SHOP_LIST_REWARDS ||
        request->list == SHOP_LIST_REMARK ||
        request->list == SHOP_LIST_NO_PICK) {
        sprite_init(&sprite, SHOP_BAND_MARK_IMAGE, MARK_X,
                    transition->drop + MARK_Y, MARK_ORDER);
    } else {
        sprite_init(&sprite, BAND_MARK_IMAGE, MARK_X, transition->drop + MARK_Y,
                    MARK_ORDER);
    }
    sprite.alpha = MARK_ALPHA;
    sprite_queue(&sprite);
    if (!request->message && !menu_band_message.id) {
        return result;
    }
    // @hack type: cast request->message from short to unsigned short for the
    // switch and when the default case picks up a new message
    switch ((unsigned short)request->message) {
    case INVENTORY_ASKING_TEXT_ID:
    case INVENTORY_USABLE_ASKING_TEXT_ID:
    case INVENTORY_NINPO_LIST_OPEN_TEXT_ID:
    case INVENTORY_LIST_OPEN_TEXT_ID:
    case INVENTORY_LIST_ASKING_TEXT_ID:
    case UNASKED_HELD_TEXT_ID:
    case GRW_WEP_LIST_OPEN_TEXT_ID:
    case GRW_WEP_LIST_ASKING_TEXT_ID:
    case SHOP_BUY_ASKING_TEXT_ID:
    case SHOP_UPGRADE_ASKING_TEXT_ID:
        if (message_bar_show(&menu_band_message, request->message)) {
            result = 1;
        }
        tabs_sides_lit = 0;
        break;
    default:
        if (menu_band_message.id != INVENTORY_ASKING_TEXT_ID &&
            menu_band_message.id != INVENTORY_USABLE_ASKING_TEXT_ID &&
            menu_band_message.id != SHOP_BUY_ASKING_TEXT_ID &&
            menu_band_message.id != INVENTORY_NINPO_LIST_OPEN_TEXT_ID &&
            menu_band_message.id != INVENTORY_LIST_OPEN_TEXT_ID &&
            menu_band_message.id != INVENTORY_LIST_ASKING_TEXT_ID &&
            menu_band_message.id != UNASKED_HELD_TEXT_ID &&
            menu_band_message.id != GRW_WEP_LIST_OPEN_TEXT_ID &&
            menu_band_message.id != GRW_WEP_LIST_ASKING_TEXT_ID &&
            menu_band_message.id != SHOP_UPGRADE_ASKING_TEXT_ID) {
            if (menu_band_message.steps) {
                --menu_band_message.steps;
                if (menu_band_message.steps < MESSAGE_BAR_FADE_STEPS) {
                    menu_band_message.fade = menu_band_message.steps *
                                             (1.0F / MESSAGE_BAR_FADE_STEPS);
                } else if (menu_band_message.steps >=
                           MESSAGE_BAR_SHOW_STEPS - MESSAGE_BAR_FADE_STEPS) {
                    // @hack type: narrow the unsigned step count to short
                    // before scaling it
                    menu_band_message.fade = (short)(MESSAGE_BAR_SHOW_STEPS -
                                                     menu_band_message.steps) *
                                             (1.0F / MESSAGE_BAR_FADE_STEPS);
                }
                result = 1;
            } else if (menu_band_message.id) {
                menu_band_message.steps = 0;
                menu_band_message.id = 0;
            }
            if ((unsigned short)request->message &&
                menu_band_message.id != (unsigned short)request->message) {
                menu_band_message.id = (unsigned short)request->message;
                menu_band_message.steps = MESSAGE_BAR_SHOW_STEPS;
                menu_band_message.fade = 0.0F;
            }
        } else if (menu_band_message.steps) {
            // @bug logic: releasing a message during fade-in starts the
            // fade-out with the remaining fade-in steps. an early release makes
            // the message flash brighter
            --menu_band_message.steps;
            menu_band_message.fade =
                menu_band_message.steps * (1.0F / MESSAGE_BAR_FADE_STEPS);
            if (!menu_band_message.steps) {
                menu_band_message.id = 0;
            }
        } else {
            menu_band_message.steps = MESSAGE_BAR_FADE_STEPS;
        }
        break;
    }
    Label label;
    // @hack type: narrow both int sums to short before passing them to
    // label_init
    label_init(&label, text_for(menu_band_message.id, text_language),
               (short)(transition->offset + menu_band_message_x),
               (short)(transition->drop + menu_band_message_y), BAND_TEXT_ORDER,
               menu_font);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.alpha = menu_band_message.fade;
    Vector box;
    label_measure(&box, &label);
    if (box.z > MESSAGE_BAR_WIDTH_MOST) {
        label.scale_x = MESSAGE_BAR_WIDTH_MOST / box.z;
    }
    label_draw(&label);
    return result;
}

#define SLOT_7_READY_PROMPT_TEXT_ID 0x3a // slot 7, ready
#define TABS_PROMPT_TEXT_ID 0x3b // tabs above a nonempty list
#define SLOT_0_READY_PROMPT_TEXT_ID 0x3c // slot 0, ready
#define SLOT_0_PROMPT_TEXT_ID 0x3d // slot 0, except ready and techniques
// tab 3's titles under MENU_REQUEST_INVENTORY_CARDS
#define TITLE_CARD_PROMPT_TEXT_ID 0x3e
#define REWARDS_PROMPT_TEXT_ID 0x43 // shop rewards page
#define REMARK_PROMPT_TEXT_ID 0x45 // shop remark
// the prompt's bottom right corner in the band
#define PROMPT_X 663
#define PROMPT_Y 415
#define PROMPT_SCALE 0.75F
#define PROMPT_ALPHA 0.9F

void menu_band_prompt_draw(const Transition *transition,
                           const PromptRequest *request)
{
    short x;
    short y;
    const char *text;
    unsigned short list = request->list;
    if (request->level == PROMPT_FIRST_LEVEL) {
        x = transition->offset + PROMPT_X;
        y = transition->drop + PROMPT_Y;
        // @hack spelling: expand shop_list_is(list) at both prompt levels
        if (list == SHOP_LIST_BUY || list == SHOP_LIST_UPGRADE ||
            list == SHOP_LIST_REWARDS || list == SHOP_LIST_REMARK ||
            list == SHOP_LIST_NO_PICK) {
            switch (list) {
            case SHOP_LIST_REWARDS:
                text = text_for(REWARDS_PROMPT_TEXT_ID, text_language);
                break;
            case SHOP_LIST_REMARK:
                text = text_for(REMARK_PROMPT_TEXT_ID, text_language);
                break;
            case SHOP_LIST_NO_PICK:
                text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                break;
            default:
                text = text_for(TABS_PROMPT_TEXT_ID, text_language);
                break;
            }
        } else if (list_page_choice == INVENTORY_CHOICE_LEAVING_TAB) {
            // @bug logic: the leaving-tab and description choices belong
            // to request->list. no page selects the no-pick or alternate
            // map choice either. closing the map leaves list_page_choice
            // unset, so any of these tests can pass by accident
            text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
        } else if (list_has_rows) {
            text = text_for(TABS_PROMPT_TEXT_ID, text_language);
        } else {
            text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
        }
    } else {
        x = transition->offset + PROMPT_X;
        y = transition->drop + PROMPT_Y;
        if (list == SHOP_LIST_BUY || list == SHOP_LIST_UPGRADE ||
            list == SHOP_LIST_REWARDS || list == SHOP_LIST_REMARK ||
            list == SHOP_LIST_NO_PICK) {
            if (list == SHOP_LIST_REMARK) {
                text = text_for(REMARK_PROMPT_TEXT_ID, text_language);
            } else if (list == SHOP_LIST_REWARDS) {
                text = text_for(REWARDS_PROMPT_TEXT_ID, text_language);
            } else {
                text = text_for(PICK_PROMPT_TEXT_ID, text_language);
            }
        } else {
            if ((list_page_choice == INVENTORY_CHOICE_USABLE &&
                 item_level_up_mode == ITEM_LEVEL_UP_NONE) ||
                list_page_choice == INVENTORY_CHOICE_TECHNIQUES ||
                list_page_choice == INVENTORY_CHOICE_DESCRIBED ||
                list_page_choice == INVENTORY_CHOICE_MAPS ||
                list_page_choice == INVENTORY_CHOICE_MAP_ALT ||
                list_page_choice == INVENTORY_CHOICE_MAP) {
                if (row_marked_not_used) {
                    text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                } else {
                    if (item_detail_shown) {
                        unsigned short id = item_shown;
                        if (id == ITEM_HR_O2BMB || id == ITEM_HR_OWL ||
                            id == ITEM_NR_1 || id == ITEM_NR_2 ||
                            id == ITEM_NR_3 || id == ITEM_NR_AC ||
                            id == ITEM_RE_MAX) {
                            text =
                                text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                        } else {
                            text = text_for(PICK_PROMPT_TEXT_ID, text_language);
                        }
                    } else {
                        text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                    }
                }
            } else if (item_level_up_mode != ITEM_LEVEL_UP_NONE) {
                unsigned short id = item_shown;
                unsigned char level = item_level(id);
                int top = item_chain_top_level(id);
                int rises = 1;
                // @hack redundant: both arms test level and top even though
                // the first already cleared rises
                if (!item_has_levels(id)) {
                    rises = 0;
                    if (level == ITEM_LEVEL_NONE || top < 0) {
                        rises = 0;
                    }
                } else {
                    if (level == ITEM_LEVEL_NONE || top < 0) {
                        rises = 0;
                    }
                }
                if (level != top && rises) {
                    text = text_for(PICK_PROMPT_TEXT_ID, text_language);
                } else {
                    text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                }
            } else if (list_page_choice == INVENTORY_CHOICE_DESCRIPTION ||
                       list_page_choice == INVENTORY_CHOICE_NO_PICK ||
                       list_page_choice == INVENTORY_CHOICE_CHAPTER ||
                       list_page_choice == INVENTORY_CHOICE_LEAVING_TAB) {
                text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
            } else if (list_page_choice == INVENTORY_CHOICE_TITLE) {
                if (request->mark == PROMPT_MARK_CARDS) {
                    text = text_for(TITLE_CARD_PROMPT_TEXT_ID, text_language);
                } else {
                    text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                }
            } else if (list_page_choice == INVENTORY_CHOICE_SLOT_7) {
                if (request->mark == INVENTORY_MARK_READY) {
                    text = text_for(SLOT_7_READY_PROMPT_TEXT_ID, text_language);
                } else if (request->mark == INVENTORY_MARK_LISTED) {
                    text = text_for(PICK_PROMPT_TEXT_ID, text_language);
                } else {
                    text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                }
            } else if (list_page_choice == INVENTORY_CHOICE_SLOT_0) {
                if (request->mark == INVENTORY_MARK_READY) {
                    text = text_for(SLOT_0_READY_PROMPT_TEXT_ID, text_language);
                } else if (request->mark == PROMPT_MARK_TECHNIQUES) {
                    text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                } else {
                    text = text_for(SLOT_0_PROMPT_TEXT_ID, text_language);
                }
            } else {
                if (request->mark == INVENTORY_MARK_LISTED) {
                    text = text_for(PICK_PROMPT_TEXT_ID, text_language);
                } else {
                    text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
                }
            }
        }
    }
    if (!text) {
        return;
    }
    Label label;
    label_init(&label, text, x, y, BAND_TEXT_ORDER, FONT_OTHER);
    label.scale_y = PROMPT_SCALE;
    label.scale_x = PROMPT_SCALE;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.alpha = PROMPT_ALPHA;
    label_draw(&label);
}
