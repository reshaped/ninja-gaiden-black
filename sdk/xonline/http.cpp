// code that GET and POST share: request heads, the request throttle for each
// service, and the state sequence, connect and cleanup of a request

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xnet/addr.h"
#include "xnet/sock/socket.h"
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/io_task.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/http/text.inc"

#define SERVICE_IDS 21 // service IDs run from 0 to 20

#define HTTP_DATE_SIZE 40 // the buffer http_date_format asks for

// estimated header bytes shared by GET and POST
#define CONTENT_TYPE_LINE_SIZE 0x1d
#define HEAD_END_SIZE 3 // blank line and terminating zero
// extra bytes requested for a retry if the estimate was too small
#define HEAD_SPARE 100
// SDK build number sent in the User-Agent header
#define LIBRARY_BUILD 5849

// throttle record for one request
struct XoHttpSlot {
    DWORD time; // time recorded by GetTickCount
    DWORD wait; // delay imposed by the throttle in ms
    // a later request can preempt this task. the first request of each kind
    // stores null here. releasing a request clears the pointer
    XoHttpTask *http;
};

// request history retained per limit
#define LIMIT_SLOTS 8

// throttle one request kind per service. flags determine how to handle requests
// that arrive less than delay ms apart. response headers can change both delay
// and flags
struct XoHttpLimit {
    DWORD flags; // LIMIT_ bits
    DWORD delay; // in ms, or 0 for none
    // the next request number also selects the slot via count % LIMIT_SLOTS
    DWORD count;
    XoHttpSlot slots[LIMIT_SLOTS];
};

// without LIMIT_WAIT, LIMIT_REFUSE or LIMIT_PREEMPT, an early request runs
// immediately. LIMIT_WAIT measures the delay from the end of the previous wait
// and holds an early request for the remaining time
#define LIMIT_WAIT 0x1
// reject early requests with XONLINE_E_TASK_THROTTLED. LIMIT_WAIT still records
// the rejected request and its delay. LIMIT_PREEMPT has no effect
#define LIMIT_REFUSE 0x2
// delay the new request for the remaining interval. mark the preceding task
// XO_HTTP_PREEMPTED if its slot still points to it
#define LIMIT_PREEMPT 0x4
// includes two unused bits above the LIMIT_ flags
#define LIMIT_FLAGS_MASK 0x1f

// a service's limits, one for each kind of request
struct XoHttpServiceLimits {
    DWORD count;
    XoHttpLimit *limits;
};

// service version sent in the User-Agent header
struct XoHttpVersion {
    WORD minor;
    WORD major;
};

// the limits of services 1 to 19, one for each kind of a service's requests
XoHttpLimit xo_http_service_1_kinds[5] = {
#include "xonline/http/xo_http_service_1_kinds.inc"
};

XoHttpServiceLimits xo_http_service_1_limits = {
#include "xonline/http/xo_http_service_1_limits.inc"
};

XoHttpLimit xo_http_service_2_kinds[2] = {
#include "xonline/http/xo_http_service_2_kinds.inc"
};

XoHttpServiceLimits xo_http_service_2_limits = {
#include "xonline/http/xo_http_service_2_limits.inc"
};

XoHttpLimit xo_http_service_3_kinds[1] = {
#include "xonline/http/xo_http_service_3_kinds.inc"
};

XoHttpServiceLimits xo_http_service_3_limits = {
#include "xonline/http/xo_http_service_3_limits.inc"
};

XoHttpLimit xo_http_service_4_kinds[2] = {
#include "xonline/http/xo_http_service_4_kinds.inc"
};

XoHttpServiceLimits xo_http_service_4_limits = {
#include "xonline/http/xo_http_service_4_limits.inc"
};

XoHttpLimit xo_http_service_5_kinds[1] = {
#include "xonline/http/xo_http_service_5_kinds.inc"
};

XoHttpServiceLimits xo_http_service_5_limits = {
#include "xonline/http/xo_http_service_5_limits.inc"
};

