// statistics upload sizing and unused library data

#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include "xonline/section.h"
#include "xonline/stats.h"
#include "xonline/stats_data/text.inc"

// the part after the name, in data of kind 1 and of kind 2
struct XoStatsDataKind1Part {
    BYTE unk_0[0x14];
    WORD length; // the bytes that follow the part
};
struct XoStatsDataKind2Part {
    BYTE unk_0[8];
    WORD length;
};

HRESULT __stdcall xo_stats_data_measure(const BYTE *data, DWORD *size)
{
    const XoStatsDataHeader *head = (const XoStatsDataHeader *)data;
    DWORD available = *size;
    DWORD needed = sizeof(XoStatsDataHeader);
    if (needed > available) {
        goto invalid;
    }
    needed += head->name_length;
    if (needed > available) {
        goto invalid;
    }
    switch (head->kind) {
    case 1: {
        const XoStatsDataKind1Part *part =
            (const XoStatsDataKind1Part *)(data + needed);
        needed += sizeof(XoStatsDataKind1Part);
        if (needed > available) {
            goto invalid;
        }
        needed += part->length;
        break;
    }
    case 2: {
        const XoStatsDataKind2Part *part =
            (const XoStatsDataKind2Part *)(data + needed);
        needed += sizeof(XoStatsDataKind2Part);
        if (needed > available) {
            goto invalid;
        }
        needed += part->length;
        break;
    }
    default:
        return ERROR_NOT_SUPPORTED;
    }
    // @hack redundant: a test that the next one covers
    if (needed > available) {
        goto invalid;
    }
    if (needed != available) {
        goto invalid;
    }
    // @hack redundant: a store of what *size holds already
    *size = needed;
    return S_OK;
invalid:
    *size = needed;
    return XO_E_STATS_UPLOAD_INVALID;
}

DWORD unread_418278 = {
#include "xonline/stats_data/unread_418278.inc"
};

DWORD unread_41827c = {
#include "xonline/stats_data/unread_41827c.inc"
};

const char *xo_string_vet_path = STRING_VET_PATH_TEXT;

const char *xo_string_get_path = STRING_GET_PATH_TEXT;

extern const char *const xo_title_data_directories[6] = {
    "",
    TITLE_DATA_DIRECTORY_1_TEXT,
    TITLE_DATA_DIRECTORY_2_TEXT,
    TITLE_DATA_DIRECTORY_3_TEXT,
    TITLE_DATA_DIRECTORY_4_TEXT,
    TITLE_DATA_DIRECTORY_5_TEXT,
};
