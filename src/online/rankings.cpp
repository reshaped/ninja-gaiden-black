// the rankings' steps: the choice of a board, the requests that read its
// leaderboard, and the post of its score

#include <xonline.h>
#include "input/pad.h"
#include "menu/level.h"
#include "online/live.h"
#include "online/rankings.h"
#include "online/screen.h"
#include "online/stats_request.h"
#include "save/system_save.h"
#include "sound/play.h"
#include "xonline/stats.h"

#define BOARD_LEADERBOARD_FIRST 1 // board 0's leaderboard
#define OWN_ROW_ABOVE 4 // the rows above the player's on its page
// start the unranked player's page this many rows before the final leaderboard
// entry. reserve the tenth row for the player
#define LAST_PAGE_BEFORE_END 8
#define PAGE_SOUND 4 // of a page asked for, and of a page read
#define PAGE_REFUSED_SOUND 3 // of a page past either end

// a row as statistics set 0 gives it
struct RowStats {
    XONLINE_STAT score;
    XONLINE_STAT emblem;
    XONLINE_STAT name; // the gamertag
    XONLINE_STAT rating;
    XONLINE_STAT rank;
};
#define POSTED_STATS (STAT_SET_0_STATS - 1) // omit the rank

// the globals from rankings_leaderboard on, as one record. rankings_own_rating
// and rankings_own_rank lie in own
struct Rankings {
    signed char leaderboard;
    signed char leaderboard_before;
    signed char chosen;
    signed char chosen_before;
    signed char purpose;
    signed char purpose_pending;
    char unk_6;
    unsigned char own_ranked;
    int status;
    unsigned int total;
    int returned;
    RowStats *rows;
    XoStatsRow *users;
    int page_first;
    RankingEntry own;
};

int rankings_score_send(unsigned int score, int emblem);
int rankings_board_choose(void);
void rankings_paging_step(void);
int rankings_page_input(void);
void rankings_failure_step(void);
void rankings_result_step(void);
void rankings_posted_step(void);

static inline void ranking_entry_fill(RankingEntry *entry, const RowStats *row,
                                      const XoStatsRow *user)
{
    entry->score = row->score.lValue;
    entry->emblem = row->emblem.lValue;
    entry->name = row->name.pwszData;
    entry->rating = row->rating.llValue;
    entry->rank = row->rank.lValue;
    entry->user[0] = user->user_id[0];
    entry->user[1] = user->user_id[1];
}

// copy text and its 0
static inline void text_widen(WCHAR *to, const char *text)
{
    while ((*to++ = *text++) != 0)
        ;
}

static inline int rankings_board_0_is_open(void)
{
    int open = 0;
    if (system_save.difficulty_0_played) {
        open = 1;
    }
    return open;
}

signed char rankings_leaderboard;

signed char rankings_chosen;

signed char rankings_purpose;

signed char rankings_purpose_pending;

unsigned char rankings_own_ranked;

int rankings_status;

unsigned int rankings_total;

int rankings_returned;

// the rows last read and their users, in stats_request's arrays
RowStats *rankings_rows;
XoStatsRow *rankings_users;

int rankings_page_first; // the first row of the page last asked for, from 1

__int64 rankings_own_rating; // -1 while the player is unranked

int rankings_own_rank;

signed char rankings_screen;

signed char rankings_board_count;

signed char rankings_cursor_held; // nothing reads it

// what a post sends. nothing sets the rank
XONLINE_STAT score_stats[STAT_SET_0_STATS];

// the gamertag in score_stats
WCHAR score_name[XONLINE_GAMERTAG_SIZE];

StatsRequest stats_request;

unsigned char rankings_choice_rows;

