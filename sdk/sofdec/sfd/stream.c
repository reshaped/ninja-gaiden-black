// buffer layout and stream joint storage for an SFD handle

#include <limits.h>
#include <sj.h>
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"

// UUIDs returned by GetUuid for memory and ring SJs
static const void *sfd_sjmem_uuid;
static const void *sfd_sjrbf_uuid;

static __inline void sfd_stream_init_head(SfdStream *stream, int kind,
                                          int holds_bytes)
{
    stream->kind = kind;
    stream->holds_bytes = holds_bytes;
    stream->prepared = 0;
    stream->ended = 0;
    stream->writer = SFD_NO_TRACK;
    stream->reader = SFD_NO_TRACK;
}

#define SFD_ERR_RING_CREATE ((int)0xff00040a)

// build a ring over data. reserve the last extra bytes to mirror the start of
// the ring. return 0 or a library error
static int sfd_stream_ring_create(SfdStreamSupply *supply, unsigned char *data,
                                  int bytes, int extra)
{
    supply->kind = SFD_SUPPLY_RING;
    supply->data = data;
    supply->size = bytes - extra;
    if (supply->size <= 0) {
        return SFLIB_SetErr(0, SFD_ERR_RING_TOO_SMALL);
    }
    supply->extra = extra;
    supply->unk_14 = 0;
    supply->sj = SJRBF_Create(data, supply->size, extra);
    if (supply->sj == 0) {
        return SFLIB_SetErr(0, SFD_ERR_RING_CREATE);
    }
    return 0;
}

void SFBUF_SetUoch(SfdHandle *sfd, int stream, int part, SfdStreamOutput *from)
{
    sfd->streams[stream].data.outputs[part] = *from;
}

void SFBUF_GetUoch(SfdHandle *sfd, int stream, int part, SfdStreamOutput *to)
{
    SfdStreamOutput *outputs = sfd->streams[stream].data.outputs;
    *to = outputs[part];
}

// peek at up to two chunks without consuming them. return the line's byte count
static int sfd_sj_peek(SJ_OBJ *sj, int line, SJCK *first, SJCK *second)
{
    int size = sj->vtbl->GetNumData(sj, line);
    sj->vtbl->GetChunk(sj, line, INT_MAX, first);
    if (first->len < size) {
        sj->vtbl->GetChunk(sj, line, INT_MAX, second);
        sj->vtbl->UngetChunk(sj, line, second);
    } else {
        second->data = 0;
        second->len = 0;
    }
    sj->vtbl->UngetChunk(sj, line, first);
    return size;
}

// move up to size bytes between the free and data lines. return the number
// moved
static __inline int sfd_sj_move(SJ_OBJ *sj, int line, int size)
{
    SJCK chunk;
    sj->vtbl->GetChunk(sj, line, size, &chunk);
    sj->vtbl->PutChunk(sj, line == SJ_LIN_FREE ? SJ_LIN_DATA : SJ_LIN_FREE,
                       &chunk);
    return chunk.len;
}

void SFBUF_RingGetDlm(SfdHandle *sfd, int stream, unsigned char **code,
                      unsigned char **end)
{
    int state;
    SfdStreamMark *mark = &sfd->streams[stream].data.sj.mark;
    SFLIB_LockCs(&state);
    *code = mark->code;
    *end = mark->end;
    SFLIB_UnlockCs(&state);
}

void SFBUF_RingSetDlm(SfdHandle *sfd, int stream, unsigned char *code,
                      unsigned char *end)
{
    int state;
    SfdStreamMark *mark = &sfd->streams[stream].data.sj.mark;
    SFLIB_LockCs(&state);
    mark->code = code;
    mark->end = end;
    SFLIB_UnlockCs(&state);
}

int sfd_stream_buffer_size(SfdHandle *sfd, int stream)
{
    return sfd->streams[stream].data.sj.supply.size;
}

int sfd_stream_read_total(SfdHandle *sfd, int stream)
{
    return sfd->streams[stream].data.sj.read;
}

int sfd_stream_written_total(SfdHandle *sfd, int stream)
{
    int state;
    SfdStreamSj *sj = &sfd->streams[stream].data.sj;
    int written;
    int read;
    SFLIB_LockCs(&state);
    written = sj->written;
    read = sj->read;
    if (written == 0 && read != 0) {
        written =
            sj->supply.sj->vtbl->GetNumData(sj->supply.sj, SJ_LIN_DATA) + read;
    }
    if (written < 0) {
        written = INT_MAX;
    }
    SFLIB_UnlockCs(&state);
    return written;
}

