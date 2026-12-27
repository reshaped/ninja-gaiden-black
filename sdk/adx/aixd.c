// an AIXD demultiplexer unpacks the file header, then sends each packet to the
// joint for its track

#include <limits.h>
#include <sj.h>
#include <string.h>
#include "adx/aixd.h"
#include "adx/sj.h"
#include "adx/aixd/text.inc"

// the big-endian number at p
#define BE16(p) ((p)[0] << 8 | (p)[1])
#define BE32(p) ((((((p)[0] << 8) | (p)[1]) << 8) | (p)[2]) << 8 | (p)[3])

// the id and the size that open the header and each packet. the size counts the
// bytes after them
#define PREFIX_BYTES 8

// the unpacked header has the same byte length as its on-disk representation
typedef struct AixPacket {
    int id;
    int size;
    unsigned char track;
    char unk_09; // copied from the file. nothing reads it
    short length; // the bytes of data for the track
    int pass_request; // PASS_AGAIN, or none
} AixPacket;

int aixd_init_cnt = 0;

Aixd aixd_obj[AIXD_OBJ_MAX];

void AIXD_Init(void)
{
    sj_lock();
    if (aixd_init_cnt == 0) {
        memset(aixd_obj, 0, sizeof(aixd_obj));
    }
    aixd_init_cnt++;
    sj_unlock();
}

void AIXD_Finish(void)
{
    sj_lock();
    if (--aixd_init_cnt == 0) {
        memset(aixd_obj, 0, sizeof(aixd_obj));
    }
    sj_unlock();
}

static Aixd *aixd_new(int ntrack, SJ_OBJ *sji, SJ_OBJ **sjo)
{
    Aixd *aixd;
    int i;
    for (i = 0; i < AIXD_OBJ_MAX; i++) {
        if (aixd_obj[i].used == 0) {
            break;
        }
    }
    if (i == AIXD_OBJ_MAX) {
        return 0;
    }
    aixd = &aixd_obj[i];
    aixd->sji = sji;
    aixd->stat = AIXD_STAT_STOP;
    for (i = 0; i < ntrack; i++) {
        aixd->sjo[i] = sjo[i];
    }
    aixd->nout = ntrack;
    aixd->pause = 0;
    aixd->loop = 0;
    aixd->used = 1;
    return aixd;
}

void AIXD_Destroy(Aixd *aixd)
{
    sj_lock();
    if (aixd != 0) {
        // @bug logic: sizeof(aixd) is the pointer's size, so memset clears only
        // the first 4 bytes. those hold used, and nothing reads the rest before
        // it is set again
        memset(aixd, 0, sizeof(aixd));
    }
    sj_unlock();
}

int AIXD_GetStat(Aixd *aixd)
{
    return aixd->stat;
}

void AIXD_Start(Aixd *aixd)
{
    sj_lock();
    // @hack spelling: clear unk_10 first instead of following field order
    aixd->unk_10 = 0;
    aixd->total = 0;
    aixd->unk_0c = 0;
    aixd->stat = AIXD_STAT_HEADER;
    sj_unlock();
}

void AIXD_Stop(Aixd *aixd)
{
    aixd->stat = AIXD_STAT_STOP;
}

void AIXD_SetInSj(Aixd *aixd, SJ_OBJ *sji)
{
    aixd->sji = sji;
}

void AIXD_SetPause(Aixd *aixd, int sw)
{
    aixd->pause = sw;
}

void AIXD_SetLoop(Aixd *aixd, int sw)
{
    aixd->loop = sw;
}

int AIXD_GetNumTracks(Aixd *aixd)
{
    return aixd->header.ntrack;
}

int AIXD_GetSfreq(Aixd *aixd, int track)
{
    return aixd->header.track[track].sfreq;
}

int AIXD_GetNumChan(Aixd *aixd, int track)
{
    return aixd->header.track[track].nch;
}

int AIXD_GetNumSegments(Aixd *aixd)
{
    return aixd->header.nsegment;
}

void AIXD_GetSegment(Aixd *aixd, int no, int *ofst, int *size)
{
    AixHeader *header = &aixd->header;
    if (ofst != 0) {
        *ofst = header->segment[no].ofst;
    }
    if (size != 0) {
        *size = header->segment[no].size;
    }
}

int AIXD_IsAdx(Aixd *aixd)
{
    return aixd->is_adx;
}