void rankings_open(void)
{
    stats_request_free(&stats_request);
    rankings_screen = RANKINGS_CHOOSING;
    rankings_leaderboard = rankings_chosen + BOARD_LEADERBOARD_FIRST;
    rankings_purpose_pending = 0;
    rankings_own_ranked = 0;
    rankings_status = 0;
    rankings_board_count = RANKING_BOARDS;
    if (rankings_reopen) {
        rankings_screen = RANKINGS_PAGING;
        if (rankings_choice_rows <= rankings_cursor) {
            rankings_cursor_held = rankings_choice_rows - 1;
        } else {
            rankings_cursor_held = rankings_cursor;
        }
        rankings_chosen = rankings_cursor;
        rankings_leaderboard = rankings_cursor + BOARD_LEADERBOARD_FIRST;
        rankings_purpose = RANKINGS_FOR_OWN_ROW;
        rankings_purpose_pending = RANKINGS_FOR_OWN_ROW;
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        rankings_reopen = 0;
    } else {
        rankings_cursor = 0;
        rankings_cursor_held = 0;
        rankings_chosen = 0;
    }
    rankings_cursor_before = rankings_cursor;
}

// post score with the player's emblem
void rankings_score_submit(unsigned int score)
{
    unsigned int emblem = system_save.emblem;
    if (emblem >= EMBLEMS) {
        emblem = EMBLEMS;
    }
    posted_emblem = emblem;
    rankings_score_send(score, emblem);
    rankings_status = RANKINGS_STATUS_POST_ASKED;
}

void rankings_request_free(void)
{
    stats_request_free(&stats_request);
}

// read count rows from row number start on. count is clamped to a page, and the
// rows to RANKING_ROWS_MOST
void rankings_request_page(int start, int count)
{
    if (start < 1) {
        start = 1;
    } else if (start > RANKING_ROWS_MOST) {
        start = RANKING_ROWS_MOST;
    }
    if (count < 1) {
        count = 1;
    } else if (count > RANKING_PAGE_ROWS) {
        count = RANKING_PAGE_ROWS;
    }
    if (start + count - 1 > RANKING_ROWS_MOST) {
        count = RANKING_ROWS_MOST + 1 - start;
    }
    stats_request.leaderboard = rankings_leaderboard;
    stats_request.count = count;
    stats_request.mode = STATS_REQUEST_ROWS;
    stats_request_allocate(&stats_request);
    stats_enumerate_start(&stats_request, 0, start);
    rankings_status = RANKINGS_STATUS_ASKED;
    rankings_purpose_pending = 0;
}

// read the player's own row
void rankings_request_own(void)
{
    // @hack spelling: read the leaderboard before the user rather than
    // at the store
    int leaderboard = rankings_leaderboard;
    XONLINE_USER *user = online_logon_user();
    stats_request.leaderboard = leaderboard;
    stats_request.count = 1;
    stats_request.mode = STATS_REQUEST_ROWS;
    stats_request_allocate(&stats_request);
    stats_enumerate_start(&stats_request, &user->xuid, 1);
    rankings_status = RANKINGS_STATUS_ASKED;
    rankings_purpose_pending = 0;
    rankings_own_rating = -1;
}

// take the player's own row, which was read alone. a rank past
// RANKING_ROWS_MOST leaves the player unranked
void rankings_own_set(Rankings *rankings)
{
    ranking_entry_fill(&rankings->own, rankings->rows, rankings->users);
    // @hack type: the rank compared unsigned, so one below 0 is unranked too
    if ((unsigned int)rankings->own.rank > RANKING_ROWS_MOST) {
        rankings->own_ranked = 0;
        rankings->own.rating = -1;
    } else {
        rankings->own_ranked = 1;
    }
}

// rank, clamped to the leaderboard's rows
int rankings_rank_clamp(int rank)
{
    if (rank < 1) {
        return 1;
    }
    // @hack type: rankings_total compared as an int
    if (rank > (int)rankings_total) {
        return rankings_total;
    }
    return rank;
}

// it returns 0 when the player leaves the choice of a board
int rankings_screen_step(void)
{
    int result = 1;
    switch (rankings_screen) {
    case RANKINGS_CHOOSING:
        result = rankings_board_choose();
        break;
    case RANKINGS_PAGING:
        rankings_paging_step();
        break;
    }
    return result;
}

