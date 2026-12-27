// title choice menu, MENU_REQUEST_CHOICES, and its screen. nothing starts the
// request (menu/request.h), but the title modes still call choice_screen_enter
// and choice_screen_leave
#ifndef MENU_CHOICE_H
#define MENU_CHOICE_H

struct MenuLevel;

// when a choice is offered, by the unlocks of system_save
#define CHOICE_ALWAYS 0
#define CHOICE_VIEWER_UNLOCKED 1 // while viewer_unlocked is set
// any of the three code games is available through the system save
#define CHOICE_CODE_GAME_UNLOCKED 2

#define MENU_CHOICES 6

struct ChoiceOffer {
    unsigned char mode; // the mode the choice leads to
    unsigned char unk_1; // copied to unread_da4768
    unsigned char unk_2; // copied to unread_da4800
    unsigned char kind; // a CHOICE_ kind
};
extern ChoiceOffer menu_choices[MENU_CHOICES];

// the choices on offer, in the order of menu_choices
extern unsigned char choice_offer_modes[MENU_CHOICES];
extern unsigned char unread_da4800[MENU_CHOICES];
extern unsigned char choice_offer_count;

extern unsigned char choice_second_rows[3]; // 0, 1 and 2. nothing reads them
extern unsigned char choice_second_count; // 2 or 3
// set as the first list's first choice is taken, until the second list opens
extern unsigned char choice_second_opening;
// choice_second_opening a step ago
extern unsigned char choice_second_opening_before;

// return the visible index of menu_choices[n]. missing and out-of-range
// choices return 0, the same index as the first visible choice
int choice_offered_index(int n);

// run the request's two lists. it returns the mode chosen, or the page's
// next_mode for a back from the first list, once level->flags is 0. until then
// it returns MENU_NEXT_MODE_NONE.
//
// the first choice opens the second list, which sets saved_game.difficulty.
// the triggers held as it opens set saved_game.player_set_chosen: 1 for both,
// and 2 for the left or 3 for the right where that player set is offered
int choice_page_handler(MenuLevel *level);

#define CHOICE_FADE_IN_STEPS 30

// only the unused request sets CHOICE_FADE_HELD. neither fade starts
#define CHOICE_FADE_REST 0 // out of sight
#define CHOICE_FADE_IN 1 // over CHOICE_FADE_IN_STEPS
#define CHOICE_FADE_HELD 2
#define CHOICE_FADE_OUT 3 // over TRANSITION_STEPS
extern int choice_screen_fade_state;

void choice_screen_fade_state_step(void);

// the moves a ChoiceFadeRequest asks for besides TRANSITION_ENTER.
// choice_screen_fader_step does nothing for CHOICE_MOVE_TURN and
// CHOICE_MOVE_LEAVE
#define CHOICE_MOVE_TAKEN 3 // a row was taken
#define CHOICE_MOVE_TURN 4 // the cursor moved
#define CHOICE_MOVE_SECOND 5 // the second list opens
#define CHOICE_MOVE_LEAVE 6 // the player went back

// which way the cursor moved
#define CHOICE_TURN_UP 4
#define CHOICE_TURN_DOWN 8

// the list a ChoiceFadeRequest shows
#define CHOICE_DRAWN_NONE 0
#define CHOICE_DRAWN_CHOICES 1
#define CHOICE_DRAWN_SECOND 2

// what the page asks of the screen each step. only move and drawn are read
struct ChoiceFadeRequest {
    unsigned char *choices; // the first list's rows
    unsigned char *second_rows;
    unsigned short row;
    unsigned short row_moved_from;
    unsigned short count; // the first list's rows
    unsigned short second_count;
    unsigned short move; // TRANSITION_ENTER, a CHOICE_MOVE_ or 0
    unsigned short rows_shown;
    unsigned short first; // the first row shown
    unsigned short drawn; // a CHOICE_DRAWN_
    unsigned short turn; // a CHOICE_TURN_ or 0
    char pad_1a[2];
};

struct ChoiceScreenFade {
    unsigned int steps; // left of the move
    float level; // 0 to 1. nothing reads it
    unsigned short move; // the move that runs, or 0
    unsigned short unk_a; // only ever 0
};

// advance the requested transition. return 1 until the last step, then 0.
// TRANSITION_ENTER fades in from black with the screen already in place.
// CHOICE_MOVE_TAKEN flashes white
int choice_screen_fader_step(ChoiceScreenFade *fader,
                             ChoiceFadeRequest *request);

// hide the HUD for the title. for LANGUAGE_JAPANESE take the key slots of
// SUBTITLE_KEY and OPTIONS_KEY (ui/bank_slots.h).
// choice_screen_leave shows the HUD and stops screen tint 0
void choice_screen_enter(void);
void choice_screen_leave(void);

// queue the title's images over black, its two marks at alpha. it queues
// nothing while screen_steps is 0
void choice_screen_backdrop_draw(float alpha);
// queue the title's prompt if request shows no list. choice_page_handler
// always shows one, so the prompt never appears
void choice_screen_prompt_draw(ChoiceFadeRequest *request);

extern int choice_backdrop_scroll; // nothing reads it

#endif
