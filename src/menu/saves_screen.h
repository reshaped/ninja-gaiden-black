// the saves screen: a backdrop, a window that shows one summary, and a message
// bar. MENU_REQUEST_LOAD and MENU_REQUEST_SAVE draw it for their lists. the
// front end's screens (menu/save_menu.cpp) share its images and texts
#ifndef MENU_SAVES_SCREEN_H
#define MENU_SAVES_SCREEN_H

#ifdef NGB_ARM64
#include <windef.h>
#endif
#include "game/boot.h"
#include "menu/band.h"
#include "menu/message_bar.h"
#include "menu/transition.h"

struct MenuLevel;
struct SavedGame;

// the handlers of the lists' pages. each draws the saves screen, and asks
// before it reads or writes a slot. it returns the choice that ends the
// request, or MENU_NEXT_MODE_NONE to go on
int load_list_handler(MenuLevel *level);
int save_list_handler(MenuLevel *level);

// what a load fills and a save writes. set both before either screen opens
extern SavedGame *save_entry;
extern int save_entry_size; // in bytes
// opening a list or the front-end save screen clears this. saving at the front
// end sets it to 1. saving from the list sets the bit for that slot
extern int saves_made;

// PageRequest.choice for the screen's draws
#define SAVES_CHOICE_SAVE 0x10
#define SAVES_CHOICE_LOAD 0x11

// each save banner image is immediately followed by its load counterpart
#define SAVE_BANNER_IMAGE 0x2b5
#define LOAD_BANNER_IMAGE 0x2b6
#define SAVE_BANNER_BACK_IMAGE 0x2b7
#define SAVE_BANNER_BESIDE_IMAGE 0x2b9
#define LOAD_BANNER_BESIDE_IMAGE 0x2ba
#define SAVE_BANNER_EDGE_IMAGE 0x2bb
#define SAVE_BANNER_INNER_EDGE_IMAGE 0x2bd

// the message bar's images
#define SAVES_BAR_IMAGE 0x2db
#define SAVES_BAR_SECOND_IMAGE 0x2dd

// the message bar's layout, in pixels: a band along the foot of the screen,
// with a tab at its left. SAVES_BAR_HEIGHT and SAVES_BAR_TAB_LINE_RISE count up
// from the foot, and each _Y down from the top
#define SAVES_BAR_HEIGHT 64
#define SAVES_BAR_RULE_X 164 // of the rule along the band's top
#define SAVES_BAR_RULE_WIDTH 557
#define SAVES_BAR_RULE_HEIGHT 2
#define SAVES_BAR_TAB_WIDTH 150
#define SAVES_BAR_TAB_HEIGHT 22
#define SAVES_BAR_TAB_LINE_RISE 87 // of the black line over the tab
#define SAVES_BAR_TAB_RULE_Y 393
#define SAVES_BAR_SECOND_IMAGE_X 57
#define SAVES_BAR_SECOND_IMAGE_Y 401
// the prompt, by its bottom right corner
#define SAVES_BAR_PROMPT_X 663
#define SAVES_BAR_PROMPT_Y 415
// the message, by its top left corner
#define SAVES_BAR_MESSAGE_X 90
#define SAVES_BAR_MESSAGE_Y 420

// clear the message, start the screen's steps over, and have its texts drawn in
// menu_font. for LANGUAGE_JAPANESE, take CHAPTER_SCREEN_KEY
// (ui/bank_slots.h)
void saves_screen_reset(void);

// each _step_draw that takes a request starts the move it asks for, if any, and
// takes a step of the move under way

// draw the backdrop before the window and message bar. it sets saves_text_shown
// and save_row_y_offset for both. return 1 during entry or exit.
//
// entry hides the HUD and closes the text boxes used in play. exit restores the
// HUD and frees the item slots on the last step
int saves_screen_step_draw(PageRequest *request);
// draw the summary at window->index and return 0. used slots require kind <=
// SAVE_VALUE_KIND_LAST. the window clamps difficulty to 2 in the summary itself
// and displays the name one difficulty too high
int saves_window_step_draw(PageRequest *window);

