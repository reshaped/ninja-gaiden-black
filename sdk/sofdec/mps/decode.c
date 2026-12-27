// MPEG pack, system and packet header parsing and field access

#include <stddef.h>
#include "sofdec/mps/mps.h"

// read fields high bit first from aligned 4-byte words. the caller supplies
// four locals. current holds the unread bits at the top and position counts the
// bits consumed in that word. next holds the following word and cursor points
// just past it
#define WORD_BYTES 4
#define BYTE_BITS 8
#define BYTE_SHIFT 3
#define AHEAD_BYTES 8 // the bytes of current and next

// read the word at cursor into word with the first byte highest
// @hack type: the first byte goes through a signed char cast, though it is an
// unsigned char. the three shifts below push the sign bits out, so the unsigned
// value works too
#define LOAD_WORD(word)                                                        \
    do {                                                                       \
        (word) = (signed char)*cursor++;                                       \
        (word) = (word) << BYTE_BITS | *cursor++;                              \
        (word) = (word) << BYTE_BITS | *cursor++;                              \
        (word) = (word) << BYTE_BITS | *cursor++;                              \
    } while (0)

// take the next n bits into v, for an n of 1 to 31
#define GET_BITS(v, n)                                                         \
    do {                                                                       \
        if (position >= 32 - (n)) {                                            \
            position -= 32 - (n);                                              \
            if (position != 0) {                                               \
                (v) = (current | next >> ((n) - position)) >> (32 - (n));      \
                current = next << position;                                    \
            } else {                                                           \
                (v) = current >> (32 - (n));                                   \
                current = next;                                                \
            }                                                                  \
            LOAD_WORD(next);                                                   \
        } else {                                                               \
            position += (n);                                                   \
            (v) = current >> (32 - (n));                                       \
            current <<= (n);                                                   \
        }                                                                      \
    } while (0)

// take the next 2 bits into v. they cross into next only from position 31, so
// both shifts of next are by 1
#define GET_TWO_BITS(v)                                                        \
    do {                                                                       \
        if (position >= 30) {                                                  \
            position -= 30;                                                    \
            if (position != 0) {                                               \
                (v) = (current | next >> 1) >> 30;                             \
                current = next << 1;                                           \
            } else {                                                           \
                (v) = current >> 30;                                           \
                current = next;                                                \
            }                                                                  \
            LOAD_WORD(next);                                                   \
        } else {                                                               \
            position += 2;                                                     \
            (v) = current >> 30;                                               \
            current <<= 2;                                                     \
        }                                                                      \
    } while (0)

// take the next bit into v
// @hack type: (int)current < 0 tests the sign to get the bit. current >> 31
// gives it directly
#define GET_BIT(v)                                                             \
    do {                                                                       \
        (v) = (int)current < 0;                                                \
        if (position == 31) {                                                  \
            position = 0;                                                      \
            current = next;                                                    \
            LOAD_WORD(next);                                                   \
        } else {                                                               \
            position++;                                                        \
            current <<= 1;                                                     \
        }                                                                      \
    } while (0)

// set v to the next n bits, for an n of 1 to 31, and leave them to read
#define PEEK_BITS(v, n)                                                        \
    do {                                                                       \
        (v) = current >> (32 - (n));                                           \
        if (position > 32 - (n)) {                                             \
            (v) |= next >> (64 - (n) - position);                              \
        }                                                                      \
    } while (0)

// pass the next n bits, for an n of 1 to 31
#define SKIP_BITS(n)                                                           \
    do {                                                                       \
        position += (n);                                                       \
        if (position >= 32) {                                                  \
            position -= 32;                                                    \
            current = next << position;                                        \
            LOAD_WORD(next);                                                   \
        } else {                                                               \
            current <<= (n);                                                   \
        }                                                                      \
    } while (0)

// start the bit reader at the byte skip bytes past data
#define START_READER(data, skip)                                               \
    do {                                                                       \
        cursor = (const unsigned char *)(((unsigned int)(data) + (skip)) &     \
                                         ~(WORD_BYTES - 1));                   \
        position = ((data) + (skip) - cursor) * BYTE_BITS;                     \
        LOAD_WORD(current);                                                    \
        current <<= position;                                                  \
        LOAD_WORD(next);                                                       \
    } while (0)