// choose a board with the pad. it returns 0 when the player leaves
int rankings_board_choose(void)
{
    int result = 1;
    int repeated = pads[player_pads[0]].repeated;
    if ((repeated & PAD_UP) || (repeated & PAD_LEFT_STICK_UP)) {
        if (--rankings_cursor <= 0) {
            rankings_cursor = 0;
        }
        if (rankings_cursor_before != rankings_cursor) {
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
    } else if ((repeated & PAD_DOWN) || (repeated & PAD_LEFT_STICK_DOWN)) {
        if (++rankings_cursor >= rankings_board_count) {
            rankings_cursor = rankings_board_count - 1;
        }
        if (rankings_cursor_before != rankings_cursor) {
            bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        }
    }
    if (rankings_cursor_before != rankings_cursor) {
        if (rankings_choice_rows <= rankings_cursor) {
            rankings_cursor_held = rankings_choice_rows - 1;
        } else {
            rankings_cursor_held = rankings_cursor;
        }
    }
    rankings_chosen = rankings_cursor;
    rankings_leaderboard = rankings_cursor + BOARD_LEADERBOARD_FIRST;
    if (rankings_leaderboard != rankings_leaderboard_before) {
        rankings_own_ranked = 0;
    }
    int pressed = pads[player_pads[0]].pressed;
    if ((pressed & (PAD_START | PAD_A)) &&
        rankings_board_is_open(rankings_cursor)) {
        rankings_screen = RANKINGS_PAGING;
        if (system_save.board_posted[rankings_cursor]) {
            rankings_purpose = RANKINGS_FOR_OWN_ROW;
            rankings_purpose_pending = RANKINGS_FOR_OWN_ROW;
        } else {
            rankings_purpose = RANKINGS_FOR_POST;
            rankings_purpose_pending = RANKINGS_FOR_POST;
        }
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
    } else if (pressed & (PAD_BACK | PAD_B)) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        result = 0;
    }
    return result;
}

void rankings_paging_step(void)
{
    if (rankings_status == RANKINGS_STATUS_ASKED) {
        return;
    }
    if (rankings_purpose_pending == 0) {
        int start = rankings_page_input();
        if (rankings_purpose_pending == RANKINGS_FOR_PAGE) {
            rankings_page_first = rankings_rank_clamp(start);
            rankings_request_page(rankings_page_first, RANKING_PAGE_ROWS);
        }
    }
    switch (rankings_purpose_pending) {
    case RANKINGS_FOR_OWN_ROW:
    case RANKINGS_FOR_POST:
        rankings_request_own();
        break;
    }
}

// Y selects the first page. X selects the player's page or the last page if
// unranked. the return value is a starting row only when
// rankings_purpose_pending becomes RANKINGS_FOR_PAGE
int rankings_page_input(void)
{
    int start;
    int repeated = pads[player_pads[0]].repeated;
    if ((repeated & PAD_UP) || (repeated & PAD_LEFT_STICK_UP)) {
        start = rankings_page_first - RANKING_PAGE_ROWS;
        if (rankings_page_first == 1) {
            bank_sound_start(PAGE_REFUSED_SOUND, SOUND_NO_UNIT);
        } else {
            rankings_purpose = RANKINGS_FOR_PAGE;
            rankings_purpose_pending = RANKINGS_FOR_PAGE;
            bank_sound_start(PAGE_SOUND, SOUND_NO_UNIT);
        }
    } else if ((repeated & PAD_DOWN) || (repeated & PAD_LEFT_STICK_DOWN)) {
        start = rankings_page_first + RANKING_PAGE_ROWS;
        // @hack type: rankings_total compared as an int
        if (start > (int)rankings_total) {
            bank_sound_start(PAGE_REFUSED_SOUND, SOUND_NO_UNIT);
        } else {
            rankings_purpose = RANKINGS_FOR_PAGE;
            rankings_purpose_pending = RANKINGS_FOR_PAGE;
            bank_sound_start(PAGE_SOUND, SOUND_NO_UNIT);
        }
    }
    int pressed = pads[player_pads[0]].pressed;
    if (pressed & PAD_Y) {
        start = 1;
    } else if (pressed & PAD_X) {
        start =
            rankings_own_ranked
                ? rankings_rank_clamp(rankings_own_rank - OWN_ROW_ABOVE)
                : rankings_rank_clamp(rankings_total - LAST_PAGE_BEFORE_END);
    } else {
        if (pressed & (PAD_BACK | PAD_B)) {
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
            rankings_screen = RANKINGS_CHOOSING;
            rankings_leaderboard = rankings_chosen + BOARD_LEADERBOARD_FIRST;
            rankings_purpose_pending = 0;
            rankings_own_ranked = 0;
            rankings_status = 0;
        }
        return start;
    }
    rankings_purpose = RANKINGS_FOR_PAGE;
    rankings_purpose_pending = RANKINGS_FOR_PAGE;
    bank_sound_start(PAGE_SOUND, SOUND_NO_UNIT);
    return start;
}

