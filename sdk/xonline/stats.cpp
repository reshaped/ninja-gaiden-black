// leaderboard queries, statistics updates and optional uploads requested by the
// service

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnls.h>
#include <winnt.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/section.h"
#include "xonline/stats.h"
#include "xonline/task.h"
#include "xonline/stats/text.inc"
#include "xonline/stats/values.inc"

// allocation tags
#define STATS_REQUEST_TAG 0x802f
#define STATS_DATA_TAG 0x30 // what a request sends
#define STATS_BUFFER_TAG 0x31 // what it receives

#define STATS_TIMEOUT 30000 // ms, for each state of a POST

// names in enumeration replies must be shorter than these byte limits
#define GAMERTAG_LIMIT 16
#define NICKNAME_LIMIT 64

struct XoStatsTarget {
    DWORD service;
    const char *path;
};

#pragma pack(push, 4)
// a spec's head in a set's request
struct XoStatsSetSpec {
    DWORD title_id;
    ULONGLONG user;
    DWORD leaderboard;
    DWORD count; // the statistics that follow it
};
#pragma pack(pop)

// the head of an enumeration's reply
struct XoStatsEnumerateHeader {
    DWORD total; // the rows the leaderboard has
    DWORD count; // the rows the reply holds
    DWORD stats_per_row;
};

// stats_upload_continue assumes this record contains the upload task. the
// assumption is wrong, but title_id and game_region share their offsets with
// the corresponding fields in CXo
struct XoStatsUploadOwner {
    DWORD unk_0;
    DWORD title_id;
    DWORD unk_8;
    DWORD game_region;
    BYTE unk_10[0x21d84 - 0x10];
    XoStatsUploadTask upload;
};

#pragma pack(push, 1)

// a statistic in a request or a reply: this head, then its value
struct XoStatHead {
    WORD id;
    BYTE type;
};

// a spec's head in a set's reply
struct XoStatsReplySpec {
    ULONGLONG user;
    DWORD leaderboard;
};

// a row's head in an enumeration's reply. the name, the nickname and the
// statistics follow it
struct XoStatsReplyRow {
    ULONGLONG user;
    DWORD rank;
    ULONGLONG rating;
    BYTE name_length;
    BYTE nickname_length;
};

// what an enumeration's POST sends
struct XoStatsEnumerateRequest {
    DWORD title_id;
    DWORD leaderboard;
    ULONGLONG start; // the first row's user id or rank
    BYTE by_user; // TRUE where start is an id
    DWORD rows;
    DWORD stat_count;
    WORD stat_ids[1];
};

#pragma pack(pop)

// each kind's index in xo_stats_targets, which is its throttle kind too
DWORD xo_stats_target_of_kind[7] = {
#include "xonline/stats/xo_stats_target_of_kind.inc"
};

// the bytes of a statistic's value in a message, by its XONLINE_STAT_ type. a
// text in a reply has its own length instead
extern const DWORD xo_stat_type_sizes[5] = {
#include "xonline/stats/xo_stat_type_sizes.inc"
};

extern const XoStatsTarget xo_stats_targets[8] = {
    {STATS_TARGET_0_SERVICE, STATS_TARGET_0_PATH_TEXT},
    {STATS_TARGET_1_SERVICE, STATS_TARGET_1_PATH_TEXT},
    {STATS_TARGET_2_SERVICE, STATS_TARGET_2_PATH_TEXT},
    {STATS_TARGET_3_SERVICE, STATS_TARGET_3_PATH_TEXT},
    {STATS_TARGET_4_SERVICE, STATS_TARGET_4_PATH_TEXT},
    {STATS_TARGET_5_SERVICE, STATS_TARGET_5_PATH_TEXT},
    {STATS_TARGET_6_SERVICE, STATS_TARGET_6_PATH_TEXT},
    {STATS_TARGET_7_SERVICE, STATS_TARGET_7_PATH_TEXT},
};