// the first byte that the reader has read no bit of
#define READ_END                                                               \
    (cursor - AHEAD_BYTES + ((position + BYTE_BITS - 1) >> BYTE_SHIFT))

// take a time stamp's three parts. MPEG splits its 33 bits 3, 15 and 15, and
// puts a marker bit after each part
#define GET_STAMP(high, middle, low)                                           \
    do {                                                                       \
        GET_BITS(high, 3);                                                     \
        SKIP_BITS(1);                                                          \
        GET_BITS(middle, 15);                                                  \
        SKIP_BITS(1);                                                          \
        GET_BITS(low, 15);                                                     \
        SKIP_BITS(1);                                                          \
    } while (0)

// @hack spelling: join the parts 15 bits at a time. the direct form is
// (unsigned __int64)high << 30 | middle << 15 | low
#define STAMP(high, middle, low)                                               \
    (((unsigned __int64)(high) << 15 | (middle)) << 15 | (low))

void mps_set_system_callback(MpsHandle *mps, MpsSystemFunc func, void *object)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return;
    }
    mps->system_func = func;
    mps->system_object = object;
}

void mps_set_unk_ec_f0(MpsHandle *mps, int unk_ec, int unk_f0)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return;
    }
    mps->unk_ec = unk_ec;
    mps->unk_f0 = unk_f0;
}

void mps_set_packet_callback(MpsHandle *mps, MpsPacketFunc func, void *object)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return;
    }
    mps->packet_func = func;
    mps->packet_object = object;
}

int MPS_DecHd(MpsHandle *mps, const unsigned char *data, int size, int *used,
              int *kinds)
{
    *used = 0;
    *kinds = 0;
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_DEC_HD);
    }
    return mps->decode(mps, data, size, used, kinds);
}

static void mps_decode_pack(MpsHandle *mps, const unsigned char *data,
                            int *used)
{
    const unsigned char *cursor;
    int position;
    unsigned int current;
    unsigned int next;
    unsigned int version; // 0 for MPEG-1, 1 for MPEG-2
    unsigned int high;
    unsigned int middle;
    unsigned int low;
    unsigned int mux_rate;
    START_READER(data, MPS_START_CODE_BYTES);
    GET_TWO_BITS(version);
    SKIP_BITS(2);
    GET_STAMP(high, middle, low);
    SKIP_BITS(1);
    GET_BITS(mux_rate, 22);
    mps->pack.scr = STAMP(high, middle, low);
    mps->pack.mpeg1 = version == 0;
    mps->pack.mux_rate = mux_rate;
    *used = MPS_PACK_BYTES;
}

static void mps_decode_system(MpsHandle *mps, const unsigned char *data,
                              int *used)
{
    const unsigned char *cursor;
    int position;
    unsigned int current;
    unsigned int next;
    unsigned int reserved_byte;
    unsigned int stream_id;
    unsigned int scale;
    unsigned int size_bound;
    const unsigned char *end;
    MpsSystemHeader header;
    START_READER(data, MPS_START_CODE_BYTES);
    GET_BITS(mps->last_system.length, 16);
    SKIP_BITS(1);
    GET_BITS(mps->last_system.rate_bound, 22);
    SKIP_BITS(1);
    GET_BITS(mps->last_system.audio_bound, 6);
    GET_BIT(mps->last_system.fixed);
    GET_BIT(mps->last_system.flags[MPS_FLAG_CSPS]);
    GET_BIT(mps->last_system.flags[MPS_FLAG_AUDIO_LOCK]);
    GET_BIT(mps->last_system.flags[MPS_FLAG_VIDEO_LOCK]);
    SKIP_BITS(1);
    GET_BITS(mps->last_system.video_bound, 5);
    GET_BITS(reserved_byte, 8);
    header.count = 0;
    // each stream entry opens with a stream id whose top bit is 1
    // @hack type: the loop tests the sign of current. current >> 31 reads
    // the same bit
    while ((int)current < 0) {
        GET_BITS(stream_id, 8);
        SKIP_BITS(2);
        GET_BIT(scale);
        GET_BITS(size_bound, 13);
        // @bug memory: nothing holds count below MPS_SYSTEM_STREAMS. more
        // entries are written past header.streams, over the stack
        header.streams[header.count].stream_id = stream_id;
        header.streams[header.count].buffer_bound_scale = scale;
        header.streams[header.count].buffer_size_bound = size_bound;
        header.count++;
    }
    end = READ_END;
    *used = end - data;
    // count a single stray byte before the packet as part of the system header
    if (MPSDEL_CheckDelim(end) == 0 &&
        MPSDEL_CheckDelim(end + 1) == MPS_PACKET) {
        (*used)++;
    }
    if (mps->system_func != NULL) {
        header.rate_bound = mps->last_system.rate_bound;
        header.audio_bound = mps->last_system.audio_bound;
        header.fixed = mps->last_system.fixed;
        header.csps = mps->last_system.flags[MPS_FLAG_CSPS];
        header.audio_lock = mps->last_system.flags[MPS_FLAG_AUDIO_LOCK];
        header.video_lock = mps->last_system.flags[MPS_FLAG_VIDEO_LOCK];
        header.video_bound = mps->last_system.video_bound;
        // @hack redundant: & 1 on the one bit that the shift leaves
        header.packet_rate_restriction = reserved_byte >> 7 & 1;
        header.reserved_bits = reserved_byte & 0x7f;
        mps->system_func(mps->system_object, &header);
    }
}