#define SFD_ERR_STREAM_NO_SJ ((int)0xff000401)

int sfd_stream_get_sj(SfdHandle *sfd, int stream, SJ_OBJ **sj)
{
    SfdStream *s = &sfd->streams[stream];
    *sj = 0;
    if (s->holds_bytes == 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_STREAM_NO_SJ);
    }
    *sj = s->data.sj.supply.sj;
    return 0;
}

void sfd_stream_count_read(SfdHandle *sfd, int stream, int size)
{
    SfdStreamSj *sj = &sfd->streams[stream].data.sj;
    if (sj->read >= 0) {
        sj->read += size;
    }
}

int SFBUF_VfrmGetRead(SfdHandle *sfd, int stream, SfdFrameInfo **frame, int *id)
{
    SfdStream *s = &sfd->streams[stream];
    if (s->holds_bytes == 0) {
        return SFTRN_CallTrtTrif(sfd, s->writer, SFD_TRACK_GET_READ, frame, id);
    }
    return 0;
}

int SFBUF_VfrmAddRead(SfdHandle *sfd, int stream, SfdFrameInfo *frame, int id)
{
    int result = 0;
    SfdStream *s = &sfd->streams[stream];
    if (s->holds_bytes == 0) {
        result =
            SFTRN_CallTrtTrif(sfd, s->writer, SFD_TRACK_ADD_READ, frame, id);
    }
    sfd->exec = 1;
    return result;
}

void SFBUF_SetPrepFlg(SfdHandle *sfd, int stream, int prepared)
{
    if (stream != SFD_NO_STREAM) {
        sfd->streams[stream].prepared = prepared;
    }
}

int SFBUF_GetPrepFlg(SfdHandle *sfd, int stream)
{
    if (stream == SFD_NO_STREAM) {
        return 0;
    }
    return sfd->streams[stream].prepared;
}

void SFBUF_SetTermFlg(SfdHandle *sfd, int stream, int ended)
{
    if (stream != SFD_NO_STREAM) {
        sfd->streams[stream].ended = ended;
    }
}

int SFBUF_GetTermFlg(SfdHandle *sfd, int stream)
{
    if (stream == SFD_NO_STREAM) {
        return 1;
    }
    return sfd->streams[stream].ended;
}

#define SCRATCH_SIZE 8

static void sfd_streams_find_sj_uuids(void)
{
    unsigned char scratch[SCRATCH_SIZE];
    SJ_OBJ *sj;
    sj = SJRBF_Create(scratch, SCRATCH_SIZE, 0);
    sfd_sjrbf_uuid = sj->vtbl->GetUuid(sj);
    sj->vtbl->Destroy(sj);
    sj = SJMEM_Create(scratch, SCRATCH_SIZE);
    sfd_sjmem_uuid = sj->vtbl->GetUuid(sj);
    sj->vtbl->Destroy(sj);
}

__int64 sfd_total_widen(__int64 last, unsigned int total)
{
    __int64 wraps;
    if (total < (unsigned int)last) {
        wraps = 1;
    } else {
        wraps = 0;
    }
    return (wraps * 0x100000000 + (last & 0xffffffff00000000)) | total;
}

void SFBUF_Init(void *work)
{
    sfd_streams_find_sj_uuids();
}

void sfd_streams_destroy_rings(SfdHandle *sfd)
{
    if (sfd->streams[SFD_STREAM_SYSTEM].kind == SFD_STREAM_OWN_SJ &&
        sfd->streams[SFD_STREAM_SYSTEM].data.sj.supply.sj != 0) {
        sfd->streams[SFD_STREAM_SYSTEM].data.sj.supply.sj->vtbl->Destroy(
            sfd->streams[SFD_STREAM_SYSTEM].data.sj.supply.sj);
        sfd->streams[SFD_STREAM_SYSTEM].data.sj.supply.sj = 0;
    }
    if (sfd->streams[SFD_STREAM_VIDEO].kind == SFD_STREAM_OWN_SJ &&
        sfd->streams[SFD_STREAM_VIDEO].data.sj.supply.sj != 0) {
        sfd->streams[SFD_STREAM_VIDEO].data.sj.supply.sj->vtbl->Destroy(
            sfd->streams[SFD_STREAM_VIDEO].data.sj.supply.sj);
        sfd->streams[SFD_STREAM_VIDEO].data.sj.supply.sj = 0;
    }
    if (sfd->streams[SFD_STREAM_AUDIO].kind == SFD_STREAM_OWN_SJ &&
        sfd->streams[SFD_STREAM_AUDIO].data.sj.supply.sj != 0) {
        sfd->streams[SFD_STREAM_AUDIO].data.sj.supply.sj->vtbl->Destroy(
            sfd->streams[SFD_STREAM_AUDIO].data.sj.supply.sj);
        sfd->streams[SFD_STREAM_AUDIO].data.sj.supply.sj = 0;
    }
}

