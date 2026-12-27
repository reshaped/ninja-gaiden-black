// statistics requests, upload replies and leaderboard rows
#ifndef XONLINE_STATS_H
#define XONLINE_STATS_H

#include <xonline.h>
#include "xonline/http.h"

// xo_stats_target_of_kind has seven slots. this build creates only the first
// two request types
#define XO_STATS_SET 0
#define XO_STATS_ENUMERATE 2
#define XO_STATS_4 4 // runs a before task ahead of its POST

// leaderboard row count returned as an XONLINE_STAT_LONG
#define XO_STAT_ROW_COUNT 0xfffc

// the service requests an upload or its upload task is ready
#define XO_S_STATS_UPLOAD_READY ((HRESULT)0x00159203L)
// too many upload entries or inconsistent sizes
#define XO_E_STATS_UPLOAD_INVALID ((HRESULT)0x8015c005L)
// the upload's name is too long
#define XO_E_STATS_UPLOAD_NAME ((HRESULT)0x8015c008L)

#define XO_STATS_UPLOAD_ENTRIES_MOST 20
#define XO_STATS_UPLOAD_NAME_MOST 0x100 // bytes
#define XO_STATS_UPLOAD_ENTRY_SIZE 12

enum XoStatsUploadState {
    XO_STATS_UPLOAD_START,
    XO_STATS_UPLOAD_POSTING,
    XO_STATS_UPLOAD_POSTED, // the next continue returns the task's success
    XO_STATS_UPLOAD_DONE // a continue returns E_FAIL
};

// the game never runs a service-requested upload
struct XoStatsUploadTask {
    XONLINETASK_CONTEXT context;
    XoStatsUploadState state;
    XONLINETASK_HANDLE post;
    DWORD data_size;
    union {
        BYTE data[1]; // what the POST sends, data_size bytes
        struct {
            DWORD title_id;
            // by a shipped bug, these two are read from outside the request
            DWORD owner_title_id;
            DWORD owner_game_region;
            WORD name_length;
            WORD count; // the entries, which follow the name
            char name[1];
        };
    };
};

struct XoStatsDataHeader {
    WORD kind; // 1 or 2
    BYTE unk_2[26];
    WORD name_length;
};

// the upload name is followed by data whose format depends on head.kind
struct XoStatsData {
    XoStatsDataHeader head;
    char name[1];
};

struct XoStatsRequest {
    XONLINETASK_CONTEXT context;
    DWORD pad_c;
    XoHttpMemoryPost post;
    BOOL active; // the POST has started, and the close must clean it up
    DWORD kind; // XO_STATS_SET, XO_STATS_ENUMERATE or XO_STATS_4
    BYTE *data; // what the POST sends
    BYTE *buffer; // what it receives
    DWORD data_size;
    DWORD buffer_size;
    BOOL pending; // the next continue starts the POST
    union {
        XONLINETASK_HANDLE before; // XO_STATS_4's, which the close closes
        // how many statistics an enumeration's row has. nothing reads it
        DWORD stat_count;
    };
    DWORD unk_180;
    HRESULT result; // the POST's result
    union { // the upload's task, with room for its data
        BYTE upload_task[0x418];
        XoStatsUploadTask upload;
    };
    // CXo::stats_upload_prepare sets the seven fields through upload_data_size.
    // they go unused in this build
    DWORD unk_5a0;
    DWORD unk_5a4;
    BYTE *unk_5a8;
    DWORD upload_task_size;
    BYTE *unk_5b0;
    DWORD unk_5b4;
    DWORD upload_data_size;
    union { // a copy of the reply's data
        BYTE upload_data[0x198];
        XoStatsData upload_stats;
    };
};

#ifdef __cplusplus
extern "C" {
#endif

// sum the part sizes until the first overrun. a mismatch returns
// XO_E_STATS_UPLOAD_INVALID and replaces *size with the running total, which
// can exceed the original limit
//
// unsupported kinds leave *size unchanged and return ERROR_NOT_SUPPORTED. this
// positive value passes the HRESULT success test
HRESULT __stdcall xo_stats_data_measure(const BYTE *data, DWORD *size);

#ifdef __cplusplus
}
#endif

// IDs with a high byte of 0xfe select display_name. all others select gamertag.
// the terminator for a 16-character display name falls beyond the row
struct XoStatsRow {
    union {
        XUID xuid;
        int user_id[2];
    };
    union {
        char gamertag[16];
        WCHAR display_name[16];
    };
};

#endif
