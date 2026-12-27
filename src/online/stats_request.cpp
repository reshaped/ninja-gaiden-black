// the leaderboards' sets of statistics, a request's arrays, and a post

#include <string.h>
#include <winerror.h>
#include <xonline.h>
#include "online/live.h"
#include "online/stats_request.h"
#include "xonline/stats.h"

const unsigned long stat_set_counts[STAT_SETS] = {
#include "online/stats_request/stat_set_counts.inc"
};

int leaderboard_stat_sets[LEADERBOARDS] = {
#include "online/stats_request/leaderboard_stat_sets.inc"
};

#define ROW_TEXT_BYTES 32 // bytes per row or user
#define ROW_STATS_ROOM 20 // stat entries per row on a read

void stats_request_allocate(StatsRequest *request)
{
    stats_request_free(request);
    // @hack redundant: stats_request_free already cleared these pointers, so
    // the guarded frees never run
    if (request->text) {
        delete[] request->text;
        request->text = 0;
    }
    unsigned int size = request->count * ROW_TEXT_BYTES;
    request->text = new BYTE[size];
    request->text_size = size;
    if (request->mode == STATS_REQUEST_ROWS) {
        if (request->rows) {
            delete[] request->rows;
            request->rows = 0;
        }
        request->rows = new XoStatsRow[request->count];
        if (request->stats) {
            delete[] request->stats;
            request->stats = 0;
        }
        request->stats = new XONLINE_STAT[request->count * ROW_STATS_ROOM];
    } else {
        if (request->specs) {
            delete[] request->specs;
            request->specs = 0;
        }
        request->specs = new XONLINE_STAT_SPEC[request->count];
        if (request->stats) {
            delete[] request->stats;
            request->stats = 0;
        }
        request->stats =
            new XONLINE_STAT[request->count * stats_leaderboard_stat_count(
                                                  request->leaderboard)];
    }
}

// fill a post's specs and stats, once they are made
void __stdcall stats_request_fill_specs(StatsRequest *request,
                                        const XUID *users,
                                        const XONLINE_STAT *values)
{
    if (request->mode != STATS_REQUEST_POST) {
        return;
    }
    if (!request->specs) {
        return;
    }
    if (!request->stats) {
        return;
    }
    for (unsigned int i = 0; i < request->count; i++) {
        request->specs[i].xuidUser = users[i];
        request->specs[i].dwLeaderBoardID = request->leaderboard;
        request->specs[i].dwNumStats =
            stats_leaderboard_stat_count(request->leaderboard) - 1;
        request->specs[i].pStats =
            request->stats +
            stats_leaderboard_stat_count(request->leaderboard) * i;
        int count = stats_leaderboard_stat_count(request->leaderboard);
        memcpy(request->specs[i].pStats, values + count * i,
               count * sizeof(XONLINE_STAT));
    }
}

void __stdcall stats_post_start(StatsRequest *request, int leaderboard,
                                unsigned int count, const XUID *users,
                                const XONLINE_STAT *values)
{
    request->leaderboard = leaderboard;
    request->count = count;
    request->mode = STATS_REQUEST_POST;
    stats_request_allocate(request);
    stats_request_fill_specs(request, users, values);
    XONLINE_STAT_SPEC *specs = request->specs;
    unsigned long spec_count = request->count;
    HRESULT result = XOnlineStatsSet(spec_count, specs, 0, &stats_task);
    if (FAILED(result)) {
        online_state = ONLINE_POST_FAILED;
        online_state_back = ONLINE_READY;
        online_status = result;
    } else {
        online_state = ONLINE_POSTING;
    }
}
