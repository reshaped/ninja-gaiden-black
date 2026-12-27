// choose a board and page through its Xbox Live rankings. opening a board posts
// a new local best if it beats the previous online score or the player is
// unranked. see RANKING_BOARDS in save/system_save.h
#ifndef ONLINE_RANKINGS_H
#define ONLINE_RANKINGS_H
#include <winnt.h>

#define RANKING_PAGE_ROWS 10
// the most rows of a leaderboard that are shown. a player ranked past them
// counts as unranked
#define RANKING_ROWS_MOST 99999

// the values of rankings_screen
#define RANKINGS_CHOOSING 0
#define RANKINGS_PAGING 1

// rankings_purpose and rankings_purpose_pending identify the reason for each
// request. RANKINGS_FOR_OWN_ROW reads the player's entry before
// RANKINGS_FOR_COUNT
#define RANKINGS_FOR_OWN_ROW 1
// to read the first row, which brings the leaderboard's count of rows.
// RANKINGS_FOR_PAGE comes next
#define RANKINGS_FOR_COUNT 2
#define RANKINGS_FOR_PAGE 6 // to read a page of rows
// read the player's row. post the local best if higher or the player is
// unranked. otherwise continue with RANKINGS_FOR_COUNT
#define RANKINGS_FOR_POST 7

// the values of rankings_status, which is 0 until a request is made. a page of
// rows shows only at RANKINGS_STATUS_READ
#define RANKINGS_STATUS_ASKED 1
#define RANKINGS_STATUS_RUNNING 2
#define RANKINGS_STATUS_READ 3
#define RANKINGS_STATUS_NO_ROW 4 // the player has no row
#define RANKINGS_STATUS_FAILED 5
#define RANKINGS_STATUS_POST_ASKED 7
#define RANKINGS_STATUS_POSTING 8
#define RANKINGS_STATUS_POSTED 9
// unexpected request mode. both read paths set STATS_REQUEST_ROWS
#define RANKINGS_STATUS_NOT_ROWS 11

// a row of a leaderboard
struct RankingEntry {
    int score;
    int emblem; // below EMBLEMS, or EMBLEMS for none
    // the gamertag. it lasts until the next request or rankings_request_free
    const WCHAR *name;
    int pad_c;
    __int64 rating; // Xbox Live ranks the rows by it
    int rank; // from 1
    int pad_1c;
    int user[2]; // the user's id, its low half first. nothing reads it
};

extern signed char rankings_leaderboard; // rankings_chosen + 1
// rankings_leaderboard and rankings_cursor as the last step left them. the
// caller of rankings_step copies them here after each step
extern signed char rankings_leaderboard_before;
extern signed char rankings_cursor_before;
extern signed char rankings_chosen; // the board chosen
extern signed char rankings_cursor; // the board the cursor is on
// 1 for rankings_open to open a board at once. nothing sets it to 1
extern char rankings_reopen;
extern signed char rankings_purpose; // the last request's RANKINGS_FOR_
// the RANKINGS_FOR_ of a request yet to be made, or 0
extern signed char rankings_purpose_pending;
// 1 once rankings_own_rank is read, if it is within RANKING_ROWS_MOST
extern unsigned char rankings_own_ranked;
extern int rankings_status; // a RANKINGS_STATUS_, or 0
// how many rows the leaderboard has, RANKING_ROWS_MOST at most
extern unsigned int rankings_total;
extern int rankings_returned; // how many rows the page last read has
extern int rankings_own_rank;
extern signed char rankings_screen; // RANKINGS_CHOOSING or RANKINGS_PAGING
// read as the count of boards to choose from, but always 0. nothing sets it
extern unsigned char rankings_choice_rows;

// open the choice of a board, at board 0. while rankings_reopen is 1, it opens
// the board at rankings_cursor instead, and clears rankings_reopen
void rankings_open(void);
// free the rows last read, as rankings_open does too. no read may be running at
// either call, as online_step would fill the freed arrays
void rankings_request_free(void);
// take a step of the rankings, with the pad of player_pads[0]. call it while a
// user is logged on, after online_step. it returns 0 when the player leaves the
// choice of a board, and otherwise 1. once a score is posted, it writes the
// system save. after a failed post it answers only BACK and B, though the
// notice offers A to try again
int rankings_step(void);
// fill entry from row index of the page last read, and return 1. call it only
// at RANKINGS_STATUS_READ, as a new request frees the rows, and with an index
// below rankings_returned. it checks neither. it returns 0 for an index of
// rankings_total or more
int rankings_row_get(RankingEntry *entry, unsigned int index);
// board 0 requires a play on difficulty 0. boards 1 through 4 open with the
// corresponding difficulty unlock. RANKING_BOARD_MISSIONS requires
// UNLOCK_MISSIONS
int rankings_board_is_open(int board);

#endif