XoHttpLimit xo_http_service_6_kinds[3] = {
#include "xonline/http/xo_http_service_6_kinds.inc"
};

XoHttpServiceLimits xo_http_service_6_limits = {
#include "xonline/http/xo_http_service_6_limits.inc"
};

XoHttpLimit xo_http_service_7_kinds[8] = {
#include "xonline/http/xo_http_service_7_kinds.inc"
};

XoHttpServiceLimits xo_http_service_7_limits = {
#include "xonline/http/xo_http_service_7_limits.inc"
};

XoHttpLimit xo_http_service_8_kinds[1] = {
#include "xonline/http/xo_http_service_8_kinds.inc"
};

XoHttpServiceLimits xo_http_service_8_limits = {
#include "xonline/http/xo_http_service_8_limits.inc"
};

XoHttpLimit xo_http_service_9_kinds[1] = {
#include "xonline/http/xo_http_service_9_kinds.inc"
};

XoHttpServiceLimits xo_http_service_9_limits = {
#include "xonline/http/xo_http_service_9_limits.inc"
};

XoHttpLimit xo_http_service_10_kinds[1] = {
#include "xonline/http/xo_http_service_10_kinds.inc"
};

XoHttpServiceLimits xo_http_service_10_limits = {
#include "xonline/http/xo_http_service_10_limits.inc"
};

XoHttpLimit xo_http_service_11_kinds[1] = {
#include "xonline/http/xo_http_service_11_kinds.inc"
};

XoHttpServiceLimits xo_http_service_11_limits = {
#include "xonline/http/xo_http_service_11_limits.inc"
};

XoHttpLimit xo_http_service_12_kinds[2] = {
#include "xonline/http/xo_http_service_12_kinds.inc"
};

XoHttpServiceLimits xo_http_service_12_limits = {
#include "xonline/http/xo_http_service_12_limits.inc"
};

XoHttpLimit xo_http_service_13_kinds[8] = {
#include "xonline/http/xo_http_service_13_kinds.inc"
};

XoHttpServiceLimits xo_http_service_13_limits = {
#include "xonline/http/xo_http_service_13_limits.inc"
};

XoHttpLimit xo_http_service_14_kinds[2] = {
#include "xonline/http/xo_http_service_14_kinds.inc"
};

XoHttpServiceLimits xo_http_service_14_limits = {
#include "xonline/http/xo_http_service_14_limits.inc"
};

XoHttpLimit xo_http_service_15_kinds[1] = {
#include "xonline/http/xo_http_service_15_kinds.inc"
};

XoHttpServiceLimits xo_http_service_15_limits = {
#include "xonline/http/xo_http_service_15_limits.inc"
};

XoHttpLimit xo_http_service_16_kinds[4] = {
#include "xonline/http/xo_http_service_16_kinds.inc"
};

XoHttpServiceLimits xo_http_service_16_limits = {
#include "xonline/http/xo_http_service_16_limits.inc"
};

XoHttpLimit xo_http_service_17_kinds[1] = {
#include "xonline/http/xo_http_service_17_kinds.inc"
};

XoHttpServiceLimits xo_http_service_17_limits = {
#include "xonline/http/xo_http_service_17_limits.inc"
};

XoHttpLimit xo_http_service_18_kinds[3] = {
#include "xonline/http/xo_http_service_18_kinds.inc"
};

XoHttpServiceLimits xo_http_service_18_limits = {
#include "xonline/http/xo_http_service_18_limits.inc"
};

XoHttpLimit xo_http_service_19_kinds[6] = {
#include "xonline/http/xo_http_service_19_kinds.inc"
};

XoHttpServiceLimits xo_http_service_19_limits = {
#include "xonline/http/xo_http_service_19_limits.inc"
};

XoHttpServiceLimits xo_http_service_20_limits; // none

// each service's limits, by its id less 1
XoHttpServiceLimits *xo_http_service_limits[SERVICE_IDS - 1] = {
#include "xonline/http/xo_http_service_limits.inc"
};

#define YEAR_MONTHS 12
#define WEEK_DAYS 7
#define NAME_LETTERS 3