#define PREFIX_BYTES 3 // of the 0x000001 that opens a start code
#define STUFFING_BYTE 0xff // what pads a packet's header, after its length
// the 2 bits before the decoder's buffer size and its scale
#define BUFFER_CODE 1
// the 4 bits before a PTS alone, and before a PTS and a DTS
#define PTS_CODE 2
#define PTS_DTS_CODE 3
// buffer size in 128-byte units, or 1024-byte units with the scale bit set
#define BUFFER_UNIT_SHIFT 7
#define BUFFER_SCALE_SHIFT 3

static void mps_decode_packet(MpsHandle *mps, const unsigned char *data,
                              int *used, int length_bytes)
{
    MpsPacket *packet = &mps->packet;
    const unsigned char *cursor;
    int position;
    unsigned int current;
    unsigned int next;
    int stream_id;
    unsigned int bits;
    unsigned int scale;
    unsigned int buffer_size;
    unsigned int high;
    unsigned int middle;
    unsigned int low;
    int kind;
    int channel;
    int length_end; // the bytes to the end of the length field
    START_READER(data, PREFIX_BYTES);
    GET_BITS(stream_id, 8);
    packet->stream_id = stream_id;
    if (stream_id >= MPS_STREAM_VIDEO_FIRST &&
        stream_id <= MPS_STREAM_VIDEO_LAST) {
        kind = MPS_KIND_VIDEO;
        channel = stream_id - MPS_STREAM_VIDEO_FIRST;
    } else if (stream_id >= MPS_STREAM_AUDIO_FIRST &&
               stream_id <= MPS_STREAM_AUDIO_LAST) {
        kind = MPS_KIND_AUDIO;
        channel = stream_id - MPS_STREAM_AUDIO_FIRST;
    } else if (stream_id == MPS_STREAM_PRIVATE_1) {
        kind = MPS_KIND_PRIVATE;
        channel = 1;
    } else if (stream_id == MPS_STREAM_PRIVATE_2) {
        kind = MPS_KIND_PRIVATE;
        channel = 2;
    } else if (stream_id == MPS_STREAM_PADDING) {
        kind = MPS_KIND_PADDING;
        channel = 0;
    } else {
        kind = MPS_KIND_OTHER;
        channel = 0;
    }
    packet->kind = kind;
    packet->channel = channel;
    if (length_bytes == MPS_LENGTH_BYTES) {
        GET_BITS(packet->length, MPS_LENGTH_BYTES * BYTE_BITS);
        length_end = MPS_START_CODE_BYTES + MPS_LENGTH_BYTES;
    } else {
        if (position != 0) {
            packet->length = current | next >> (32 - position);
            current = next << position;
        } else {
            packet->length = current;
            current = next;
        }
        LOAD_WORD(next);
        length_end = MPS_START_CODE_BYTES + WORD_BYTES;
    }
    // the data of these two follows the length at once
    if (stream_id == MPS_STREAM_PRIVATE_2 || stream_id == MPS_STREAM_PADDING) {
        *used = length_end;
        packet->size = packet->length;
        return;
    }
    for (;;) {
        PEEK_BITS(bits, 8);
        if (bits != STUFFING_BYTE) {
            break;
        }
        SKIP_BITS(8);
    }
    PEEK_BITS(bits, 2);
    if (bits == BUFFER_CODE) {
        SKIP_BITS(2);
        GET_BIT(scale);
        GET_BITS(buffer_size, 13);
        buffer_size <<= BUFFER_UNIT_SHIFT;
        if (scale) {
            buffer_size <<= BUFFER_SCALE_SHIFT;
        }
        packet->buffer_size = buffer_size;
    }
    PEEK_BITS(bits, 4);
    if (bits == PTS_CODE) {
        SKIP_BITS(4);
        GET_STAMP(high, middle, low);
        packet->pts = STAMP(high, middle, low);
        packet->dts = MPS_NO_STAMP;
    } else if (bits == PTS_DTS_CODE) {
        SKIP_BITS(4);
        GET_STAMP(high, middle, low);
        packet->pts = STAMP(high, middle, low);
        SKIP_BITS(4);
        GET_STAMP(high, middle, low);
        packet->dts = STAMP(high, middle, low);
    } else {
        // the byte that stands for no stamp
        SKIP_BITS(8);
        packet->pts = MPS_NO_STAMP;
        packet->dts = MPS_NO_STAMP;
    }
    *used = READ_END - data;
    packet->size = packet->length - (*used - length_end);
}