HRESULT CXo::stats_results(XONLINETASK_HANDLE task, DWORD count,
                           XONLINE_STAT_SPEC *specs, DWORD buffer_size,
                           BYTE *buffer)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    DWORD offset = 0;
    BYTE *response = 0;
    DWORD used = 0;
    DWORD length;
    ULONGLONG received, content_length;
    DWORD status;
    HRESULT hr =
        http_results(&((XoStatsRequest *)task)->post.request.context, &response,
                     &length, &received, &content_length, &status, 0);
    if (hr < 0) {
        goto done;
    }
    hr = S_OK;
    length = (DWORD)received;
    for (DWORD i = 0; i < count; i++) {
        XONLINE_STAT_SPEC *spec = &specs[i];
        if (length - offset < sizeof(XoStatsReplySpec)) {
            goto truncated;
        }
        XoStatsReplySpec *head = (XoStatsReplySpec *)(response + offset);
        offset += sizeof(XoStatsReplySpec);
        if (spec->xuidUser.qwUserID != head->user ||
            spec->dwLeaderBoardID != head->leaderboard) {
            hr = XONLINE_E_INTERNAL_ERROR;
            goto done;
        }
        for (DWORD j = 0; j < spec->dwNumStats; j++) {
            if (length - offset < sizeof(XoStatHead)) {
                goto truncated;
            }
            XoStatHead *entry = (XoStatHead *)(response + offset);
            offset += sizeof(XoStatHead);
            XONLINE_STAT *stat = 0;
            for (DWORD k = 0; k < spec->dwNumStats; k++) {
                if (spec->pStats[k].wID == entry->id) {
                    stat = &spec->pStats[k];
                    break;
                }
            }
            if (stat == 0) {
                hr = XONLINE_E_INTERNAL_ERROR;
                goto done;
            }
            if (entry->type >=
                sizeof(xo_stat_type_sizes) / sizeof(xo_stat_type_sizes[0])) {
                goto truncated;
            }
            stat->type = entry->type;
            // a nickname is wide, after its length in a byte. any other text
            // is UTF-8, after its length in a WORD
            if (stat->type != XONLINE_STAT_LPCWSTR) {
                if (length - offset < xo_stat_type_sizes[entry->type]) {
                    goto truncated;
                }
                memcpy(&stat->lValue, response + offset,
                       xo_stat_type_sizes[entry->type]);
                offset += xo_stat_type_sizes[entry->type];
            } else if (stat->wID == XONLINE_STAT_NICKNAME) {
                if (length - offset < 1) {
                    goto truncated;
                }
                DWORD n = response[offset];
                offset++;
                if (length - offset < n) {
                    goto truncated;
                }
                if (buffer_size - used < n + sizeof(WCHAR)) {
                    goto truncated;
                }
                stat->pwszData = (WCHAR *)(buffer + used);
                memcpy(buffer + used, response + offset, n);
                *(WCHAR *)(buffer + used + n) = 0;
                used += n + sizeof(WCHAR);
                offset += n;
            } else {
                if (length - offset < sizeof(WORD)) {
                    goto truncated;
                }
                DWORD n = *(WORD *)(response + offset);
                offset += sizeof(WORD);
                if (length - offset < n) {
                    goto truncated;
                }
                int chars = MultiByteToWideChar(
                    CP_UTF8, 0, (const char *)response + offset, n, 0, 0);
                DWORD bytes = chars * sizeof(WCHAR);
                if (buffer_size - used < bytes + sizeof(WCHAR)) {
                    hr = E_FAIL;
                    goto done;
                }
                stat->pwszData = (WCHAR *)(buffer + used);
                if (MultiByteToWideChar(
                        CP_UTF8, 0, (const char *)response + offset, n,
                        (WCHAR *)(buffer + used), chars) != chars) {
                    hr = XONLINE_E_INTERNAL_ERROR;
                    goto done;
                }
                *(WCHAR *)(buffer + used + bytes) = 0;
                // @bug memory: used grows by twice the text's bytes, not twice
                // its characters. a text with characters of more than one byte
                // can take it past buffer_size, where the room left wraps and
                // the next text is written past buffer
                used += n * sizeof(WCHAR) + sizeof(WCHAR);
                offset += n;
            }
        }
    }
    goto done;
truncated:
    hr = XONLINE_E_SERVER_ERROR;
done:
    return hr;
}

#define WIDE_NAME_LIMIT 48 // bytes of UTF-8, as GAMERTAG_LIMIT

// a user with such an id has a wide name, and no gamertag
#define ID_HAS_WIDE_NAME(id)                                                   \
    (((id) & 0xff00000000000000UI64) == 0xfe00000000000000UI64)

#define TEXT_STAT_CHARS 255 // the most in an enumeration's text statistic

