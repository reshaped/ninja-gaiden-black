// eight streams carry a movie from input to output. each has one writer and one
// reader. the system, video and audio streams use CRI stream joints
#ifndef SOFDEC_SFD_STREAM_H
#define SOFDEC_SFD_STREAM_H
#include <sj.h>

#include "sofdec/sfd/error.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdCreateParam;
struct SfdFrameInfo;
struct SfdFrameSlot;
struct SfdHandle;

// the streams by index
#define SFD_STREAM_SYSTEM 0 // the movie as supplied
#define SFD_STREAM_VIDEO 1 // its video, split from the system stream
#define SFD_STREAM_AUDIO 2 // its audio
#define SFD_STREAM_PICTURES 3 // the pictures decoded
#define SFD_STREAM_SAMPLES 4 // the samples decoded
#define SFD_STREAM_POST_PICTURES 5 // pictures after video postprocessing
#define SFD_STREAM_POST_SAMPLES 6 // samples after audio postprocessing
#define SFD_STREAM_PRIVATE 7 // the private channels, which the game reads
#define SFD_STREAMS 8
#define SFD_NO_STREAM SFD_STREAMS

// stream kind selects the active member of SfdStream.data
#define SFD_STREAM_FRAMES 1 // memory, with the handle's frames
#define SFD_STREAM_MEMORY 2 // memory
#define SFD_STREAM_OUTPUTS 3 // outputs, the private channels
#define SFD_STREAM_GIVEN_SJ 4 // sj, which sfd_set_supply gives
#define SFD_STREAM_OWN_SJ 5 // sj, a ring over the handle's buffer

// supply types
#define SFD_SUPPLY_RING 0
#define SFD_SUPPLY_MEMORY 1

// stream joint and its backing buffer
typedef struct SfdStreamSupply {
    int kind; // an SFD_SUPPLY_
    SJ_OBJ *sj;
    unsigned char *data; // not null for a ring
    int size; // ring capacity in bytes, excluding extra
    int extra; // bytes past size that mirror the start of the ring
    int unk_14; // always 0. it must not be above 0 for a ring
} SfdStreamSupply;

// the video track caches a start code search until more bytes arrive or the
// reader consumes the code
typedef struct SfdStreamMark {
    unsigned char *code; // the last start code found, or null
    unsigned char *end; // where the bytes searched ended
} SfdStreamMark;

#define SFD_NO_STAMP (-1)

// packet timestamp and byte range in the stream
typedef struct SfdPtsEntry {
    __int64 time; // 90 kHz ticks or SFD_NO_STAMP
    unsigned char *data;
    unsigned int size;
} SfdPtsEntry;

// timestamp ring
typedef struct SfdPtsQueue {
    SfdPtsEntry *entries; // null if timestamps are disabled
    int capacity;
    int count;
    int put; // where the next entry goes
    int take; // the oldest entry
} SfdPtsQueue;

typedef struct SfdStreamSj {
    SfdStreamSupply supply;
    SfdStreamMark mark;
    // bytes written and read since the supply was set. each count stops
    // advancing when it overflows INT_MAX and turns negative
    int written;
    int read;
    // optional timestamp queue for video. this build never calls
    // sfd_pts_set_buffer with a new buffer
    SfdPtsQueue pts;
} SfdStreamSj;

typedef struct SfdStreamMemory {
    unsigned char *data;
    int size;
    // unk_8 and unk_c are set to 0. nothing reads them
    int unk_8;
    int unk_c;
    struct SfdFrameSlot *frames; // the handle's SFD_FRAMES, or null
    // unk_14 to unk_2c are set to 0. nothing reads them
    int unk_14;
    int unk_18;
    int unk_1c;
    int unk_20;
    int unk_24;
    int unk_28;
    int unk_2c;
} SfdStreamMemory;

// callback after an SJ copy. the ID names a stream or private channel
typedef void (*SfdMpsStreamFunc)(void *object, int id);
// callback after a private channel copy
typedef void (*SfdOutputFunc)(struct SfdHandle *sfd, int channel);

// destination and callbacks for one private channel
typedef struct SfdStreamOutput {
    SJ_OBJ *sj; // null for a channel no one reads
    SfdOutputFunc notify; // or null
    SfdMpsStreamFunc copied; // or null
    void *object; // context for copied
} SfdStreamOutput;

#define SFD_STREAM_OUTPUTS_MAX 3

typedef struct SfdStream {
    int kind;
    // 1 if the stream stores its own bytes. otherwise the reader requests each
    // frame from the writing track
    int holds_bytes;
    int prepared; // 1 once the writer buffers enough to start playback
    int ended; // 1 after the last write
    union {
        SfdStreamSj sj;
        SfdStreamMemory memory;
        SfdStreamOutput outputs[SFD_STREAM_OUTPUTS_MAX];
    } data; // selected by kind
    int writer; // a track, or SFD_NO_TRACK
    int reader;
    int unk_54[8];
} SfdStream;

// a wrapped span starts with the tail of the ring and continues at the head
typedef struct SfdSpanPair {
    SJCK first;
    SJCK second;
} SfdSpanPair;

typedef struct SfdStreamSpans {
    SfdSpanPair pair;
    int unk_10[3]; // each fill makes them 0
} SfdStreamSpans;

// these calls require an active handle. only sfd_pts_set_buffer checks it