// returns 1 after a pack or system header, as another may follow, else 0
static int mps_decode_one(MpsHandle *mps, const unsigned char *data, int *used,
                          int *kind)
{
    int more = 0;
    *used = 0;
    *kind = MPSDEL_CheckDelim(data);
    switch (*kind) {
    case MPS_PACK:
        mps_decode_pack(mps, data, used);
        more = 1;
        break;
    case MPS_SYSTEM:
        mps_decode_system(mps, data, used);
        more = 1;
        break;
    case MPS_PACKET:
        mps_decode_packet(mps, data, used, mps->length_bytes);
        if (mps->packet_func != NULL) {
            mps->packet_func(mps->packet_object, mps->packet.stream_id);
        }
        break;
    }
    return more;
}

int mps_decode_headers(MpsHandle *mps, const unsigned char *data, int size,
                       int *used, int *kinds)
{
    int more;
    int bytes;
    int kind;
    while (size >= MPS_START_CODE_BYTES) {
        more = mps_decode_one(mps, data, &bytes, &kind);
        *kinds |= kind;
        size -= bytes;
        *used += bytes;
        data += bytes;
        if (!more) {
            break;
        }
    }
    if (*kinds & MPS_SYSTEM) {
        MpsSystemInfo *system = &mps->last_system;
        int system_kind;
        if (system->audio_bound != 0) {
            system_kind = MPS_SYSTEM_AUDIO;
        } else if (system->video_bound != 0) {
            system_kind = MPS_SYSTEM_VIDEO;
        } else {
            system_kind = MPS_SYSTEM_OTHER;
        }
        mps->systems[system_kind] = *system;
    }
    return 0;
}

int MPS_GetPackHd(MpsHandle *mps, MpsPackInfo *pack)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_GET_PACK_HD);
    }
    *pack = mps->pack;
    return 0;
}

int MPS_GetSysHd(MpsHandle *mps, MpsSystemInfo *system, int kind)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_GET_SYS_HD);
    }
    *system = mps->systems[kind];
    return 0;
}

int MPS_GetLastSysHd(MpsHandle *mps, MpsSystemInfo *system)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_GET_SYS_HD);
    }
    *system = mps->last_system;
    return 0;
}

int MPS_GetPketHd(MpsHandle *mps, MpsPacket *packet)
{
    if (MPSLIB_CheckHn(mps) != 0) {
        return MPSLIB_SetErr(NULL, MPS_ERR_GET_PKET_HD);
    }
    *packet = mps->packet;
    return 0;
}
