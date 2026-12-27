// MPEG-1 start code search

#include <stddef.h>
#include "sofdec/mpv/header.h"

int MPV_CheckDelim(const unsigned char *p)
{
    int code = *p;
    code = (code << 8) | *++p;
    code = (code << 8) | *++p;
    code = (code << 8) | *++p;
    if (code == MPV_PICTURE_START_CODE) {
        return MPV_DELIM_PICTURE;
    }
    if (code == MPV_FIRST_SLICE_CODE) {
        return MPV_DELIM_SLICE | MPV_DELIM_FIRST_SLICE;
    }
    if (code > MPV_FIRST_SLICE_CODE && code <= MPV_LAST_SLICE_CODE) {
        return MPV_DELIM_SLICE;
    }
    if (code == MPV_USER_DATA_START_CODE) {
        return MPV_DELIM_USER_DATA;
    }
    if (code == MPV_SEQUENCE_HEADER_CODE) {
        return MPV_DELIM_SEQUENCE;
    }
    if (code == MPV_EXTENSION_START_CODE) {
        return MPV_DELIM_EXTENSION;
    }
    if (code == MPV_SEQUENCE_END_CODE) {
        return MPV_DELIM_END;
    }
    if (code == MPV_GROUP_START_CODE) {
        return MPV_DELIM_GROUP;
    }
    return 0;
}

unsigned char *MPV_BsearchDelim(unsigned char *cursor, int size, int mask)
{
    // bytes matched in reverse order (xx 01 00 00). xx can be any byte
    int seen = 0;
    unsigned char *begin = cursor - size;
    unsigned char byte;
    while (begin < cursor) {
        byte = *--cursor;
        switch (seen) {
        case 0:
            seen = 1;
            break;
        case 1:
            if (byte == 1) {
                seen = 2;
            }
            break;
        case 2:
            if (byte == 0) {
                seen = 3;
            } else if (byte != 1) {
                seen = 1;
            }
            break;
        case 3:
            if (byte == 0) {
                if (MPV_CheckDelim(cursor) & mask) {
                    return cursor;
                }
                seen = 0;
            } else {
                seen = byte == 1 ? 2 : 1;
            }
            break;
        }
    }
    return NULL;
}

unsigned char *MPV_SearchDelim(unsigned char *data, int size, int mask)
{
    int seen = 0; // the bytes of 00 00 01 read so far
    unsigned char *end = data + size;
    unsigned char byte;
    while (data < end) {
        byte = *data++;
        switch (seen) {
        case 0:
            if (byte == 0) {
                seen = 1;
            }
            break;
        case 1:
            if (byte == 0) {
                seen = 2;
            } else {
                seen = 0;
            }
            break;
        case 2:
            if (byte == 1) {
                seen = 3;
            } else if (byte != 0) {
                seen = 0;
            }
            break;
        case 3:
            if (MPV_CheckDelim(data - MPV_START_CODE_BYTES) & mask) {
                return data - MPV_START_CODE_BYTES;
            }
            seen = 0;
            break;
        }
    }
    return NULL;
}