// the months' names, by wMonth from 1, as an HTTP date writes them
extern const char xo_http_months[YEAR_MONTHS + 1][NAME_LETTERS + 1] = {
#include "xonline/http/xo_http_months.inc"
};

// the days' names, by wDayOfWeek
extern const char xo_http_days[WEEK_DAYS][NAME_LETTERS + 1] = {
#include "xonline/http/xo_http_days.inc"
};

// each service's version, by its id
extern const XoHttpVersion xo_http_versions[SERVICE_IDS] = {
#include "xonline/http/xo_http_versions.inc"
};

int __cdecl xo_snprintf(char *buffer, DWORD size, const char *format, ...)
{
    if (size > 0) {
        va_list args;
        va_start(args, format);
        int length = _vsnprintf(buffer, size, format, args);
        va_end(args);
        if (length != size) {
            return length;
        }
    }
    return -1;
}

HRESULT CXo::http_date_format(char *buffer, DWORD *size, const FILETIME *time)
{
    if (*size < HTTP_DATE_SIZE) {
        *size = HTTP_DATE_SIZE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    SYSTEMTIME fields;
    FileTimeToSystemTime(time, &fields);
    int length = xo_snprintf(buffer, *size, HTTP_DATE_FORMAT_TEXT,
                             xo_http_days[fields.wDayOfWeek], fields.wDay,
                             xo_http_months[fields.wMonth], fields.wYear,
                             fields.wHour, fields.wMinute, fields.wSecond);
    if (length < 0) {
        *size = HTTP_DATE_SIZE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    *size = length;
    return S_OK;
}

// the length of an HTTP date, as in Sun, 06 Nov 1994 08:49:37 GMT
#define HTTP_DATE_LENGTH 29

BOOL CXo::http_date_parse(const char *text, FILETIME *time)
{
    if (strlen(text) != HTTP_DATE_LENGTH) {
        return FALSE;
    }
    char date[HTTP_DATE_LENGTH + 1];
    lstrcpynA(date, text, sizeof(date));
    if (date[3] != ',' || date[4] != ' ' || date[11] != ' ' ||
        date[16] != ' ' || date[19] != ':' || date[22] != ':' ||
        date[25] != ' ' || date[26] != 'G' || date[27] != 'M' ||
        date[28] != 'T') {
        return FALSE;
    }
    SYSTEMTIME fields;
    memset(&fields, 0, sizeof(fields));
    date[7] = 0;
    date[16] = 0;
    date[19] = 0;
    date[22] = 0;
    date[25] = 0;
    WORD i;
    for (i = 0; i < WEEK_DAYS; i++) {
        if (memcmp(xo_http_days[i], date, NAME_LETTERS) == 0) {
            break;
        }
    }
    if (i == WEEK_DAYS) {
        return FALSE;
    }
    fields.wDayOfWeek = i;
    fields.wDay = (WORD)atol(&date[5]);
    if (fields.wDay == 0) {
        return FALSE;
    }
    for (i = 1; i < YEAR_MONTHS + 1; i++) {
        if (memcmp(xo_http_months[i], &date[8], NAME_LETTERS) == 0) {
            break;
        }
    }
    if (i == YEAR_MONTHS + 1) {
        return FALSE;
    }
    fields.wMonth = i;
    fields.wYear = (WORD)atol(&date[12]);
    fields.wHour = (WORD)atol(&date[17]);
    fields.wMinute = (WORD)atol(&date[20]);
    fields.wSecond = (WORD)atol(&date[23]);
    return SystemTimeToFileTime(&fields, time) == TRUE;
}

// estimated GET request line and User-Agent size, excluding the path
#define GET_START_SIZE 0x34
#define HOST_LINE_SIZE 0x17
// the If-Range and Range lines, less the date and the range's start
#define RANGE_LINES_SIZE 0x20
#define RANGE_START_SIZE 12 // 11 digits and a zero

HRESULT CXo::http_get_format(DWORD service, const char *path, DWORD host,
                             char *buffer, DWORD *size, const void *headers,
                             DWORD headers_size, const FILETIME *if_range,
                             ULONGLONG range_start, DWORD flags)
{
    char date[HTTP_DATE_SIZE];
    DWORD date_size;
    if (if_range != 0) {
        date_size = sizeof(date);
        http_date_format(date, &date_size, if_range);
    }
    DWORD needed = strlen(path) + GET_START_SIZE;
    if (!(flags & XO_HTTP_GET_NO_CONTENT_TYPE)) {
        needed += CONTENT_TYPE_LINE_SIZE;
    }
    if (!(flags & XO_HTTP_GET_NO_HOST)) {
        needed += HOST_LINE_SIZE;
    }
    if (headers != 0) {
        needed += headers_size;
    }
    // @bug memory: a range_start of RANGE_START_SIZE digits or more leaves
    // start with no zero, and the Range line reads past it. no GET of the game
    // has an if_range
    char start[RANGE_START_SIZE];
    if (if_range != 0) {
        needed += xo_snprintf(start, sizeof(start), RANGE_START_FORMAT_TEXT,
                              range_start) +
                  date_size + RANGE_LINES_SIZE;
    }
    needed += HEAD_END_SIZE;
    if (*size < needed) {
        *size = needed;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    DWORD left = *size;
    // @bug memory: XO_HTTP_SERVICE_NONE, which UPnP's GET has, indexes the 4
    // bytes before xo_http_versions, and the head gives them as the version
    const XoHttpVersion *version = &xo_http_versions[service];
    WORD major = version->major;
    WORD minor = version->minor;
    int length =
        xo_snprintf(buffer, left,
                    (flags & XO_HTTP_GET_HTTP10) ? GET_HTTP10_START_TEXT
                                                 : GET_HTTP11_START_TEXT,
                    path, service, major, minor, LIBRARY_BUILD);
    if (length < 0) {
        *size = needed + HEAD_SPARE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    left -= length;
    char *p = buffer + length;
    if (!(flags & XO_HTTP_GET_NO_CONTENT_TYPE)) {
        length = xo_snprintf(p, left, CONTENT_TYPE_FORMAT_TEXT, service);
        if (length < 0) {
            *size = needed + HEAD_SPARE;
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        }
        left -= length;
        p += length;
    }
    if (!(flags & XO_HTTP_GET_NO_HOST)) {
        const BYTE *octets = (const BYTE *)&host;
        length = xo_snprintf(p, left, HOST_FORMAT_TEXT, octets[0], octets[1],
                             octets[2], octets[3]);
        if (length < 0) {
            *size = needed + HEAD_SPARE;
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        }
        left -= length;
        p += length;
    }
    if (if_range != 0) {
        length = xo_snprintf(p, left, IF_RANGE_FORMAT_TEXT, date);
        if (length < 0) {
            *size = needed + HEAD_SPARE;
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        }
        left -= length;
        p += length;
        length = xo_snprintf(p, left, RANGE_FORMAT_TEXT, start);
        if (length < 0) {
            *size = needed + HEAD_SPARE;
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        }
        left -= length;
        p += length;
    }
    if (headers != 0) {
        memmove(p, headers, headers_size);
        p += headers_size;
    }
    length = xo_snprintf(p, left, HEAD_END_TEXT);
    if (length < 0) {
        *size = needed + HEAD_SPARE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    *size = p - buffer + length;
    return S_OK;
}

// estimated POST request line and User-Agent size, excluding the path
#define POST_START_SIZE 0x35
#define CONTENT_LENGTH_LINE_SIZE 0x24

HRESULT CXo::http_post_format(DWORD service, const char *path, DWORD host,
                              char *buffer, DWORD *size, const void *headers,
                              DWORD headers_size, ULONGLONG content_length,
                              DWORD flags)
{
    char *p = buffer;
    DWORD needed = strlen(path) + POST_START_SIZE;
    if (!(flags & XO_HTTP_POST_NO_CONTENT_TYPE)) {
        needed += CONTENT_TYPE_LINE_SIZE;
    }
    if (headers != 0) {
        needed += headers_size;
    }
    needed += CONTENT_LENGTH_LINE_SIZE + HEAD_END_SIZE;
    DWORD left = *size;
    if (left < needed) {
        *size = needed;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    // @bug memory: XO_HTTP_SERVICE_NONE, which UPnP's POSTs have, indexes the
    // 4 bytes before xo_http_versions, as in http_get_format
    const XoHttpVersion *version = &xo_http_versions[service];
    WORD major = version->major;
    WORD minor = version->minor;
    int length =
        xo_snprintf(p, left,
                    (flags & XO_HTTP_POST_HTTP11) ? POST_HTTP11_START_TEXT
                                                  : POST_HTTP10_START_TEXT,
                    path, service, major, minor, LIBRARY_BUILD);
    if (length < 0) {
        *size = needed + HEAD_SPARE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    left -= length;
    p += length;
    if (!(flags & XO_HTTP_POST_NO_CONTENT_TYPE)) {
        length = xo_snprintf(p, left, CONTENT_TYPE_FORMAT_TEXT, service);
        if (length < 0) {
            *size = needed + HEAD_SPARE;
            return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
        }
        left -= length;
        p += length;
    }
    length = xo_snprintf(p, left, CONTENT_LENGTH_FORMAT_TEXT, content_length);
    if (length < 0) {
        *size = needed + HEAD_SPARE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    left -= length;
    p += length;
    if (headers != 0) {
        memmove(p, headers, headers_size);
        p += headers_size;
    }
    length = xo_snprintf(p, left, HEAD_END_TEXT);
    if (length < 0) {
        *size = needed + HEAD_SPARE;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    *size = p - buffer + length;
    return S_OK;
}

HRESULT CXo::http_throttle_acquire(DWORD service, DWORD kind, XoHttpTask *http,
                                   DWORD size, DWORD unused, DWORD *delay,
                                   DWORD *number)
{
    HRESULT hr = S_OK;
    DWORD wait = 0;
    DWORD given = 0;
    if (service != 0 && service != XO_HTTP_SERVICE_NONE) {
        XoHttpServiceLimits *limits = xo_http_service_limits[service - 1];
        if (kind < limits->count) {
            XoHttpLimit *limit = &limits->limits[kind];
            DWORD index = limit->count % LIMIT_SLOTS;
            DWORD now = GetTickCount();
            if (limit->count > 0) {
                if (limit->delay > 0) {
                    XoHttpSlot *last = &limit->slots[(index - 1) % LIMIT_SLOTS];
                    DWORD until = last->time + limit->delay;
                    if (limit->flags & LIMIT_WAIT) {
                        until += last->wait;
                    }
                    int left = until - now;
                    // @hack spelling: goto record skips the flag tests.
                    // wrapping those tests in if (left > 0) removes the goto
                    if (left <= 0) {
                        goto record;
                    }
                    if (limit->flags & LIMIT_REFUSE) {
                        hr = XONLINE_E_TASK_THROTTLED;
                        if (!(limit->flags & LIMIT_WAIT)) {
                            goto done;
                        }
                        wait = left;
                    } else if (limit->flags & LIMIT_PREEMPT) {
                        wait = left;
                        XoHttpTask *previous = last->http;
                        if (previous != 0 &&
                            !(previous->flags & XO_HTTP_PREEMPTED)) {
                            previous->flags |= XO_HTTP_PREEMPTED;
                            SetEvent(previous->context.event);
                        }
                    } else if (limit->flags & LIMIT_WAIT) {
                        wait = left;
                    }
                }
            } else {
                http = 0;
            }
        record:
            given = limit->count++;
            XoHttpSlot *slot = &limit->slots[index];
            slot->time = now;
            slot->wait = wait;
            slot->http = http;
        }
    }
done:
    *delay = wait;
    *number = given;
    return hr;
}

void CXo::http_throttle_release(DWORD service, DWORD kind, DWORD number,
                                XoHttpTask *http, BOOL started)
{
    if (service != 0 && service != XO_HTTP_SERVICE_NONE) {
        XoHttpServiceLimits *limits = xo_http_service_limits[service - 1];
        if (kind < limits->count) {
            XoHttpLimit *limit = &limits->limits[kind];
            // request zero stores no task pointer. each slot is reused after
            // LIMIT_SLOTS more requests of the same kind for this service
            // @hack redundant: count <= LIMIT_SLOTS, which implies count -
            // number <= LIMIT_SLOTS for every number acquire gives
            if (number != 0 && (limit->count <= LIMIT_SLOTS ||
                                limit->count - number <= LIMIT_SLOTS)) {
                // @hack redundant: GetTickCount, whose result nothing reads
                GetTickCount();
                limit->slots[number % LIMIT_SLOTS].http = 0;
            }
        }
    }
}

// the longest delay a response may give a kind's limit, in ms: an hour
#define DELAY_MOST 3600000

BOOL CXo::http_header_parse(char *line, XoHttpTask *http)
{
    char *p = line;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p == 0 || (*p == '\r' && p[1] == '\n')) {
        return TRUE;
    }
    if (_strnicmp(p, CONTENT_LENGTH_HEADER_TEXT,
                  sizeof(CONTENT_LENGTH_HEADER_TEXT) - 1) == 0) {
        p += sizeof(CONTENT_LENGTH_HEADER_TEXT) - 1;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        http->content_length = _atoi64(p);
        http->flags &= ~XO_HTTP_NO_LENGTH;
    } else if (_strnicmp(p, LAST_MODIFIED_HEADER_TEXT,
                         sizeof(LAST_MODIFIED_HEADER_TEXT) - 1) == 0) {
        p += sizeof(LAST_MODIFIED_HEADER_TEXT) - 1;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        http_date_parse(p, &http->last_modified);
    } else if (_strnicmp(p, DATE_HEADER_TEXT, sizeof(DATE_HEADER_TEXT) - 1) ==
               0) {
        p += sizeof(DATE_HEADER_TEXT) - 1;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        http_date_parse(p, &http->date);
    } else if (_strnicmp(p, SERVER_ERROR_HEADER_TEXT,
                         sizeof(SERVER_ERROR_HEADER_TEXT) - 1) == 0) {
        while (*p != ' ' && *p != 0) {
            p++;
        }
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        ULONGLONG error;
        // @bug uninitialized: if hex_parse fails, http->error receives the
        // uninitialized local variable error
        hex_parse(p, strlen(p), &error);
        http->error = error;
    } else if (_strnicmp(p, LIMIT_DELAY_HEADER_TEXT,
                         sizeof(LIMIT_DELAY_HEADER_TEXT) - 1) == 0) {
        p += sizeof(LIMIT_DELAY_HEADER_TEXT) - 1;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        int delay = atoi(p);
        if (delay >= 0 && delay <= DELAY_MOST) {
            DWORD service = http->service.dwServiceID;
            if (service < SERVICE_IDS && service != 0 &&
                http->throttle_kind <
                    xo_http_service_limits[service - 1]->count) {
                xo_http_service_limits[service - 1]
                    ->limits[http->throttle_kind]
                    .delay = delay;
            }
        }
    } else if (_strnicmp(p, LIMIT_FLAGS_HEADER_TEXT,
                         sizeof(LIMIT_FLAGS_HEADER_TEXT) - 1) == 0) {
        p += sizeof(LIMIT_FLAGS_HEADER_TEXT) - 1;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        ULONGLONG flags;
        // @bug uninitialized: if hex_parse fails, the limit can use the
        // uninitialized local variable flags
        hex_parse(p, strlen(p), &flags);
        // @bug logic: flags are accepted only if at least one bit falls outside
        // LIMIT_FLAGS_MASK. the stored value includes those extra bits, so the
        // response cannot set just the LIMIT_ bits
        if ((DWORD)flags & ~LIMIT_FLAGS_MASK) {
            DWORD service = http->service.dwServiceID;
            if (service < SERVICE_IDS && service != 0 &&
                http->throttle_kind <
                    xo_http_service_limits[service - 1]->count) {
                xo_http_service_limits[service - 1]
                    ->limits[http->throttle_kind]
                    .flags = flags;
            }
        }
    } else if (_strnicmp(p, STATUS_LINE_START_TEXT,
                         sizeof(STATUS_LINE_START_TEXT) - 1) == 0) {
        while (*p != ' ' && *p != 0) {
            p++;
        }
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        int i = 0;
        while (p[i] != ' ' && p[i] != 0) {
            i++;
        }
        p[i] = 0;
        http->status = atoi(p);
        if (http->status >= XO_HTTP_STATUS_FIRST_ERROR) {
            http->error = HRESULT_FROM_WIN32(ERROR_SERVICE_SPECIFIC_ERROR);
        }
    }
    return FALSE;
}

HRESULT CXo::http_receive(XoHttpTask *http, DWORD count, BOOL *done)
{
    HRESULT hr = S_OK;
    *done = FALSE;
    if (http->receive_flags & XO_HTTP_READING) {
        char *p = http->buffer;
        char *line = http->buffer;
        DWORD length = http->buffered + count;
        if (http->receive_flags & XO_HTTP_READING_BODY) {
            DWORD part = length;
            if (part > http->receive_body_size - http->receive_body_used) {
                part = http->receive_body_size - http->receive_body_used;
            }
            memcpy(http->receive_body + http->receive_body_used, p, part);
            http->receive_body_used += part;
            http->content_length -= part;
            length -= part;
            memcpy(http->buffer, p + part, length);
            http->buffered = length;
            if (http->receive_body_size == http->receive_body_used) {
                http->receive_flags &= ~XO_HTTP_READING_BODY;
                *done = TRUE;
            }
        } else {
            while (length > 1 && (http->receive_flags & XO_HTTP_READING)) {
                if (p[0] == '\r' && p[1] == '\n') {
                    *p++ = 0;
                    *p++ = 0;
                    length -= 2;
                    if (http_header_parse(line, http)) {
                        http->receive_flags &= ~XO_HTTP_READING_HEAD;
                        if (http->flags & XO_HTTP_RECEIVE_BODY) {
                            DWORD part = length;
                            if (part < http->receive_body_size) {
                                if (http->content_length >=
                                    http->receive_body_size) {
                                    http->receive_flags |= XO_HTTP_READING_BODY;
                                } else {
                                    if (http->error >= 0) {
                                        http->error = HRESULT_FROM_WIN32(
                                            ERROR_INVALID_DATA);
                                    }
                                    hr = http->error;
                                    goto done;
                                }
                            } else {
                                part = http->receive_body_size;
                                *done = TRUE;
                            }
                            memcpy(http->receive_body, p, part);
                            http->content_length -= part;
                            http->receive_body_used = part;
                            length -= part;
                            p += part;
                        } else {
                            *done = TRUE;
                        }
                        memmove(http->buffer, p, length);
                        http->buffered = length;
                        break;
                    }
                    line = p;
                } else {
                    p++;
                    length--;
                }
            }
            // @bug logic: a partial body prefix is already in receive_body.
            // this move retains both the last two header zeros and the same
            // prefix in buffer. the next receive copies them into receive_body
            // again. the game never sets XO_HTTP_RECEIVE_BODY
            if (http->receive_flags & XO_HTTP_READING) {
                http->buffered = length + (p - line);
                memmove(http->buffer, line, http->buffered);
            }
        }
    }
done:
    return hr;
}

HRESULT CXo::http_event_get(XoHttpTask *http, void **event)
{
    if (http->context.event == 0) {
        http->context.event = CreateEventA(0, FALSE, FALSE, 0);
        if (http->context.event == 0) {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        http->flags |= XO_HTTP_OWN_EVENT;
    }
    if (event != 0) {
        *event = http->context.event;
    }
    return S_OK;
}

HRESULT CXo::http_states_run(XoHttpTask *http, const XoHttpState *states,
                             DWORD done)
{
    HRESULT hr = S_OK;
    DWORD previous = http->state;
    if (http->state < done) {
        if (http->flags & XO_HTTP_PREEMPTED) {
            hr = XONLINE_E_TASK_ABORTED_BY_DUPLICATE;
            goto signal;
        }
        hr = (this->*states[http->state])(http);
    } else if (http->state != done) {
        http->state = done;
        http->result = E_NOTIMPL;
    }
    if (http->state == done) {
        xnet_event_timer_set(&http->timer, 0, INFINITE);
        if (http->result >= 0) {
            if (http->error != S_OK) {
                http->result = http->error;
            } else {
                http->result = XONLINETASK_S_SUCCESS;
            }
        }
        hr = http->result;
    } else {
        if (http->state != previous) {
            http->start_time = GetTickCount();
            if (http->context.event != 0 && http->timeout != 0) {
                xnet_event_timer_set(&http->timer, http->context.event,
                                     http->timeout);
            }
        }
        if (http->timeout != 0 &&
            GetTickCount() - http->start_time >= http->timeout) {
            http->state = done;
            http->result = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            hr = http->result;
        }
    }
signal:
    if (http->context.event != 0 && !(http->flags & XO_HTTP_IO_STARTED)) {
        SetEvent(http->context.event);
    } else {
        http->flags &= ~XO_HTTP_IO_STARTED;
    }
    return hr;
}

HRESULT CXo::http_address(const XONLINE_SERVICE_INFO *from, sockaddr_in *to)
{
    memset(to, 0, sizeof(*to));
    to->sin_family = AF_INET;
    to->sin_port = HTONS(from->wServicePort);
    to->sin_addr.s_addr = from->serviceIP;
    return S_OK;
}

HRESULT CXo::http_connect(XoHttpTask *http)
{
    sockaddr_in address;
    XoSocketTask *task = &http->socket_task;
    HRESULT hr = http_address(&http->service, &address);
    if (hr < 0) {
        return hr;
    }
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    if (http->flags & XO_HTTP_INSECURE) {
        setsockopt(s, SOL_SOCKET, SO_XNET_INSECURE, (const char *)this,
                   sizeof(DWORD));
    }
    socket_task_connect_init(s, http->context.event, task);
    return socket_task_connect(&address, task);
}

void CXo::http_cleanup(XoHttpTask *http)
{
    xnet_event_timer_set(&http->timer, 0, INFINITE);
    if (http->socket_task.socket != INVALID_SOCKET &&
        http->socket_task.socket != 0) {
        closesocket(http->socket_task.socket);
        http->socket_task.socket = INVALID_SOCKET;
    }
    if (http->file != INVALID_HANDLE_VALUE && http->file != 0 &&
        !(http->flags & XO_HTTP_KEEP_FILE)) {
        CloseHandle(http->file);
        http->file = INVALID_HANDLE_VALUE;
    }
    // @hack spelling: both arms release the throttle. one release before the
    // XO_HTTP_GET test covers both
    if (http->flags & XO_HTTP_GET) {
        if (http->flags & XO_HTTP_THROTTLED) {
            http_throttle_end(http);
            http->flags &= ~XO_HTTP_THROTTLED;
        }
        if (http->get.on_close != 0) {
            (this->*http->get.on_close)(http);
        }
    } else {
        if (http->flags & XO_HTTP_THROTTLED) {
            http_throttle_end(http);
            http->flags &= ~XO_HTTP_THROTTLED;
        }
        if (http->post.on_close != 0) {
            (this->*http->post.on_close)(http);
        }
    }
    if (http->flags & XO_HTTP_OWN_EVENT) {
        CloseHandle(http->context.event);
        http->context.event = 0;
        http->flags &= ~XO_HTTP_OWN_EVENT;
    }
}

void CXo::http_close(XONLINETASK_HANDLE task)
{
    XoHttpTask *http = (XoHttpTask *)task;
    http_cleanup(http);
    if (http->from_heap) {
        heap_free(http);
    } else {
        mem_free_untagged(http);
    }
}