// attach the handle's frame slots to this stream. a nonzero buffer size gives
// the stream its own storage
// @hack spelling: advance each pointer by index before testing the size. both
// branches set holds_bytes explicitly
static void sfd_stream_init_frames(SfdHandle *sfd, SfdStream *s,
                                   unsigned char **bases, int *sizes, int index)
{
    int holds_bytes;
    int i;
    s += index;
    sizes += index;
    bases += index;
    if (*sizes != 0) {
        holds_bytes = 1;
    } else {
        holds_bytes = 0;
    }
    sfd_stream_init_head(s, SFD_STREAM_FRAMES, holds_bytes);
    s->data.memory.data = *bases;
    s->data.memory.size = *sizes;
    s->data.memory.unk_8 = 0;
    s->data.memory.unk_c = 0;
    s->data.memory.frames = sfd->frames;
    for (i = 0; i < SFD_FRAMES; i++) {
        s->data.memory.frames[i].stat = SFD_SLOT_FREE;
    }
}

// @hack spelling: as in sfd_stream_init_frames
static void sfd_stream_init_memory(SfdStream *s, unsigned char **bases,
                                   int *sizes, int index)
{
    int holds_bytes;
    s += index;
    sizes += index;
    bases += index;
    if (*sizes != 0) {
        holds_bytes = 1;
    } else {
        holds_bytes = 0;
    }
    sfd_stream_init_head(s, SFD_STREAM_MEMORY, holds_bytes);
    s->data.memory.data = *bases;
    s->data.memory.size = *sizes;
    s->data.memory.unk_8 = 0;
    s->data.memory.unk_c = 0;
    s->data.memory.frames = 0;
    s->data.memory.unk_14 = 0;
    s->data.memory.unk_18 = 0;
    s->data.memory.unk_1c = 0;
    s->data.memory.unk_20 = 0;
    s->data.memory.unk_24 = 0;
    s->data.memory.unk_28 = 0;
    s->data.memory.unk_2c = 0;
}

static void sfd_stream_init_outputs(SfdStream *s, int index)
{
    int i;
    s += index;
    sfd_stream_init_head(s, SFD_STREAM_OUTPUTS, 1);
    for (i = 0; i < SFD_STREAM_OUTPUTS_MAX; i++) {
        s->data.outputs[i].sj = 0;
        s->data.outputs[i].notify = 0;
        s->data.outputs[i].copied = 0;
        s->data.outputs[i].object = 0;
    }
}

// @hack spelling: external linkage on a function that could be static. the link
// folds it into SFLIB_InitErrInf, which has the same code
void sfd_stream_clear_pts(SfdPtsQueue *pts)
{
    pts->entries = 0;
    pts->capacity = 0;
    pts->count = 0;
    pts->put = 0;
    pts->take = 0;
}

// attach supply and reset the mark, byte counts and timestamps. sj must point
// to s->data.sj
static void sfd_stream_set_supply(SfdStreamSj *sj, SfdStreamSupply *supply,
                                  SfdStream *s, int holds_bytes)
{
    int state;
    SFLIB_LockCs(&state);
    s->holds_bytes = holds_bytes;
    sj->supply = *supply;
    sj->mark.code = 0;
    sj->mark.end = 0;
    sj->written = 0;
    sj->read = 0;
    sfd_stream_clear_pts(&sj->pts);
    SFLIB_UnlockCs(&state);
}

