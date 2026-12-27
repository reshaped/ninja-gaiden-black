// the online screen runs logon first, then displays the ranking boards
#ifndef ONLINE_SCREEN_H
#define ONLINE_SCREEN_H

struct RankingEntry;

#define ONLINE_TEXT_GROUP 4 // the screen's texts, in text/texts.h's groups
// board names occupy consecutive text IDs, starting with board 0
#define BOARD_NAME_ID_FIRST 0x29

// the unused caption-only cases have labels but no page content.
// online_bar_caption_draw handles them even though no page selects them
#define ONLINE_PAGE_BLANK 0x1d
#define ONLINE_PAGE_USERS 0x1e
#define ONLINE_PAGE_PASSCODE 0x1f
#define ONLINE_PAGE_USERS_CAPTION_20 0x20
#define ONLINE_PAGE_USERS_CAPTION_21 0x21
#define ONLINE_PAGE_BOARDS 0x22 // the choice of a ranking board
#define ONLINE_PAGE_RANKS 0x23 // a board's rows
#define ONLINE_PAGE_RANKS_CAPTION 0x24

// visible rows per page
#define USERS_PAGE_ROWS 6
#define BOARDS_PAGE_ROWS 7

// show the spinner and darken the page
#define ONLINE_PAGE_BUSY 0x1

// bits of OnlinePage.arrow_overlays, for the users page
#define ONLINE_PAGE_UP_OVERLAY 0x4
#define ONLINE_PAGE_DOWN_OVERLAY 0x8

// the draw orders of a page's pieces
#define ONLINE_PANEL_ORDER 0x1cc
#define ONLINE_TEXT_ORDER 0x1cd
#define ONLINE_BORDER_ORDER 0x1ce
#define ONLINE_PULSE_ORDER 0x1cf

// a page to draw
struct OnlinePage {
    char unk_0[16];
    // selected row, button count on the passcode page or board index on
    // the ranks page
    unsigned int cursor;
    int chosen; // index into online_users for the passcode page
    unsigned int rows;
    unsigned int first; // the first row shown
    char unk_20[8];
    unsigned short kind; // an ONLINE_PAGE_ kind
    char unk_2a[6];
    short flags; // ONLINE_PAGE_BUSY or 0
    unsigned char arrow_overlays; // always 0
    char pad_33;
};

// the bottom bar, or a notice over the screen. a notice uses text_id alone
struct OnlineMessage {
    unsigned short text_id; // a text's id in ONLINE_TEXT_GROUP, or 0
    char unk_2[4];
    // the kind of page whose keys the caption lists
    unsigned short page_kind;
    char unk_8[4];
    short caption_shown; // 1 to draw that caption
    char pad_e[2];
    // copies of the page's cursor and first
    int page_cursor;
    int page_first;
};

// page brightness fades from 1 to 0 as the spinner slides in
extern float online_light;
extern int online_page_steps; // the steps drawn, which time the pulses
extern unsigned char unread_d5290c; // only ever cleared
extern int posted_emblem; // the last score's emblem. nothing reads it
// 1 while the screen runs with no session, because the player has no emblem
extern unsigned char online_screen_offline;

// how the player leaves the online screen
#define ONLINE_EXIT_BACK 1
#define ONLINE_EXIT_OPTIONS 2 // to MODE_OPTIONS, from the offline screen
// zero until the player chooses an ONLINE_EXIT_ action. copy it to
// online_choice (game/mode.h) after the 20-step fade
extern unsigned char online_screen_exit;

#define ONLINE_SCREEN_TASK 2 // the task online_screen_task runs on

// unload gameplay files on entry. end this task when online_choice is set.
// the task never returns on its own
void online_screen_task(void);
// refusing an online save shows a missing-gamertag notice until notice_clear
void online_load_refused_notice_start(void);
// reset the drawing, for language (game/boot.h). it sets text_language and
// menu_font too, and takes key slots (ui/bank_slots.h) for two banks
void online_screen_reset(void);
// call once per step before the bar and notice. this checks whether the
// Japanese text is ready for both. alpha dims only the users page. the
// boards page sets rows to RANKING_BOARDS. returns 0.
//
// toggling ONLINE_PAGE_BUSY starts a ten-step slide. reversing it before
// the end makes the spinner jump
int online_page_draw(OnlinePage *page, float alpha);
// draw bar, once a step. when bar has no text, the last one it had stays for
// up to 60 steps, fainter. nothing uses the result
int online_bar_draw(const OnlineMessage *bar, float alpha);
// draw notice in a box over the darkened screen. it draws nothing while the
// game warns that the player's pad is unplugged. it returns 0
int online_notice_draw(const OnlineMessage *notice);

void online_board_heading_draw(int board); // its name, over its rows
// the pieces of a row of the ranks page, whose top is at y
void rank_row_draw(const RankingEntry *row, int y);
// the player's row, with no rank or score
void rank_row_own_draw(int y);
// the red that pulses over the player's row
void rank_row_highlight_queue(short y);
void rank_row_band_queue(short y);
void rank_row_mark_queue(int y); // its one call never runs

#endif