int rankings_step(void)
{
    int result = 1;
    switch (online_state) {
    case ONLINE_READY:
        result = rankings_screen_step();
        break;
    case ONLINE_ROWS_READING:
    case ONLINE_STATS_READING:
        rankings_status = RANKINGS_STATUS_RUNNING;
        break;
    case ONLINE_ROWS_FAILED:
    case ONLINE_STATS_FAILED:
        rankings_failure_step();
        break;
    case ONLINE_ROWS_READ:
        rankings_result_step();
        break;
    case ONLINE_POSTING:
        rankings_status = RANKINGS_STATUS_POSTING;
        break;
    case ONLINE_POSTED:
        rankings_posted_step();
        break;
    default:
        // @bug logic: the notice of a failed post offers A to try again, but
        // only BACK and B are answered
        if (pads[player_pads[0]].pressed & (PAD_BACK | PAD_B)) {
            online_state = online_state_back;
            rankings_screen = RANKINGS_CHOOSING;
            bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        }
        break;
    }
    return result;
}

// a missing player row lets the operation continue. other read errors
// wait for the player to leave the board
void rankings_failure_step(void)
{
    rankings_status = RANKINGS_STATUS_FAILED;
    if (online_status_kind() == ONLINE_STATUS_NO_ROW) {
        online_state = online_state_back;
        rankings_status = RANKINGS_STATUS_NO_ROW;
        switch (rankings_purpose) {
        case RANKINGS_FOR_OWN_ROW:
            rankings_own_rating = -1;
            rankings_purpose = RANKINGS_FOR_COUNT;
            rankings_purpose_pending = RANKINGS_FOR_COUNT;
            rankings_request_page(1, 1);
            break;
        case RANKINGS_FOR_POST:
            rankings_score_submit(system_save.board_scores[rankings_cursor]);
            break;
        }
    } else if (pads[player_pads[0]].pressed & (PAD_BACK | PAD_B)) {
        online_state = online_state_back;
        rankings_screen = RANKINGS_CHOOSING;
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
    }
}

// advance to the next read or post using the completed request
void rankings_result_step(void)
{
    if (stats_request.mode == STATS_REQUEST_ROWS) {
        online_state = online_state_back;
        rankings_status = RANKINGS_STATUS_READ;
        if (rankings_purpose == RANKINGS_FOR_OWN_ROW) {
            // @hack spelling: copy the result pointers in each branch
            rankings_rows = (RowStats *)stats_request.stats;
            rankings_users = stats_request.rows;
            // @hack link: a single global Rankings could replace the casts of
            // the globals here and in the next arm. the casts make
            // ssato_14_flicker_start build as in the game
            rankings_own_set((Rankings *)&rankings_leaderboard);
            rankings_purpose = RANKINGS_FOR_COUNT;
            rankings_purpose_pending = RANKINGS_FOR_COUNT;
            rankings_request_page(1, 1);
        } else if (rankings_purpose == RANKINGS_FOR_POST) {
            rankings_rows = (RowStats *)stats_request.stats;
            rankings_users = stats_request.rows;
            rankings_own_set((Rankings *)&rankings_leaderboard);
            unsigned int score = system_save.board_scores[rankings_cursor];
            if (rankings_own_rating < score) {
                rankings_score_submit(score);
            } else {
                rankings_purpose = RANKINGS_FOR_COUNT;
                rankings_purpose_pending = RANKINGS_FOR_COUNT;
                rankings_request_page(1, 1);
            }
        } else if (rankings_purpose == RANKINGS_FOR_COUNT) {
            // @hack spelling: repeat the count updates in both branches
            rankings_total = stats_request.total;
            if (rankings_total > RANKING_ROWS_MOST) {
                rankings_total = RANKING_ROWS_MOST;
            }
            rankings_returned = stats_request.returned;
            rankings_rows = (RowStats *)stats_request.stats;
            rankings_users = stats_request.rows;
            rankings_purpose = RANKINGS_FOR_PAGE;
            rankings_purpose_pending = RANKINGS_FOR_PAGE;
            rankings_page_first =
                rankings_own_ranked
                    ? rankings_rank_clamp(rankings_own_rank - OWN_ROW_ABOVE)
                    : rankings_rank_clamp(rankings_total -
                                          LAST_PAGE_BEFORE_END);
            rankings_request_page(rankings_page_first, RANKING_PAGE_ROWS);
        } else {
            rankings_total = stats_request.total;
            if (rankings_total > RANKING_ROWS_MOST) {
                rankings_total = RANKING_ROWS_MOST;
            }
            rankings_returned = stats_request.returned;
            rankings_rows = (RowStats *)stats_request.stats;
            rankings_users = stats_request.rows;
            bank_sound_start(PAGE_SOUND, SOUND_NO_UNIT);
        }
    } else {
        rankings_status = RANKINGS_STATUS_NOT_ROWS;
    }
}