HRESULT CXo::stats_enumerate_results(XONLINETASK_HANDLE task,
                                     DWORD row_capacity, XoStatsRow *rows,
                                     DWORD stat_capacity, XONLINE_STAT *stats,
                                     DWORD *total, DWORD *count,
                                     DWORD buffer_size, BYTE *buffer)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    DWORD offset = 0;
    BYTE *response = 0;
    DWORD used = 0;
    DWORD length;
    ULONGLONG received, content_length;
    DWORD status;
    HRESULT hr =
        http_results(&((XoStatsRequest *)task)->post.request.context, &response,
                     &length, &received, &content_length, &status, 0);
    if (hr < 0) {
        return hr;
    }
    length = (DWORD)received;
    if (length < sizeof(XoStatsEnumerateHeader)) {
        return E_FAIL;
    }
    XoStatsEnumerateHeader *header = (XoStatsEnumerateHeader *)response;
    offset += sizeof(XoStatsEnumerateHeader);
    if (header->count > row_capacity) {
        return E_FAIL;
    }
    // @bug arithmetic: with a row_capacity of 0, a reply without rows passes
    // the test above, and this divides by 0
    if (header->stats_per_row > stat_capacity / row_capacity) {
        return E_FAIL;
    }
    *total = header->total;
    *count = header->count;
    // @bug logic: a reply cut short at a row's end still succeeds, with *count
    // at the full count. the rows it lacks keep what the caller had in them
    for (DWORD i = 0; offset < length && i < header->count; i++) {
        if (length - offset < sizeof(XoStatsReplyRow)) {
            return E_FAIL;
        }
        XoStatsReplyRow *entry = (XoStatsReplyRow *)(response + offset);
        DWORD rank = entry->rank;
        ULONGLONG rating = entry->rating;
        XoStatsRow *row = &rows[i];
        row->xuid.dwUserFlags = 0;
        row->xuid.qwUserID = entry->user;
        offset += sizeof(XoStatsReplyRow);
        if (ID_HAS_WIDE_NAME(row->xuid.qwUserID)) {
            if (entry->name_length >= WIDE_NAME_LIMIT) {
                return E_FAIL;
            }
        } else if (entry->name_length >= GAMERTAG_LIMIT) {
            return E_FAIL;
        }
        if (length - offset < entry->name_length) {
            return E_FAIL;
        }
        char *row_name = (char *)response + offset;
        if (ID_HAS_WIDE_NAME(row->xuid.qwUserID)) {
            int chars = MultiByteToWideChar(
                CP_UTF8, 0, row_name, entry->name_length, row->display_name,
                sizeof(row->display_name) / sizeof(WCHAR));
            // @bug logic: MultiByteToWideChar fails with 0, never less, so a
            // name of more than 16 characters passes as empty
            if (chars < 0) {
                return XONLINE_E_SERVER_ERROR;
            }
            // @bug memory: a name of 16 characters gets its zero past the row.
            // the next row overwrites it, but the last row's can lie past the
            // array
            row->display_name[chars] = 0;
        } else {
            memcpy(row->gamertag, row_name, entry->name_length);
            row->gamertag[entry->name_length] = 0;
        }
        offset += entry->name_length;
        if (entry->nickname_length >= NICKNAME_LIMIT) {
            return E_FAIL;
        }
        if (length - offset < entry->nickname_length) {
            return E_FAIL;
        }
        BYTE *nickname = response + offset;
        offset += entry->nickname_length;
        for (DWORD j = 0; j < header->stats_per_row; j++) {
            if (length - offset < sizeof(XoStatHead)) {
                return XONLINE_E_SERVER_ERROR;
            }
            XoStatHead *head = (XoStatHead *)(response + offset);
            offset += sizeof(XoStatHead);
            XONLINE_STAT *stat = &stats[i * header->stats_per_row + j];
            stat->wID = head->id;
            stat->type = head->type;
            if (stat->type != XONLINE_STAT_LPCWSTR) {
                // @bug memory: this path omits the type check in stats_results.
                // a type of 5 or more reads a size beyond the table, so the
                // copy can overrun the statistic
                if (length - offset < xo_stat_type_sizes[head->type]) {
                    return XONLINE_E_SERVER_ERROR;
                }
                memcpy(&stat->lValue, response + offset,
                       xo_stat_type_sizes[head->type]);
                offset += xo_stat_type_sizes[head->type];
            } else if (stat->wID != XONLINE_STAT_NICKNAME) {
                // @bug memory: the test asks for one byte, but the length
                // takes two. with one byte left, offset passes length,
                // length - offset wraps, and the parser reads the rest from
                // past the reply
                if (length - offset < 1) {
                    return XONLINE_E_SERVER_ERROR;
                }
                DWORD n = *(WORD *)(response + offset);
                offset += sizeof(WORD);
                if (length - offset < n) {
                    return XONLINE_E_SERVER_ERROR;
                }
                if (buffer_size - used <
                    (TEXT_STAT_CHARS + 1) * sizeof(WCHAR)) {
                    return E_FAIL;
                }
                int chars = MultiByteToWideChar(
                    CP_UTF8, 0, (char *)response + offset, n,
                    (WCHAR *)(buffer + used), TEXT_STAT_CHARS);
                if (chars == 0 && n > 0) {
                    return E_FAIL;
                }
                stat->pwszData = (WCHAR *)(buffer + used);
                used += chars * sizeof(WCHAR);
                *(WCHAR *)(buffer + used) = 0;
                used += sizeof(WCHAR);
                offset += n;
            }
            // these come from the row's head and the reply's, not from the
            // statistics that carry their ids
            if (stat->wID == XONLINE_STAT_RANK) {
                stat->type = XONLINE_STAT_LONG;
                stat->lValue = rank;
            } else if (stat->wID == XONLINE_STAT_RATING) {
                stat->type = XONLINE_STAT_LONGLONG;
                stat->llValue = rating;
            } else if (stat->wID == XONLINE_STAT_NICKNAME) {
                if (entry->nickname_length > 0) {
                    if (buffer_size - used <
                        entry->nickname_length + sizeof(WCHAR)) {
                        return E_INVALIDARG;
                    }
                    stat->type = XONLINE_STAT_LPCWSTR;
                    stat->pwszData = (WCHAR *)(buffer + used);
                    memcpy(buffer + used, nickname, entry->nickname_length);
                    *(WCHAR *)(buffer + used + entry->nickname_length) = 0;
                    used += entry->nickname_length + sizeof(WCHAR);
                } else {
                    stat->type = XONLINE_STAT_NONE;
                }
            } else if (stat->wID == XO_STAT_ROW_COUNT) {
                stat->type = XONLINE_STAT_LONG;
                stat->lValue = header->total;
            }
        }
    }
    return S_OK;
}

