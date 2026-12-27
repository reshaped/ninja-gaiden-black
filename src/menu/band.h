// the bar at the bottom of the inventory and shop pages shows a message and a
// prompt for the list under the cursor
#ifndef MENU_BAND_H
#define MENU_BAND_H

// which of the request's levels is current
#define PROMPT_FIRST_LEVEL 1
#define PROMPT_SECOND_LEVEL 2

// PromptRequest.mark takes these in place of a row's INVENTORY_MARK_
#define PROMPT_MARK_TECHNIQUES 4 // the row's techniques are shown
#define PROMPT_MARK_CARDS 5 // MENU_REQUEST_INVENTORY_CARDS runs

// pages fill this in each step. the options and save screens have their own
// bars and use only message and transition_kind
struct PromptRequest {
    short message; // text ID, or 0 for no message
    unsigned short transition_kind; // transition to start, or 0
    unsigned short level; // a PROMPT_ level
    // INVENTORY_CHOICE_ or SHOP_LIST_. the bar stays in place for shop lists
    unsigned short list;
    // INVENTORY_MARK_ or PROMPT_MARK_. shop lists ignore this
    unsigned short mark;
    // @hack type: 14 bytes of padding split into words in place of
    // char pad_a[14]
    unsigned short pad_a;
    int pad_c[3];
};

// advance the transition and draw the bar
//
// request a row or list prompt every step it should appear. this clears
// tabs_sides_lit. request other messages once to show them for
// MESSAGE_BAR_SHOW_STEPS. such a request is dropped while a row or list prompt
// shows or fades out. a level-up with ITEM_GRW_WEP can replace request->message
// with its own text ID
//
// return 1 during a transition, even if the bar stays still. also return 1
// while a prompt fades in or a timed message runs
//
// PAGE_PICK and PAGE_LEVEL_UP_OPEN flash the screen and call
// menu_status_counts_copy
int menu_band_step_draw(PromptRequest *request);

#endif
