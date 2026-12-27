// the code menu, MENU_REQUEST_LAUNCH. the player picks one of three games,
// may enter a code for it, and launches it
#ifndef MENU_CODE_MENU_H
#define MENU_CODE_MENU_H

#include "menu/launch.h"

struct MenuLevel;
struct PageRequest;

#define CODE_MENU_GAMES 3
#define CODE_BUTTONS 6 // the length of a code

// confirm advances one menu state. back returns to the previous state or exits
// from CODE_MENU_PICKING
#define CODE_MENU_TITLE 0 // never reached
#define CODE_MENU_PICKING 1 // pick a game
#define CODE_MENU_ASKING 2 // play it, or enter a code first
#define CODE_MENU_ENTERING 3 // enter the code
extern unsigned char code_menu_mode;

// menu_request_value as the menu opened. a launch passes on a save's slot
// only when it is 0
extern unsigned short code_menu_request_value;
// the code_menu_request_value that lets a back go from CODE_MENU_ASKING to
// CODE_MENU_PICKING. with any other, that back leaves the request too
#define CODE_REQUEST_PICK_AGAIN 0xffff

// the answers of CODE_MENU_ASKING, by row
#define CODE_ANSWER_PLAY 0
#define CODE_ANSWER_ENTER 1
#define CODE_ANSWERS 2

// take a step of the menu and draw it. it returns the game to launch, 0 to 2,
// with game_handover filled. for a back that leaves the request it returns the
// page's next_mode. otherwise it returns MENU_NEXT_MODE_NONE
int code_page_handler(MenuLevel *level);

// the pages, as PageRequest.choice names them, one for each step
#define CODE_CHOICE_TITLE 0x12
#define CODE_CHOICE_PICKING 0x13
#define CODE_CHOICE_ASKING 0x14
#define CODE_CHOICE_ENTERING 0x15

// draw the page of request->choice. it always returns 0
int code_menu_draw(const PageRequest *request);
// draw CODE_CHOICE_ENTERING: the player's pad, and under it the first
// request->index letters of request->ids
void code_menu_entry_draw(const PageRequest *request);

// a page's draw orders. a frame is at CODE_IMAGE_ORDER - 1, under its image
#define CODE_PANEL_ORDER 0x1b8
#define CODE_IMAGE_ORDER 0x1cc
#define CODE_FRAME_IMAGE 0x367
#define CODE_PROMPT_IMAGE 0x369

// code_page_handler fills the launch data for the next title. menu_launch_title
// supplies the path
extern GameHandover game_handover;
// the player's pick, which a launch copies into game_handover. every field is
// CODE_VALUE_NONE as the menu opens
struct CodeMenuValues {
    int game; // the game launched
    int code; // the value of the code entered, or CODE_VALUE_NONE
    int unk_8; // 2 at a launch
    int unk_c[2]; // nothing else writes or reads these
};
extern CodeMenuValues code_menu_values;
#define CODE_VALUE_NONE -1

// by game: 1 where it can be picked
extern unsigned char code_menu_games_offered[CODE_MENU_GAMES];
// the same for the draws, as a CODE_GAME_
extern unsigned char code_menu_marks[CODE_MENU_GAMES];
#define CODE_GAME_NOT_OFFERED 1
#define CODE_GAME_OFFERED 2

extern unsigned short code_menu_choice; // the game last under the cursor

// the letters entered, as indices of code_letters
extern unsigned short code_entered[CODE_BUTTONS];
// a place not entered yet. it is also the left trigger's letter
#define CODE_LETTER_FILL 6

extern int code_menu_drawn; // nothing reads it

#endif