// unpack the packet header at data into *packet. it returns the header's bytes,
// or 0 when len bytes don't hold it
static int aixd_parse_packet_header(unsigned char *data, unsigned int len,
                                    AixPacket *packet)
{
    unsigned char *p = data;
    if (len < sizeof(AixPacket)) {
        return 0;
    }
    packet->id = BE32(p);
    p += 4;
    packet->size = BE32(p);
    p += 4;
    packet->track = *p;
    p++;
    packet->unk_09 = *p;
    p++;
    packet->length = BE16(p);
    p += 2;
    packet->pass_request = BE32(p);
    p += 4;
    // @hack redundant: this test, as p is sizeof(AixPacket) bytes past data
    if (p - data != sizeof(AixPacket)) {
        AIXD_Error(PACKET_HEADER_TEXT);
        return -1;
    }
    return sizeof(AixPacket);
}

#define END_ID ('A' << 24 | 'I' << 16 | 'X' << 8 | 'E') // the end packet's
#define NO_PACKET (-3) // a pass that sent nothing

// limit the total packets per pass to the track count. wait for a complete
// packet and space in its destination joint. return the last packet's
// pass_request or NO_PACKET
static int aixd_send_packets(Aixd *aixd)
{
    SJ_OBJ *sj = aixd->sji;
    int ntrack = aixd->header.ntrack;
    int result = NO_PACKET;
    int i;
    for (i = 0; i < ntrack; i++) {
        SJCK ck;
        SJCK rest;
        SJCK out;
        AixPacket packet;
        int bytes;
        int n;
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &ck);
        // @hack redundant: the test aixd_parse_packet_header makes again
        if (ck.len < sizeof(AixPacket)) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            return result;
        }
        if (aixd_parse_packet_header(ck.data, ck.len, &packet) == 0) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            return result;
        }
        bytes = packet.size + PREFIX_BYTES;
        if (ck.len < bytes) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            return result;
        }
        if (packet.id == END_ID) {
            SJ_SplitChunk(&ck, packet.size + PREFIX_BYTES, &ck, &rest);
            sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
            if (sj->vtbl->GetNumData(sj, SJ_LIN_DATA) <= 0) {
                aixd->loop = 0;
            }
            if (aixd->loop == 0) {
                aixd->stat = AIXD_STAT_END;
            }
            return result;
        }
        if (packet.track >= aixd->nout) {
            AIXD_Error(PACKET_TRACK_TEXT);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            aixd->stat = AIXD_STAT_ERROR;
            return result;
        }
        if (aixd->sjo[packet.track]->vtbl->GetNumData(
                aixd->sjo[packet.track], SJ_LIN_FREE) < packet.length) {
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            return result;
        }
        result = packet.pass_request;
        SJ_SplitChunk(&ck, bytes, &ck, &rest);
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
        SJ_SplitChunk(&ck, sizeof(AixPacket), &ck, &rest);
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
        if (rest.len < packet.length) {
            AIXD_Error(PACKET_LENGTH_TEXT);
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
            // @bug logic: the header is already on the free line. returning it
            // to the data line puts the same bytes on both lines until sji is
            // reset
            sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
            aixd->stat = AIXD_STAT_ERROR;
            return result;
        }
        for (n = 0; n < packet.length; n += out.len) {
            // @bug logic: copying rest.len instead of packet.length includes
            // bytes beyond the track payload whenever the joint has room
            aixd->sjo[packet.track]->vtbl->GetChunk(
                aixd->sjo[packet.track], SJ_LIN_FREE, rest.len - n, &out);
            memcpy(out.data, rest.data + n, out.len);
            aixd->sjo[packet.track]->vtbl->PutChunk(aixd->sjo[packet.track],
                                                    SJ_LIN_DATA, &out);
        }
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &rest);
        aixd->total += rest.len + sizeof(AixPacket);
    }
    return result;
}

// copy as much of one input chunk as the first track can hold
static void aixd_send_adx(Aixd *aixd)
{
    SJ_OBJ *sj = aixd->sji;
    SJCK ck;
    SJCK rest;
    SJCK out;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, INT_MAX, &ck);
    aixd->sjo[0]->vtbl->GetChunk(aixd->sjo[0], SJ_LIN_FREE, ck.len, &out);
    memcpy(out.data, ck.data, out.len);
    aixd->sjo[0]->vtbl->PutChunk(aixd->sjo[0], SJ_LIN_DATA, &out);
    SJ_SplitChunk(&ck, out.len, &ck, &rest);
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
    aixd->total += out.len;
}

Aixd *AIXD_Create(int ntrack, SJ_OBJ *sji, SJ_OBJ **sjo)
{
    Aixd *aixd;
    sj_lock();
    aixd = aixd_new(ntrack, sji, sjo);
    sj_unlock();
    return aixd;
}

#define HEADER_ID ('A' << 24 | 'I' << 16 | 'X' << 8 | 'F') // an AIX file's
// the mark that a header ends in, without its terminator
#define HEADER_MARK_BYTES (sizeof(HEADER_MARK_TEXT) - 1)