HRESULT CXo::stats_request_continue(XONLINETASK_HANDLE task)
{
    XoStatsRequest *request = (XoStatsRequest *)task;
    BYTE *buffer = 0;
    DWORD length;
    ULONGLONG received, content_length;
    DWORD status;
    HRESULT hr;
    if (request->pending) {
        DWORD target = xo_stats_target_of_kind[request->kind];
        hr = http_memory_post_start(
            xo_stats_targets[target].service, target,
            xo_stats_targets[target].path, request->buffer,
            request->buffer_size, 0, 0, request->data, request->data_size,
            STATS_TIMEOUT, request->context.event, &request->post, 0,
            request->kind == XO_STATS_4 ? request->before : 0);
        request->pending = FALSE;
        if (hr >= 0) {
            request->active = TRUE;
        }
        return hr;
    }
    if (!request->active) {
        return XONLINETASK_S_SUCCESS;
    }
    hr = task_continue(&request->post.request.context);
    if (hr != XONLINETASK_S_RUNNING) {
        request->result = hr;
        if (hr >= 0) {
            hr = http_results(&request->post.request.context, &buffer, &length,
                              &received, &content_length, &status, 0);
            if (hr >= 0) {
                if (buffer == 0 || status != XO_HTTP_STATUS_OK) {
                    hr = XONLINE_E_SERVER_ERROR;
                } else if (hr == XO_S_STATS_UPLOAD_READY) {
                    hr = stats_upload_prepare(request, buffer, length);
                }
            }
        }
    }
    return hr;
}

void CXo::stats_request_close(XONLINETASK_HANDLE task)
{
    XoStatsRequest *request = (XoStatsRequest *)task;
    if (request->active) {
        http_cleanup(&request->post.request);
        request->active = FALSE;
    }
    if (request->kind == XO_STATS_4 && request->before != 0) {
        task_close(request->before);
        request->before = 0;
    }
    if (request->data != 0) {
        mem_free(request->data, STATS_DATA_TAG);
        request->data = 0;
    }
    if (request->buffer != 0) {
        mem_free(request->buffer, STATS_BUFFER_TAG);
        request->buffer = 0;
    }
    mem_free(request, STATS_REQUEST_TAG);
}