// the messages, PromptRequest.message
#define SAVES_ASK_LOAD_TEXT_ID 0x24
#define SAVES_ASK_SAVE_NEW_TEXT_ID 0x26 // into an empty slot
#define SAVES_SAVED_NEW_TEXT_ID 0x27
#define SAVES_ASK_SAVE_OVER_TEXT_ID 0x28 // over a saved game
// over a saved game whose story_chapter is 1. only the front end asks it
#define SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID 0x29
#define SAVES_SAVED_OVER_TEXT_ID 0x2a
#define SAVES_SAVE_FAILED_TEXT_ID 0x2b
#define SAVES_EMPTY_TEXT_ID 0x2c // the slot has no game to load
#define SAVES_REFUSED_TEXT_ID 0x2e // the slot's game can't be loaded

// questions and SAVES_EMPTY_TEXT_ID hide the prompt and stay visible while
// requested. SAVES_SAVE_FAILED_TEXT_ID does the same on the front end. other
// messages last MESSAGE_BAR_SHOW_STEPS including fades

// draw the lists' bar. it returns 1 while a message that stays fades in, and
// while any other shows. on the first step of either it returns 0
int saves_message_bar_step_draw(PromptRequest *request);
// draw the front-end bar at alpha. caption supplies the prompt. pass 0 for no
// message.
//
// return 0 with no active message. for a persistent message return 0 on its
// first step and once fully visible, otherwise 1. a previous message fading out
// also returns 1. SAVES_SAVED_ messages return BAR_TOLD just before fading out
// and 0 on the final step
int save_menu_message_bar_step_draw(float alpha, int message,
                                    unsigned int caption);
#define BAR_TOLD 2

#ifdef NGB_ARM64
class WheelCursor;

// the front end's save screen keeps the exact choice between its two presses.
// only the screen owns this, never a saved game or its settings
struct SavePrompt {
    int slot;
    bool create;
    char directory[MAX_PATH];

    int ask(int place);
    int confirm(int place);
};
int save_wheel_refresh(WheelCursor &cursor, int place);
#endif

// the moves a list asks for, beside TRANSITION_ENTER and TRANSITION_LEAVE
#define SAVES_MOVE_CURSOR 4
#define SAVES_MOVE_SAVED 5 // a game has been saved
#define SAVES_MOVE_STATE 6 // any other change of the level's state

// all three functions return 0. only the window moves. its update calls
// save_pictures_take on entry, after a save and when the cursor finishes moving
int saves_list_transition_step(Transition *transition, PageRequest *request);
int saves_window_transition_step(Transition *transition, PageRequest *window);
int saves_message_transition_step(Transition *transition,
                                  PromptRequest *request);

extern MessageBar saves_message; // the lists' or the front end's bar
// the Japanese screen hides messages, rows and names while the
// CHAPTER_SCREEN_KEY bank loads
extern int saves_text_shown;
// added to the y of a summary's row in FONT_FULL_WIDTH (text/font.h)
extern short save_row_y_offset;
// the font of the message and of a summary's first two rows
extern int save_summary_font;
// the summaries' kinds whose value has a text in save_value_texts. its first
// index is the kind less SAVE_VALUE_KIND_FIRST, and its second text_language
#define SAVE_VALUE_KIND_FIRST 0x26
#define SAVE_VALUE_KIND_LAST 0x2e
#define SAVE_VALUE_KINDS (SAVE_VALUE_KIND_LAST - SAVE_VALUE_KIND_FIRST + 1)
extern const char *save_value_texts[SAVE_VALUE_KINDS][LANGUAGES];
// save_pictures_take keeps the previous picture alongside the current one. on
// entry it uses the row before the cursor, wrapping to the last row
extern unsigned short saves_picture_kept;

#endif