// cache the ring and memory SJ identifiers for sfd_sj_get_totals. work is
// unused
void SFBUF_Init(void *work);
// lay out streams in prm->buffer. return 0 or a library error if ring creation
// fails. earlier rings remain allocated
int SFBUF_InitHn(struct SfdHandle *sfd, SfdStream *streams,
                 struct SfdCreateParam *prm);
// attach the supply to the system stream, falling back to video or audio. reset
// the stream's counts and mark and detach any timestamp buffer.
//
// return 0 on success. report SFD_ERR_SUPPLY_INVALID for an invalid supply or a
// separate error if the stream already owns a ring
int sfd_streams_set_supply(struct SfdHandle *sfd, SfdStreamSupply *supply);
// destroy the rings that SFBUF_InitHn made
void sfd_streams_destroy_rings(struct SfdHandle *sfd);

// return 0 and fill spans with writable space or readable bytes. a stream
// without an SJ produces empty spans
int SFBUF_RingGetWrite(struct SfdHandle *sfd, int stream,
                       SfdStreamSpans *spans);
int SFBUF_RingGetRead(struct SfdHandle *sfd, int stream, SfdStreamSpans *spans);
// commit size bytes and schedule a server pass. if size exceeds the available
// spans, count the entire request and report an error on sfd. a stream without
// an SJ counts no bytes and returns 0. written is unused
int SFBUF_RingAddWrite(struct SfdHandle *sfd, int stream, int size,
                       int written);
int SFBUF_RingAddRead(struct SfdHandle *sfd, int stream, int size);
// number of bytes available to read
int sfd_stream_data_bytes(struct SfdHandle *sfd, int stream);
// return 0 with *sj set to the stream's SJ. if the stream has none, set *sj to
// null and report an error on sfd
int sfd_stream_get_sj(struct SfdHandle *sfd, int stream, SJ_OBJ **sj);
// return the size of stream's supply
int sfd_stream_buffer_size(struct SfdHandle *sfd, int stream);
// return SfdStreamSj.read, which is negative once past INT_MAX
int sfd_stream_read_total(struct SfdHandle *sfd, int stream);
// total bytes written, capped at INT_MAX. if reads have started and writes are
// uncounted, add bytes already read to bytes still buffered
int sfd_stream_written_total(struct SfdHandle *sfd, int stream);
// count bytes read from stream's SJ without SFBUF_RingAddRead
void sfd_stream_count_read(struct SfdHandle *sfd, int stream, int size);
// extend a 32-bit counter using the previous return value, last. at most one
// wrap may occur between calls
__int64 sfd_total_widen(__int64 last, unsigned int total);
// return cumulative SJ byte counts through *written and *read. a memory SJ
// starts fully written. unknown SJ types give 0 for both counts
void sfd_sj_get_totals(SJ_OBJ *sj, int *written, int *read);

// set or return a stream's SfdStream.prepared or SfdStream.ended. SFD_NO_STREAM
// is never prepared and always ended, and setting it does nothing
void SFBUF_SetPrepFlg(struct SfdHandle *sfd, int stream, int prepared);
int SFBUF_GetPrepFlg(struct SfdHandle *sfd, int stream);
void SFBUF_SetTermFlg(struct SfdHandle *sfd, int stream, int ended);
int SFBUF_GetTermFlg(struct SfdHandle *sfd, int stream);
// set or get one private channel's output record
void SFBUF_SetUoch(struct SfdHandle *sfd, int stream, int part,
                   SfdStreamOutput *from);
void SFBUF_GetUoch(struct SfdHandle *sfd, int stream, int part,
                   SfdStreamOutput *to);
// get or set stream's mark, under SFLIB_LockCs
void SFBUF_RingGetDlm(struct SfdHandle *sfd, int stream, unsigned char **code,
                      unsigned char **end);
void SFBUF_RingSetDlm(struct SfdHandle *sfd, int stream, unsigned char *code,
                      unsigned char *end);
// get or release a frame through the writing track. releasing a frame schedules
// a server pass. both calls return the track's result, or 0 without touching a
// frame if the stream stores its own bytes
int SFBUF_VfrmGetRead(struct SfdHandle *sfd, int stream,
                      struct SfdFrameInfo **frame, int *id);
int SFBUF_VfrmAddRead(struct SfdHandle *sfd, int stream,
                      struct SfdFrameInfo *frame, int id);

// store video timestamps in size bytes at buffer. the storage must outlive sfd.
// a null or empty buffer has no effect. return 0 or a handle error
int sfd_pts_set_buffer(struct SfdHandle *sfd, unsigned char *buffer, int size);
// return 1 if the timestamp ring is full
int sfd_pts_is_filled(struct SfdHandle *sfd, int stream);
// queue a timestamp and report whether the ring is now full in *full. skip
// missing timestamps and streams without a ring. return 0 or an error if the
// ring was already full
int sfd_pts_add(struct SfdHandle *sfd, int stream, SfdPtsEntry *entry,
                int *full);
// find the packet containing data, copy its timestamp record to *found and drop
// older records. data may point into the mirrored bytes. a miss sets
// found->time to SFD_NO_STAMP. return 0
int sfd_pts_get(struct SfdHandle *sfd, int stream, unsigned char *data,
                SfdPtsEntry *found);

#ifdef __cplusplus
}
#endif

#endif