void rankings_posted_step(void)
{
    system_save.board_posted[rankings_cursor] = 1;
    system_save_write();
    rankings_screen = RANKINGS_PAGING;
    rankings_purpose = RANKINGS_FOR_OWN_ROW;
    rankings_purpose_pending = RANKINGS_FOR_OWN_ROW;
    online_state = online_state_back;
    rankings_status = RANKINGS_STATUS_POSTED;
}

int rankings_row_get(RankingEntry *entry, unsigned int index)
{
    if (index < rankings_total) {
        RowStats *row = &rankings_rows[index];
        XoStatsRow *user = &rankings_users[index];
        entry->score = row->score.lValue;
        entry->emblem = row->emblem.lValue;
        entry->name = row->name.pwszData;
        entry->rating = row->rating.llValue;
        entry->rank = row->rank.lValue;
        entry->user[0] = user->user_id[0];
        entry->user[1] = user->user_id[1];
        return 1;
    }
    return 0;
}

#define RATING_MOST 999999999 // maximum posted rating

// start posting the signed-in player's score and emblem and return 1. return 0
// without posting unless online_state is ONLINE_READY and the board uses
// statistics set 0
int rankings_score_send(unsigned int score, int emblem)
{
    rankings_leaderboard = rankings_chosen + BOARD_LEADERBOARD_FIRST;
    rankings_status = 0;
    unsigned __int64 rating = RATING_MOST;
    if (score <= RATING_MOST) {
        rating = score;
    }
    if (online_state != ONLINE_READY) {
        return 0;
    }
    if (leaderboard_stat_sets[rankings_leaderboard] != 0) {
        return 0;
    } else {
        for (int i = 0; i < POSTED_STATS; i++) {
            XONLINE_STAT *stat = &score_stats[i];
            stat->wID = stat_set_tables.ids[0][i];
            stat->type = stat_set_tables.types[0][i];
            switch (stat->wID) {
            case STAT_SCORE:
                stat->lValue = score;
                break;
            case STAT_EMBLEM:
                stat->lValue = emblem;
                break;
            case XONLINE_STAT_NICKNAME:
                text_widen(score_name, online_logon_user_name());
                stat->pwszData = score_name;
                break;
            case XONLINE_STAT_RATING:
                stat->llValue = rating;
                break;
            }
        }
        stats_post_start(&stats_request, rankings_leaderboard, 1,
                         &online_logon_user()->xuid, score_stats);
        return 1;
    }
}

int rankings_board_is_open(int board)
{
    if (board == 0) {
        return rankings_board_0_is_open();
    }
    if (board >= 1 && board <= RANKING_BOARD_MISSIONS) {
        int unlocks[RANKING_BOARD_MISSIONS] = {
            UNLOCK_DIFFICULTIES + 1, UNLOCK_DIFFICULTIES + 2,
            UNLOCK_DIFFICULTIES + 3, UNLOCK_DIFFICULTIES + 4, UNLOCK_MISSIONS};
        return unlock_is_on(unlocks[board - 1]);
    }
    return 0;
}