// unpack into *header and return its byte length. non-AIX input returns zero.
// incomplete headers and missing end markers return -1
static int aixd_parse_header(unsigned char *data, int len, AixHeader *header)
{
    unsigned char *p = data;
    int header_size;
    int i;
    if (len < AIXD_HEADER_BYTES) {
        return -1;
    }
    if (BE32(p) != HEADER_ID) {
        memset(header, 0, sizeof(*header));
        header->nsegment = 1;
        header->nunk = 1;
        // @hack redundant: the stores of 0 to unk[0]'s unk_0, unk_4 and
        // unk_6, which memset has just cleared
        header->unk[0].unk_0 = 0;
        header->unk[0].unk_2 = 1;
        header->unk[0].unk_4 = 0;
        header->unk[0].unk_6 = 0;
        header->ntrack = 1;
        return 0;
    }
    p += 4;
    header_size = BE32(p);
    p += 4;
    // @bug memory: nothing tests header_size, and one that is negative or past
    // len has the mark read outside data
    if (memcmp(data + header_size + PREFIX_BYTES - HEADER_MARK_BYTES,
               HEADER_MARK_TEXT, HEADER_MARK_BYTES) != 0) {
        // @bug logic: a header without its mark gives the -1 of one not yet
        // whole, so the demultiplexer waits for it for ever, unreported
        return -1;
    }
    header->unk_00 = *p;
    p++;
    header->unk_01 = *p;
    p++;
    header->unk_08 = BE16(p);
    p += 2;
    header->unk_04 = BE32(p);
    p += 12;
    header->nsegment = BE16(p);
    p += 8;
    // @bug memory: reads ignore len and file counts can exceed the header
    // arrays. writes can overwrite later fields and the next demultiplexer
    for (i = 0; i < header->nsegment; i++) {
        header->segment[i].ofst = BE32(p);
        p += 4;
        header->segment[i].size = BE32(p);
        p += 4;
        header->segment[i].unk_08 = BE32(p);
        p += 4;
        header->segment[i].unk_0c = BE32(p);
        p += 4;
    }
    header->nunk = (signed char)*p;
    p += 8;
    for (i = 0; i < header->nunk; i++) {
        header->unk[i].unk_0 = BE16(p);
        p += 2;
        header->unk[i].unk_2 = BE16(p);
        p += 2;
        header->unk[i].unk_4 = BE16(p);
        p += 2;
        header->unk[i].unk_6 = BE16(p);
        p += 2;
    }
    header->ntrack = *p;
    p += 8;
    for (i = 0; i < header->ntrack; i++) {
        header->track[i].sfreq = BE32(p);
        p += 4;
        header->track[i].nch = *p;
        p += 4;
    }
    return header_size + PREFIX_BYTES;
}

// read the header, once sji holds all of it, and start sending
static void aixd_read_header(Aixd *aixd)
{
    SJ_OBJ *sj = aixd->sji;
    SJCK ck;
    SJCK rest;
    int bytes;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, AIXD_HEADER_BYTES, &ck);
    bytes = aixd_parse_header(ck.data, ck.len, &aixd->header);
    if (bytes == -1) {
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
        return;
    }
    if (bytes == 0) {
        aixd->is_adx = 1;
    } else if (bytes != ck.len) {
        AIXD_Error(HEADER_SIZE_TEXT);
        sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &ck);
        aixd->stat = AIXD_STAT_ERROR;
        return;
    } else {
        aixd->is_adx = 0;
    }
    SJ_SplitChunk(&ck, bytes, &ck, &rest);
    sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &ck);
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &rest);
    aixd->total += bytes;
    aixd->stat = AIXD_STAT_EXEC;
}

// the pass_request that asks for a second pass at once
#define PASS_AGAIN (-1)

void AIXD_ExecServer(void)
{
    int i;
    for (i = 0; i < AIXD_OBJ_MAX; i++) {
        Aixd *aixd = &aixd_obj[i];
        sj_lock();
        if (aixd->used == 1) {
            if (aixd->stat == AIXD_STAT_HEADER) {
                aixd_read_header(aixd);
            } else if (aixd->stat == AIXD_STAT_EXEC && aixd->pause == 0) {
                switch (aixd->is_adx) {
                case 0:
                    // @bug logic: the second pass ignores stat. it forwards
                    // packets after the end marker and reports the first pass's
                    // failing packet again
                    if (aixd_send_packets(aixd) == PASS_AGAIN) {
                        aixd_send_packets(aixd);
                    }
                    break;
                case 1:
                    aixd_send_adx(aixd);
                    break;
                }
            }
        }
        sj_unlock();
    }
}