static int sfd_stream_peek(SfdHandle *sfd, int stream, int line,
                           SfdStreamSpans *spans)
{
    SfdStream *s;
    SJ_OBJ *sj;
    SJCK first;
    SJCK second;
    spans->pair.first.data = 0;
    spans->pair.first.len = 0;
    spans->pair.second.data = 0;
    spans->pair.second.len = 0;
    spans->unk_10[0] = 0;
    spans->unk_10[1] = 0;
    spans->unk_10[2] = 0;
    s = &sfd->streams[stream];
    sj = s->data.sj.supply.sj;
    if (s->holds_bytes != 0 && sj != 0) {
        sfd_sj_peek(sj, line, &first, &second);
        spans->pair.first = first;
        spans->pair.second = second;
    }
    return 0;
}

// forget the mark once its start code has been read
static void sfd_stream_forget_passed_mark(SfdStreamSj *sj)
{
    SJCK first;
    SJCK second;
    unsigned char *code;
    sfd_sj_peek(sj->supply.sj, SJ_LIN_DATA, &first, &second);
    code = sj->mark.code;
    if (code >= first.data && code < first.data + first.len) {
        return;
    }
    if (code >= second.data && code < second.data + second.len) {
        return;
    }
    sj->mark.code = 0;
    sj->mark.end = 0;
}

void sfd_sj_get_totals(SJ_OBJ *sj, int *written, int *read)
{
    if (sj->vtbl->GetUuid(sj) == sfd_sjrbf_uuid) {
        *written = SJRBF_GetFlowCnt(sj, SJ_LIN_DATA, SJRBF_FLOW_PUT);
        *read = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT);
        return;
    }
    if (sj->vtbl->GetUuid(sj) == sfd_sjmem_uuid) {
        *written = SJMEM_GetBufSize(sj);
        *read = *written - sj->vtbl->GetNumData(sj, SJ_LIN_DATA);
        return;
    }
    *written = 0;
    *read = 0;
}

// create a ring at bases[index]. a zero size leaves the stream waiting for an
// SJ from the game. return 0 or the ring creation error
static int sfd_stream_init_sj(SfdStream *s, int *sizes, int index,
                              unsigned char **bases, int extra)
{
    SfdStreamSupply ring;
    int holds_bytes;
    int kind;
    int result;
    s += index;
    sizes += index;
    if (*sizes == 0) {
        holds_bytes = 0;
        kind = SFD_STREAM_GIVEN_SJ;
    } else {
        holds_bytes = 1;
        kind = SFD_STREAM_OWN_SJ;
        result = sfd_stream_ring_create(&ring, bases[index], *sizes, extra);
        if (result != 0) {
            return result;
        }
        sfd_stream_set_supply(&s->data.sj, &ring, s, holds_bytes);
    }
    sfd_stream_init_head(s, kind, holds_bytes);
    return 0;
}

int SFBUF_RingGetWrite(SfdHandle *sfd, int stream, SfdStreamSpans *spans)
{
    return sfd_stream_peek(sfd, stream, SJ_LIN_FREE, spans);
}

int SFBUF_RingGetRead(SfdHandle *sfd, int stream, SfdStreamSpans *spans)
{
    return sfd_stream_peek(sfd, stream, SJ_LIN_DATA, spans);
}

#define SFD_ERR_SJ_SHORT ((int)0xff00040b)

// transfer size bytes between the free and data lines
static int sfd_stream_move(SfdHandle *sfd, int stream, int line, int size)
{
    SfdStream *s = &sfd->streams[stream];
    SfdStreamSj *sj = &s->data.sj;
    SJ_OBJ *joint = sj->supply.sj;
    int moved;
    int result = 0;
    if (size == 0 || s->holds_bytes == 0 || joint == 0) {
        return 0;
    }
    // split a wrapped transfer if it extends beyond the mirrored bytes
    moved = sfd_sj_move(joint, line, size);
    if (moved < size) {
        if (sfd_sj_move(joint, line, size - moved) < size - moved) {
            result = SFLIB_SetErr(sfd, SFD_ERR_SJ_SHORT);
        }
    }
    if (line == SJ_LIN_DATA) {
        if (stream == SFD_STREAM_VIDEO) {
            sfd_stream_forget_passed_mark(sj);
        }
        if (sj->read >= 0) {
            sj->read += size;
        }
    } else {
        if (sj->written >= 0) {
            sj->written += size;
        }
    }
    sfd->exec = 1;
    return result;
}