// the upload's entry in xo_stats_targets, which no kind picks
#define UPLOAD_TARGET 7
// the bytes that the reply's buffer has over the data sent
#define UPLOAD_REPLY_SPARE 0x100

HRESULT CXo::stats_upload_continue(XONLINETASK_HANDLE task)
{
    XoStatsUploadTask *upload = (XoStatsUploadTask *)task;
    switch (upload->state) {
    case XO_STATS_UPLOAD_START: {
        // @bug memory: the task lies in an XoStatsRequest, not in an
        // XoStatsUploadOwner. owner's fields are read from far before the
        // request, and the POST sends whatever lies there. nothing in the game
        // runs the task
        XoStatsUploadOwner *owner =
            CONTAINING_RECORD(upload, XoStatsUploadOwner, upload);
        upload->owner_title_id = owner->title_id;
        upload->owner_game_region = owner->game_region;
        DWORD buffer_size = upload->data_size + UPLOAD_REPLY_SPARE;
        HRESULT hr = http_memory_post(
            xo_stats_targets[UPLOAD_TARGET].service, UPLOAD_TARGET,
            xo_stats_targets[UPLOAD_TARGET].path, 0, &buffer_size, 0, 0,
            upload->data, upload->data_size, STATS_TIMEOUT,
            upload->context.event, TRUE, &upload->post);
        if (hr >= 0) {
            upload->state = XO_STATS_UPLOAD_POSTING;
        }
        return hr;
    }
    case XO_STATS_UPLOAD_POSTING: {
        HRESULT hr = task_continue(upload->post);
        if (hr == XONLINETASK_S_RUNNING || hr < 0) {
            return hr;
        }
        upload->state = XO_STATS_UPLOAD_POSTED;
        return XONLINETASK_S_RUNNING;
    }
    case XO_STATS_UPLOAD_POSTED:
        upload->state = XO_STATS_UPLOAD_DONE;
        return XONLINETASK_S_SUCCESS;
    case XO_STATS_UPLOAD_DONE:
        return E_FAIL;
    }
    return E_FAIL;
}

void CXo::stats_upload_close(XONLINETASK_HANDLE task)
{
    XoStatsUploadTask *upload = (XoStatsUploadTask *)task;
    if (upload->post != 0) {
        task_close(upload->post);
        upload->post = 0;
    }
}

