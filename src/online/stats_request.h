// the statistics request: a read of a leaderboard's rows, or a post of
// statistics to one. online_step (online/live.h) runs its task
#ifndef ONLINE_STATS_REQUEST_H
#define ONLINE_STATS_REQUEST_H

#include <xonline.h>

// the ids of the game's own statistics. each row that the rankings read holds
// these two, then Xbox Live's gamertag, rating and rank
#define STAT_SCORE 0
#define STAT_EMBLEM 1

// StatsRequest's modes. nothing uses mode 1
#define STATS_REQUEST_ROWS 0 // read rows
#define STATS_REQUEST_POST 2

// the rankings use only ids 1 to RANKING_BOARDS (save/system_save.h)
#define LEADERBOARDS 42
// the sets of statistics that a leaderboard's rows can hold, and how many are
// in each. every leaderboard but 0 has set 0
#define STAT_SETS 2
#define STAT_SET_0_STATS 5
#define STAT_SET_1_STATS 4

// zero the request before calling stats_request_allocate for the first
// time. each allocation frees the arrays already in the request
struct StatsRequest {
    int mode; // a STATS_REQUEST_ mode
    int leaderboard;
    BYTE *text; // holds the text of the rows read
    unsigned int text_size; // in bytes
    unsigned int count; // the rows to read, or the users to post for
    DWORD total; // total rows reported by the read
    DWORD returned; // rows filled by the read
    XONLINE_STAT_SPEC *specs; // one per user in a post
    // stats_leaderboard_stat_count(leaderboard) entries per row or user
    XONLINE_STAT *stats;
    XoStatsRow *rows; // space for count rows on a read

    ~StatsRequest();
};

// stat set index by leaderboard. an out-of-range index leaves leaderboard 0
// without a set
extern int leaderboard_stat_sets[LEADERBOARDS];
extern const unsigned long stat_set_counts[STAT_SETS];
// the ids and the types of each set's statistics
struct StatSetTables {
    const unsigned short *ids[STAT_SETS];
    const int *types[STAT_SETS];
    void *end; // null. nothing reads it
};
extern StatSetTables stat_set_tables;

// the statistics in a row of leaderboard
inline int stats_leaderboard_stat_count(int leaderboard)
{
    return stat_set_counts[leaderboard_stat_sets[leaderboard]];
}

// free request's arrays, and null them
inline void stats_request_free(StatsRequest *request)
{
    delete[] request->text;
    request->text = 0;
    delete[] request->specs;
    request->specs = 0;
    delete[] request->stats;
    request->stats = 0;
    delete[] request->rows;
    request->rows = 0;
}

inline StatsRequest::~StatsRequest()
{
    stats_request_free(this);
}

// free the arrays and allocate replacements for the request's mode, leaderboard
// and count
void stats_request_allocate(StatsRequest *request);

// the two calls below start a request's task in stats_task. make them only at
// ONLINE_READY, with stats_task null. when XOnline refuses, online_state
// becomes ONLINE_ROWS_FAILED or ONLINE_POST_FAILED, online_state_back becomes
// ONLINE_READY, and online_status keeps the failure

// read request->count rows on request->leaderboard, starting at the user's
// row or at the one-based rank if user is null. online_state changes to
// ONLINE_ROWS_READING. an unranked user gives ONLINE_STATUS_NO_ROW.
//
// set mode to STATS_REQUEST_ROWS, fill in leaderboard and count, then call
// stats_request_allocate before starting the read. leave the request alone
// until online_step fills the arrays, total and returned
void stats_enumerate_start(StatsRequest *request, const XUID *user,
                           unsigned long rank);
// start posting stats for count users. values holds
// stats_leaderboard_stat_count(leaderboard) entries per user in the same order
// as users. skip the last entry for each user (rank). online_state changes to
// ONLINE_POSTING. the caller can free users and values on return
void __stdcall stats_post_start(StatsRequest *request, int leaderboard,
                                unsigned int count, const XUID *users,
                                const XONLINE_STAT *values);

#endif