int sfd_stream_data_bytes(SfdHandle *sfd, int stream)
{
    SfdStreamSpans spans;
    sfd_stream_peek(sfd, stream, SJ_LIN_DATA, &spans);
    return spans.pair.first.len + spans.pair.second.len;
}

// bytes reserved after the video ring to mirror its start
#define VIDEO_EXTRA 2048

int SFBUF_InitHn(SfdHandle *sfd, SfdStream *streams, SfdCreateParam *prm)
{
    unsigned char *bases[SFD_STREAMS];
    int *sizes = prm->sizes;
    int result;
    int i;
    unsigned char *p = prm->buffer;
    for (i = 0; i < SFD_STREAMS; i++) {
        bases[i] = p;
        p += sizes[i];
    }
    result = sfd_stream_init_sj(streams, sizes, SFD_STREAM_SYSTEM, bases,
                                sizes[SFD_STREAM_SYSTEM] % prm->sector_size);
    if (result != 0) {
        return result;
    }
    // @bug memory: a failure creating the video or audio ring leaks every ring
    // already created
    result = sfd_stream_init_sj(streams, sizes, SFD_STREAM_VIDEO, bases,
                                VIDEO_EXTRA);
    if (result != 0) {
        return result;
    }
    result = sfd_stream_init_sj(streams, sizes, SFD_STREAM_AUDIO, bases, 0);
    if (result != 0) {
        return result;
    }
    sfd_stream_init_frames(sfd, streams, bases, sizes, SFD_STREAM_PICTURES);
    sfd_stream_init_memory(streams, bases, sizes, SFD_STREAM_SAMPLES);
    sfd_stream_init_frames(sfd, streams, bases, sizes,
                           SFD_STREAM_POST_PICTURES);
    sfd_stream_init_memory(streams, bases, sizes, SFD_STREAM_POST_SAMPLES);
    sfd_stream_init_outputs(streams, SFD_STREAM_PRIVATE);
    return 0;
}

#define SFD_ERR_STREAM_NOT_GIVEN_SJ ((int)0xff000409)

static __inline int sfd_supply_is_valid(SfdStreamSupply *supply)
{
    if (supply->sj == 0) {
        return 0;
    }
    if (supply->kind == SFD_SUPPLY_RING) {
        if (supply->data == 0) {
            return 0;
        }
        if (supply->size <= 0) {
            return 0;
        }
        if (supply->unk_14 > 0) {
            return 0;
        }
    }
    return 1;
}

int sfd_streams_set_supply(SfdHandle *sfd, SfdStreamSupply *supply)
{
    int index;
    int kind;
    SfdStream *s;
    SfdStreamSj *sj;
    if (!sfd_supply_is_valid(supply)) {
        return SFLIB_SetErr(sfd, SFD_ERR_SUPPLY_INVALID);
    }
    if (SFTRN_IsSetup(sfd, SFD_TRACK_SYSTEM) != 0) {
        index = SFD_STREAM_SYSTEM;
    } else if (SFTRN_IsSetup(sfd, SFD_TRACK_VIDEO) != 0) {
        index = SFD_STREAM_VIDEO;
    } else if (SFTRN_IsSetup(sfd, SFD_TRACK_AUDIO) != 0) {
        index = SFD_STREAM_AUDIO;
    } else {
        index = SFD_STREAM_SYSTEM;
    }
    s = &sfd->streams[index];
    // @hack spelling: local sj takes the stream's SJ record before the test.
    // the call could pass &s->data.sj directly
    sj = &s->data.sj;
    kind = s->kind;
    if (kind != SFD_STREAM_GIVEN_SJ) {
        return SFLIB_SetErr(sfd, SFD_ERR_STREAM_NOT_GIVEN_SJ);
    }
    // @hack redundant: the last argument tests the kind and the SJ again. it
    // can be the constant 1
    sfd_stream_set_supply(sj, supply, s,
                          kind == SFD_STREAM_GIVEN_SJ && supply->sj != 0);
    return 0;
}

int SFBUF_RingAddWrite(SfdHandle *sfd, int stream, int size, int written)
{
    return sfd_stream_move(sfd, stream, SJ_LIN_FREE, size);
}

int SFBUF_RingAddRead(SfdHandle *sfd, int stream, int size)
{
    return sfd_stream_move(sfd, stream, SJ_LIN_DATA, size);
}