HRESULT CXo::stats_request_create(DWORD kind, DWORD data_size,
                                  DWORD buffer_size, void *event,
                                  XoStatsRequest **out)
{
    HRESULT hr = S_OK;
    XoStatsRequest *request = (XoStatsRequest *)mem_alloc_zero(
        sizeof(XoStatsRequest), STATS_REQUEST_TAG);
    if (request == 0) {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    request->kind = kind;
    task_context_init(&request->context);
    request->context.continue_task = &CXo::stats_request_continue;
    request->context.close_task = &CXo::stats_request_close;
    request->context.event = event;
    request->data = (BYTE *)mem_alloc_zero(data_size, STATS_DATA_TAG);
    if (request->data == 0) {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    request->buffer = (BYTE *)mem_alloc_zero(buffer_size, STATS_BUFFER_TAG);
    if (request->buffer == 0) {
        hr = E_OUTOFMEMORY;
        goto failed;
    }
    request->pending = TRUE;
    if (event != 0) {
        SetEvent(event);
    }
    *out = request;
    request = 0;
failed:
    if (request != 0) {
        stats_request_close(&request->context);
    }
done:
    return hr;
}

#define SET_REPLY_SIZE 0x388 // the bytes of a set's reply buffer

HRESULT CXo::stats_set(DWORD count, const XONLINE_STAT_SPEC *specs, void *event,
                       XONLINETASK_HANDLE *task)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    XoStatsRequest *request = 0;
    DWORD size = 0;
    DWORD i, j;
    const XONLINE_STAT_SPEC *current = specs;
    for (i = 0; i < count; i++, current++) {
        size += sizeof(XoStatsSetSpec);
        for (j = 0; j < current->dwNumStats; j++) {
            size += sizeof(XoStatHead) +
                    xo_stat_type_sizes[current->pStats[j].type];
        }
    }
    HRESULT hr = stats_request_create(XO_STATS_SET, size, SET_REPLY_SIZE, event,
                                      &request);
    if (hr < 0) {
        goto done;
    }
    DWORD offset = 0;
    for (i = 0; i < count; i++) {
        const XONLINE_STAT_SPEC *spec = &specs[i];
        XoStatsSetSpec *head = (XoStatsSetSpec *)(request->data + offset);
        head->title_id = title_id;
        head->user = spec->xuidUser.qwUserID;
        // @bug logic: the answer is dropped, so the statistics of a user who
        // isn't logged on go out too
        user_is_logged_on(head->user);
        head->leaderboard = spec->dwLeaderBoardID;
        head->count = spec->dwNumStats;
        offset += sizeof(XoStatsSetSpec);
        for (j = 0; j < spec->dwNumStats; j++) {
            XoStatHead *entry = (XoStatHead *)(request->data + offset);
            entry->id = spec->pStats[j].wID;
            entry->type = (BYTE)spec->pStats[j].type;
            offset += sizeof(XoStatHead);
            const XONLINE_STAT *stat = &spec->pStats[j];
            if (stat->wID == XONLINE_STAT_NICKNAME) {
                if (stat->type == XONLINE_STAT_LPCWSTR) {
                    // @bug memory: xo_stat_type_sizes reserves one text field
                    // for the nickname. a longer name can exceed the request
                    // buffer. the byte count wraps at 256
                    DWORD bytes = wcslen(stat->pwszData) * sizeof(WCHAR);
                    request->data[offset] = (BYTE)bytes;
                    offset++;
                    memcpy(request->data + offset, stat->pwszData, bytes);
                    offset += bytes;
                }
            } else {
                // @bug memory: a text other than the nickname sends the
                // statistic's own bytes, pointer first, and those past it
                memcpy(request->data + offset, &stat->lValue,
                       xo_stat_type_sizes[stat->type]);
                offset += xo_stat_type_sizes[stat->type];
            }
        }
    }
    request->buffer_size = SET_REPLY_SIZE;
    request->data_size = offset;
    *task = &request->context;
    request = 0;
done:
    if (request != 0) {
        task_close(&request->context);
    }
    return hr;
}

// the bytes that an enumeration's buffers have over what they hold
#define ENUMERATE_SPARE 0x100
// reply bytes per row before adding the statistics
#define ROW_ROOM (sizeof(XoStatsReplyRow) + GAMERTAG_LIMIT + NICKNAME_LIMIT)
// bytes per statistic. ID STAT_FFFB uses STAT_FFFB_ROOM instead
#define STAT_ROOM (sizeof(XoStatHead) + sizeof(ULONGLONG))
#define STAT_FFFB 0xfffb
#define STAT_FFFB_ROOM 0x304

HRESULT CXo::stats_enumerate(const XUID *user, DWORD rank, DWORD rows,
                             DWORD leaderboard, DWORD stat_count,
                             const WORD *stat_ids, void *event,
                             XONLINETASK_HANDLE *task)
{
    // @hack spelling: request is set to 0 before the test of this, though it
    // can be set after
    XoStatsRequest *request = 0;
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    DWORD request_size = stat_count * sizeof(WORD) +
                         offsetof(XoStatsEnumerateRequest, stat_ids) +
                         ENUMERATE_SPARE;
    DWORD result_size = ROW_ROOM;
    for (DWORD i = 0; i < stat_count; i++) {
        if (stat_ids[i] == STAT_FFFB) {
            result_size += STAT_FFFB_ROOM;
        } else {
            result_size += STAT_ROOM;
        }
    }
    result_size =
        result_size * rows + sizeof(XoStatsEnumerateHeader) + ENUMERATE_SPARE;
    HRESULT hr = stats_request_create(XO_STATS_ENUMERATE, request_size,
                                      result_size, event, &request);
    if (hr >= 0) {
        request->stat_count = stat_count;
        XoStatsEnumerateRequest *body =
            (XoStatsEnumerateRequest *)request->data;
        body->title_id = title_id;
        body->leaderboard = leaderboard;
        if (user != 0) {
            body->start = user->qwUserID;
            body->by_user = TRUE;
        } else {
            body->start = rank;
            body->by_user = FALSE;
        }
        body->rows = rows;
        body->stat_count = stat_count;
        memcpy(((XoStatsEnumerateRequest *)request->data)->stat_ids, stat_ids,
               stat_count * sizeof(WORD));
        request->buffer_size = result_size;
        request->data_size = stat_count * sizeof(WORD) +
                             offsetof(XoStatsEnumerateRequest, stat_ids);
        *task = &request->context;
        request = 0;
    }
    if (request != 0) {
        task_close(&request->context);
    }
    return hr;
}
