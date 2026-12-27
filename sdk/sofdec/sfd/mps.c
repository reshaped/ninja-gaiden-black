// MPS splits the system stream into packets. a packet that cannot fit in its
// destination stalls every stream behind it

#include <limits.h>
#include <sj.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mps/mps.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/mps_track.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/uty.h"

// NO_ROOM leaves the packet in the input. TAKEN consumes the packet whether the
// track copied it or dropped it
#define NO_ROOM 0
#define TAKEN 1
#define MPS_HANDLES SFD_HANDLES
// a stream number not seen yet
#define NO_NUMBER (-1)
// SfdMpsWork.skipped where no end code has come since the last packet
#define NOT_SKIPPING (-1)

// copy size bytes at data for channel number. time is the packet timestamp or
// MPS_NO_STAMP. return TAKEN, NO_ROOM or an error
typedef int (*SfdMpsPacketFunc)(SfdHandle *sfd, int number,
                                const unsigned char *data, int size,
                                __int64 time);

int sfd_mps_finish(void);
int sfd_mps_no_buffer(SfdHandle *sfd);
int sfd_mps_init(void);
int sfd_mps_audio_packet(SfdHandle *sfd, int number, const unsigned char *data,
                         int size, __int64 time);
int sfd_mps_create(SfdHandle *sfd);
int sfd_mps_destroy(SfdHandle *sfd);
int sfd_mps_video_packet(SfdHandle *sfd, int number, const unsigned char *data,
                         int size, __int64 time);
int sfd_mps_restore(SfdHandle *sfd);
int sfd_mps_private_packet(SfdHandle *sfd, int number,
                           const unsigned char *data, int size, __int64 time);
int sfd_mps_exec_server(SfdHandle *sfd);

static int sfd_mps_nothing(SfdHandle *sfd)
{
    return 0;
}

static int sfd_mps_padding_packet(SfdHandle *sfd, int number,
                                  const unsigned char *data, int size,
                                  __int64 time)
{
    return TAKEN;
}

const SfdTrackFunc SFD_tr_sd_mps[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_mps_init,        (SfdTrackFunc)sfd_mps_finish,
    (SfdTrackFunc)sfd_mps_exec_server, (SfdTrackFunc)sfd_mps_create,
    (SfdTrackFunc)sfd_mps_destroy,     (SfdTrackFunc)sfd_mps_nothing,
    (SfdTrackFunc)sfd_mps_nothing,     (SfdTrackFunc)sfd_mps_nothing,
    (SfdTrackFunc)sfd_mps_nothing,     (SfdTrackFunc)sfd_mps_no_buffer,
    (SfdTrackFunc)sfd_mps_no_buffer,   (SfdTrackFunc)sfd_mps_no_buffer,
    (SfdTrackFunc)sfd_mps_no_buffer,   (SfdTrackFunc)sfd_mps_restore,
};

// one handler per packet kind, excluding MPS_KIND_OTHER
const SfdMpsPacketFunc sfd_mps_packet_funcs[MPS_KIND_OTHER] = {
    sfd_mps_audio_packet,
    sfd_mps_video_packet,
    sfd_mps_private_packet,
    sfd_mps_padding_packet,
};

// the work that MPS_Init takes for MPS_HANDLES handles
unsigned char sfd_mps_library_work[sizeof(MpsLibrary) +
                                   (MPS_HANDLES - 1) * sizeof(MpsHandle)] = {0};

// number of packets cut short because the second SJ chunk couldn't hold the
// remaining bytes. this build never reads the count
int sfd_mps_copies_cut;

SfdMpsAudioHook sfd_mps_audio_hook;

#define SFD_ERR_SET_STREAM_SJ ((int)0xff000171)

int sfd_mps_set_stream_sj(SfdHandle *sfd, int id, SJ_OBJ *sj,
                          SfdMpsStreamFunc func, void *object)
{
    SfdMpsWork *work;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_STREAM_SJ);
    }
    if (id >= MPS_STREAM_FIRST && id <= MPS_STREAM_FIRST + SFD_MPS_IDS - 1) {
        work = sfd->tracks[SFD_TRACK_SYSTEM].work;
        work->func = func;
        work->object = object;
        work->streams[id - MPS_STREAM_FIRST] = sj;
    }
    return 0;
}

int sfd_mps_finish(void)
{
    MPS_Finish();
    return 0;
}

// copy up to size bytes into the first free SJ chunk and return the byte count
static int sfd_mps_sj_put(SJ_OBJ *sj, const unsigned char *data, int size)
{
    SJCK chunk;
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, size, &chunk);
    UTY_MemcpyByte(chunk.data, data, chunk.len);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
    return chunk.len;
}

// write a whole video or audio packet. a full timestamp ring or a request from
// the audio hook to hold the packet also returns NO_ROOM
static int sfd_mps_write(SfdHandle *sfd, int stream, const unsigned char *data,
                         int size, __int64 time)
{
    SfdStreamSpans spans;
    SfdMpsAudioPacket packet;
    SfdPtsEntry entry;
    int full;
    unsigned char *head;
    int head_size;
    unsigned char *wrap;
    int wrap_size;
    int written;
    int result;
    result = SFBUF_RingGetWrite(sfd, stream, &spans);
    if (result != 0) {
        return result;
    }
    head = spans.pair.first.data;
    head_size = spans.pair.first.len;
    wrap = spans.pair.second.data;
    wrap_size = spans.pair.second.len;
    written = spans.unk_10[1];
    if (size > head_size + wrap_size) {
        return NO_ROOM;
    }
    if (stream == SFD_STREAM_VIDEO) {
        if (time >= 0) {
            if (sfd_pts_is_filled(sfd, SFD_STREAM_VIDEO) != 0) {
                return NO_ROOM;
            }
            entry.time = time;
            entry.data = head;
            entry.size = size;
            result = sfd_pts_add(sfd, SFD_STREAM_VIDEO, &entry, &full);
            if (result != 0) {
                return result;
            }
        }
    } else if (stream == SFD_STREAM_AUDIO) {
        if (sfd_mps_audio_hook != 0) {
            packet.time = time;
            packet.size = size;
            if (sfd_mps_audio_hook(&sfd->clock.hook_state, &packet) ==
                SFD_MPS_HOOK_HOLD) {
                return NO_ROOM;
            }
        }
    }
    if (size <= head_size) {
        UTY_MemcpyByte(head, data, size);
    } else {
        UTY_MemcpyByte(head, data, head_size);
        UTY_MemcpyByte(wrap, data + head_size, size - head_size);
    }
    result = SFBUF_RingAddWrite(sfd, stream, size, written);
    if (result != 0) {
        return result;
    }
    return TAKEN;
}

// @hack redundant: the work parameter is unused
static void sfd_mps_end_outputs(SfdHandle *sfd, SfdMpsWork *work)
{
    SfdTrack *track = &sfd->tracks[SFD_TRACK_SYSTEM];
    if (track->outputs[SFD_OUTPUT_AUDIO] != SFD_NO_STREAM) {
        SFBUF_SetTermFlg(sfd, track->outputs[SFD_OUTPUT_AUDIO], 1);
    }
    if (track->outputs[SFD_OUTPUT_VIDEO] != SFD_NO_STREAM) {
        SFBUF_SetTermFlg(sfd, track->outputs[SFD_OUTPUT_VIDEO], 1);
    }
    if (track->outputs[SFD_OUTPUT_PRIVATE] != SFD_NO_STREAM) {
        SFBUF_SetTermFlg(sfd, track->outputs[SFD_OUTPUT_PRIVATE], 1);
    }
}

static int sfd_mps_outputs_ended(SfdHandle *sfd)
{
    SfdTrack *track = &sfd->tracks[SFD_TRACK_SYSTEM];
    int ended = 1;
    if (track->outputs[SFD_OUTPUT_AUDIO] != SFD_NO_STREAM) {
        ended &= SFBUF_GetTermFlg(sfd, track->outputs[SFD_OUTPUT_AUDIO]);
    }
    if (track->outputs[SFD_OUTPUT_VIDEO] != SFD_NO_STREAM) {
        ended &= SFBUF_GetTermFlg(sfd, track->outputs[SFD_OUTPUT_VIDEO]);
    }
    if (track->outputs[SFD_OUTPUT_PRIVATE] != SFD_NO_STREAM) {
        ended &= SFBUF_GetTermFlg(sfd, track->outputs[SFD_OUTPUT_PRIVATE]);
    }
    return ended;
}

// mark all outputs ended when the input ends. if supplied, *ended gets the
// input's end flag
static __inline void sfd_mps_check_end(SfdHandle *sfd, int *ended)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    int stream = sfd->tracks[SFD_TRACK_SYSTEM].input;
    int end;
    if (SFBUF_GetTermFlg(sfd, stream) == 1) {
        sfd_mps_end_outputs(sfd, work);
        end = 1;
    } else {
        end = 0;
    }
    if (ended != 0) {
        *ended = end;
    }
}

static void sfd_mps_set_outputs_prepared(SfdHandle *sfd, int prepared)
{
    SfdTrack *track = &sfd->tracks[SFD_TRACK_SYSTEM];
    if (track->outputs[SFD_OUTPUT_AUDIO] != SFD_NO_STREAM) {
        SFBUF_SetPrepFlg(sfd, track->outputs[SFD_OUTPUT_AUDIO], prepared);
    }
    if (track->outputs[SFD_OUTPUT_VIDEO] != SFD_NO_STREAM) {
        SFBUF_SetPrepFlg(sfd, track->outputs[SFD_OUTPUT_VIDEO], prepared);
    }
    if (track->outputs[SFD_OUTPUT_PRIVATE] != SFD_NO_STREAM) {
        SFBUF_SetPrepFlg(sfd, track->outputs[SFD_OUTPUT_PRIVATE], prepared);
    }
}

// return 1 once the system stream has received SFD_COND_PREP_BYTES. a smaller
// buffer lowers that threshold to its capacity
static int sfd_mps_is_filled(SfdHandle *sfd)
{
    int limit = sfd->conds[SFD_COND_PREP_BYTES];
    int size = sfd->prm.sizes[SFD_STREAM_SYSTEM];
    if (size <= 0) {
        size = sfd->streams[sfd->tracks[SFD_TRACK_SYSTEM].input]
                   .data.sj.supply.size;
    }
    if (size > 0 && size < limit) {
        limit = size;
    }
    return sfd_stream_written_total(sfd, SFD_STREAM_SYSTEM) >= limit;
}

static void sfd_mps_update_conds(SfdHandle *sfd)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) != 0 &&
        SFSET_GetCond(sfd, SFD_COND_CLEAR_EMPTY_AUDIO) != 0 &&
        sfd_stream_written_total(sfd, SFD_STREAM_AUDIO) == 0 &&
        work->audios == 0 && SFTRN_GetPrepFlg(sfd, SFD_TRACK_VIDEO_OUT) != 0) {
        SFSET_SetCond(sfd, SFD_COND_AUDIO, 0);
    }
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) != 0 &&
        SFSET_GetCond(sfd, SFD_COND_CLEAR_EMPTY_VIDEO) != 0 &&
        sfd_stream_written_total(sfd, SFD_STREAM_VIDEO) == 0 &&
        work->videos == 0 && SFTRN_GetPrepFlg(sfd, SFD_TRACK_AUDIO_OUT) != 0) {
        SFSET_SetCond(sfd, SFD_COND_VIDEO, 0);
    }
}

// find the largest audio and video stream counts across the saved system
// headers. store both counts in work and in the caller's outputs
static void sfd_mps_count_streams(SfdHandle *sfd, int *audios, int *videos)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    MpsHandle *mps = work->mps;
    MpsSystemInfo system;
    int audio_bound = 0;
    int video_bound = 0;
    int i;
    for (i = 0; i < MPS_SYSTEM_KINDS; i++) {
        MPS_GetSysHd(mps, &system, i);
        if (audio_bound <= system.audio_bound) {
            audio_bound = system.audio_bound;
        }
        if (video_bound <= system.video_bound) {
            video_bound = system.video_bound;
        }
    }
    work->videos = video_bound;
    work->audios = audio_bound;
    *audios = work->audios;
    *videos = work->videos;
}

// use the pack's mux rate and the video system header's fixed-rate flag. keep
// any stream counts already read from a Sofdec header
static void sfd_mps_update_info(SfdHandle *sfd)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    MpsHandle *mps = work->mps;
    MpsPackInfo pack;
    MpsSystemInfo system;
    MPS_GetPackHd(mps, &pack);
    // @hack redundant: the > 0 test already excludes MPS_UNKNOWN
    if (pack.mux_rate != MPS_UNKNOWN && pack.mux_rate > 0) {
        sfd->movie.mux_rate = pack.mux_rate;
    }
    MPS_GetSysHd(mps, &system, MPS_SYSTEM_VIDEO);
    if (system.fixed != MPS_UNKNOWN) {
        sfd->movie.fixed = system.fixed;
    }
    if (sfd->movie.counts.audio == SFD_HEADER_UNREAD) {
        sfd->movie.counts.audio = work->audios;
    }
    if (sfd->movie.counts.video == SFD_HEADER_UNREAD) {
        sfd->movie.counts.video = work->videos;
    }
}

// update the byte counts only for system streams with an SJ
static void sfd_mps_count_bytes(SfdHandle *sfd, int read, int stray)
{
    int written;
    int sj_read;
    SJ_OBJ *sj = sfd->streams[SFD_STREAM_SYSTEM].data.sj.supply.sj;
    if (sj != 0) {
        sfd_sj_get_totals(sj, &written, &sj_read);
        sfd->counts.system_written =
            sfd_total_widen(sfd->counts.system_written, written);
        sfd->counts.system_read += read;
        sfd->counts.system_stray += stray;
    }
}

static void sfd_mps_work_init(SfdMpsWork *work)
{
    int i;
    work->mps = 0;
    work->videos = 0;
    work->audios = 0;
    work->audio_time = _I64_MAX;
    work->audio_time_now = _I64_MAX;
    work->joins = 0;
    work->video_last = INT_MAX;
    work->audio_last = INT_MAX;
    work->video_first = NO_NUMBER;
    work->audio_first = NO_NUMBER;
    work->video = NO_NUMBER;
    work->audio = NO_NUMBER;
    work->at_end = 0;
    for (i = 0; i < SFD_MPS_IDS; i++) {
        work->streams[i] = 0;
    }
    work->func = 0;
    work->object = 0;
    work->skipped = NOT_SKIPPING;
}

// MPS passes the handle as its error callback's object
static void sfd_mps_error(void *object, int code)
{
    SFLIB_SetErr(object, code);
}

#define SFD_ERR_MPS_NO_BUFFER ((int)0xff000d0b)

int sfd_mps_no_buffer(SfdHandle *sfd)
{
    return SFLIB_SetErr(sfd, SFD_ERR_MPS_NO_BUFFER);
}

#define SFD_ERR_MPS_REDECODE ((int)0xff000d0d)

// decode the saved headers again. report any error on sfd
static int sfd_mps_decode_saved(SfdMpsWork *work, SfdInfoSystem *saved,
                                SfdHandle *sfd)
{
    MpsHandle *mps = work->mps;
    SfdMpsHeaders *headers = &saved->headers;
    int used;
    int kinds;
    int video_result =
        MPS_DecHd(mps, headers->video, headers->video_size, &used, &kinds);
    int audio_result =
        MPS_DecHd(mps, headers->audio, headers->audio_size, &used, &kinds);
    if (video_result != 0 || audio_result != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_MPS_REDECODE);
    }
    return 0;
}

int sfd_mps_joins(SfdHandle *sfd)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    return work->joins;
}

#define SFD_ERR_MPS_INIT ((int)0xff000d01)

int sfd_mps_init(void)
{
    if (MPS_Init(MPS_HANDLES, sfd_mps_library_work) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_MPS_INIT);
    }
    sfd_mps_copies_cut = 0;
    return 0;
}

// test for the end of the input buffer. rings with extra space can continue
// past this boundary
static int sfd_mps_at_buffer_end(SfdHandle *sfd, const unsigned char *end)
{
    SfdStreamSupply *supply =
        &sfd->streams[sfd->tracks[SFD_TRACK_SYSTEM].input].data.sj.supply;
    if (supply->kind == SFD_SUPPLY_RING &&
        (supply->extra != 0 || supply->unk_14 != 0)) {
        return 0;
    }
    return end == supply->data + supply->size;
}

// select the first audio stream until SFD_COND_AUDIO_CHANNEL requests a switch.
// discard packets from other audio streams
int sfd_mps_audio_packet(SfdHandle *sfd, int number, const unsigned char *data,
                         int size, __int64 time)
{
    SfdMpsWork *work;
    int wanted;
    int switching;
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return TAKEN;
    }
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    if (work->audio == NO_NUMBER) {
        work->audio = number;
    }
    if (work->audio_first == NO_NUMBER) {
        work->audio_first = number;
    }
    wanted = SFSET_GetCond(sfd, SFD_COND_AUDIO_CHANNEL);
    if (wanted != SFD_ANY_CHANNEL) {
        if (SFSET_GetCond(sfd, SFD_COND_SWITCH_AT_WRAP) != 0) {
            switching = number < work->audio_last;
        } else {
            switching = number == work->audio_first;
        }
        if (switching) {
            work->audio = wanted;
        }
    }
    work->audio_last = number;
    if (work->audio != number) {
        return TAKEN;
    }
    if (time >= 0) {
        work->audio_time = time < work->audio_time ? time : work->audio_time;
        work->audio_time_now =
            time < work->audio_time_now ? time : work->audio_time_now;
    }
    return sfd_mps_write(
        sfd, sfd->tracks[SFD_TRACK_SYSTEM].outputs[SFD_OUTPUT_AUDIO], data,
        size, time);
}

// default to the first video channel seen. mode 2 selects channel 2 if the
// system headers report at least two video streams
static int sfd_mps_first_video(SfdHandle *sfd, int number)
{
    int audios;
    int videos;
    switch (SFSET_GetCond(sfd, SFD_COND_FIRST_VIDEO)) {
    // @hack redundant: case 1 returns the default value
    case 1:
        return number;
    case 2:
        sfd_mps_count_streams(sfd, &audios, &videos);
        if (videos >= 2) {
            return 2;
        }
        return number;
    }
    return number;
}

// write at most two chunks to cover a wrap in the SJ. a short second write
// still returns TAKEN
static int sfd_mps_sj_write(SJ_OBJ *sj, const unsigned char *data, int size)
{
    SJCK chunk;
    int rest;
    if (sj->vtbl->GetNumData(sj, SJ_LIN_FREE) < size) {
        return NO_ROOM;
    }
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, size, &chunk);
    UTY_MemcpyByte(chunk.data, data, chunk.len);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &chunk);
    if (chunk.len == 0) {
        return NO_ROOM;
    }
    rest = size - chunk.len;
    if (rest > 0 && sfd_mps_sj_put(sj, data + chunk.len, rest) != rest) {
        sfd_mps_copies_cut++;
    }
    return TAKEN;
}

// minimum input for MPS_DecHd to read a complete header
#define HEADER_INPUT 0x40

// return 0 to stop this pass at an incomplete header, the end of the input or
// an end code that stops playback. the last two also end the outputs. size
// counts contiguous bytes at data and total counts all buffered bytes
static int sfd_mps_check_front(SfdHandle *sfd, const unsigned char *data,
                               int size, int total)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    SfdTrack *track = &sfd->tracks[SFD_TRACK_SYSTEM];
    int stream = track->input;
    int kind;
    int ended;
    int clear_end = 0;
    if (size >= MPS_START_CODE_BYTES) {
        kind = MPSDEL_CheckDelim(data);
        if (kind == MPS_END) {
            if (track->end_at < 0) {
                track->end_at =
                    sfd_stream_read_total(sfd, stream) + MPS_START_CODE_BYTES;
            }
            work->at_end = 1;
            // @hack redundant: the test of sfd_is_concat_play, which
            // sfd_skips_system_end covers
            if (sfd_is_concat_play(sfd) == 0 &&
                sfd_skips_system_end(sfd) == 0) {
                if (track->outputs[SFD_OUTPUT_AUDIO] != SFD_NO_STREAM) {
                    SFBUF_SetTermFlg(sfd, track->outputs[SFD_OUTPUT_AUDIO], 1);
                }
                if (track->outputs[SFD_OUTPUT_VIDEO] != SFD_NO_STREAM) {
                    SFBUF_SetTermFlg(sfd, track->outputs[SFD_OUTPUT_VIDEO], 1);
                }
                if (track->outputs[SFD_OUTPUT_PRIVATE] != SFD_NO_STREAM) {
                    SFBUF_SetTermFlg(sfd, track->outputs[SFD_OUTPUT_PRIVATE],
                                     1);
                }
                return 0;
            }
        } else if (kind != 0) {
            clear_end = 1;
        }
    } else {
        kind = 0;
    }
    if (clear_end) {
        work->at_end = 0;
    }
    if (total < MPS_START_CODE_BYTES) {
        sfd_mps_check_end(sfd, &ended);
        if (ended) {
            return 0;
        }
    }
    if (size < HEADER_INPUT && (kind == MPS_PACK || kind == MPS_PACKET)) {
        sfd_mps_check_end(sfd, 0);
        return 0;
    }
    return 1;
}

// prepare the outputs together, once the input is prepared and filled
static void sfd_mps_update_prepared(SfdHandle *sfd)
{
    SfdTrack *track = &sfd->tracks[SFD_TRACK_SYSTEM];
    int prepared = 0;
    if (track->outputs[SFD_OUTPUT_AUDIO] != SFD_NO_STREAM) {
        prepared = SFBUF_GetPrepFlg(sfd, track->outputs[SFD_OUTPUT_AUDIO]);
    }
    if (track->outputs[SFD_OUTPUT_VIDEO] != SFD_NO_STREAM) {
        prepared |= SFBUF_GetPrepFlg(sfd, track->outputs[SFD_OUTPUT_VIDEO]);
    }
    if (track->outputs[SFD_OUTPUT_PRIVATE] != SFD_NO_STREAM) {
        prepared |= SFBUF_GetPrepFlg(sfd, track->outputs[SFD_OUTPUT_PRIVATE]);
    }
    if (prepared != 1 && SFBUF_GetPrepFlg(sfd, track->input) == 1 &&
        sfd_mps_is_filled(sfd)) {
        sfd_mps_set_outputs_prepared(sfd, 1);
    }
}

#define SFD_ERR_MPS_CREATE ((int)0xff000d08)
#define SFD_ERR_MPS_ERR_FUNC ((int)0xff000d09)

int sfd_mps_create(SfdHandle *sfd)
{
    SfdMpsWork *work = &sfd->system;
    MpsHandle *mps;
    sfd->tracks[SFD_TRACK_SYSTEM].work = work;
    sfd_mps_work_init(work);
    mps = MPS_Create();
    if (mps == 0) {
        return SFLIB_SetErr(0, SFD_ERR_MPS_CREATE);
    }
    if (MPS_SetErrFn(mps, sfd_mps_error, sfd) != 0) {
        MPS_Destroy(mps);
        return SFLIB_SetErr(0, SFD_ERR_MPS_ERR_FUNC);
    }
    work->mps = mps;
    return 0;
}

#define SFD_ERR_MPS_DESTROY ((int)0xff000d0a)

int sfd_mps_destroy(SfdHandle *sfd)
{
    SfdMpsWork *work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    if (MPS_Destroy(work->mps) != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_MPS_DESTROY);
    }
    return 0;
}

// skip a sector of zeros or scan to the next pack, packet or end code. keep a
// partial start code unless it ends at the supply boundary
static void sfd_mps_skip_length(SfdHandle *sfd, const unsigned char *data,
                                int size, int *skip)
{
    const unsigned char *byte;
    int sector;
    int count;
    int zero;
    int i;
    *skip = 0;
    sector = sfd->prm.sector_size;
    if (size >= sector + MPS_START_CODE_BYTES - 1) {
        zero = 1;
        byte = data;
        for (i = 0; i < sector; i++) {
            if (*byte++ != 0) {
                zero = 0;
                break;
            }
        }
        if (zero) {
            *skip = sector;
            return;
        }
    }
    count = 0;
    while (size >= MPS_START_CODE_BYTES) {
        if (MPSDEL_CheckDelim(data) & (MPS_PACK | MPS_PACKET | MPS_END)) {
            *skip = count;
            return;
        }
        count++;
        data++;
        size--;
    }
    if (size > 0 && size < MPS_START_CODE_BYTES &&
        sfd_mps_at_buffer_end(sfd, data + size)) {
        count += size;
    }
    *skip = count;
}

// a video channel switch waits for a sequence or group start code. these IDs
// are the final byte of each code
#define SEQUENCE_HEADER_ID (MPV_SEQUENCE_HEADER_CODE & 0xff)
#define GROUP_START_ID (MPV_GROUP_START_CODE & 0xff)

static __inline int sfd_mps_is_access_point(const unsigned char *data)
{
    if (data[3] == SEQUENCE_HEADER_ID) {
        return 1;
    }
    return data[3] == GROUP_START_ID;
}

// copy packets from the selected video stream and discard the rest.
// sfd_mps_first_video makes the initial selection. SFD_COND_VIDEO_CHANNEL can
// switch streams
int sfd_mps_video_packet(SfdHandle *sfd, int number, const unsigned char *data,
                         int size, __int64 time)
{
    SfdMpsWork *work;
    int wanted;
    int switching;
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 0) {
        return TAKEN;
    }
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    if (work->video == NO_NUMBER) {
        work->video = sfd_mps_first_video(sfd, number);
    }
    if (work->video_first == NO_NUMBER) {
        work->video_first = number;
    }
    wanted = SFSET_GetCond(sfd, SFD_COND_VIDEO_CHANNEL);
    if (wanted != SFD_ANY_CHANNEL) {
        if (SFSET_GetCond(sfd, SFD_COND_SWITCH_AT_WRAP) != 0) {
            switching = number < work->video_last;
        } else {
            switching = number == work->video_first;
        }
        if (switching && work->video != wanted &&
            size >= MPV_START_CODE_BYTES && data[0] == 0 && data[1] == 0 &&
            data[2] == 1 && sfd_mps_is_access_point(data)) {
            work->video = wanted;
        }
    }
    work->video_last = number;
    if (work->video != number) {
        return TAKEN;
    }
    return sfd_mps_write(
        sfd, sfd->tracks[SFD_TRACK_SYSTEM].outputs[SFD_OUTPUT_VIDEO], data,
        size, time);
}

// copy a private packet to the channel's SJ and notify its callbacks. drop the
// packet if the channel has no SJ
static int sfd_mps_write_private(SfdHandle *sfd, int channel,
                                 const unsigned char *data, int size)
{
    int stream = sfd->tracks[SFD_TRACK_SYSTEM].outputs[SFD_OUTPUT_PRIVATE];
    SfdStreamOutput output;
    SJ_OBJ *sj;
    SfdOutputFunc notify;
    SfdMpsStreamFunc copied;
    void *object;
    int result;
    if (stream == SFD_NO_STREAM) {
        return TAKEN;
    }
    SFBUF_GetUoch(sfd, stream, channel, &output);
    // @hack spelling: output's fields go into sj, notify, copied and object
    // before the sj test. the test and later uses could read output directly
    sj = output.sj;
    notify = output.notify;
    copied = output.copied;
    object = output.object;
    if (sj == 0) {
        return TAKEN;
    }
    result = sfd_mps_sj_write(sj, data, size);
    if (result == TAKEN) {
        if (notify != 0) {
            notify(sfd, channel);
        }
        if (copied != 0) {
            copied(object, channel);
        }
    }
    return result;
}

// bytes per second per mux rate unit in a pack header
#define MUX_RATE_UNIT 50

// save the first movie's stream counts, rates and timing once audio has a
// timestamp. first_audio_pts is the difference between the current and saved
// audio timestamps
static void sfd_mps_save_state(SfdHandle *sfd)
{
    SfdInfo *info = sfd->info.info;
    SfdMpsWork *work;
    SfdInfoSystem *saved;
    if (info == 0) {
        return;
    }
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    if (work->joins > 0) {
        return;
    }
    saved = &info->system;
    // @hack redundant: saved == 0, as a field's address is never 0
    if (saved == 0) {
        return;
    }
    if (work->audio_time_now == _I64_MAX) {
        return;
    }
    sfd->clock.first_audio_pts = work->audio_time_now - saved->audio_time;
    if (saved->part.set == 0) {
        saved->part.byte_rate = sfd->movie.mux_rate * MUX_RATE_UNIT;
        saved->part.fixed = sfd->movie.fixed;
        saved->videos = work->videos;
        saved->audios = work->audios;
        saved->first_pts = sfd->clock.first_pts;
        saved->audio_time = work->audio_time;
        saved->video_first = work->video_first;
        saved->audio_first = work->audio_first;
    }
}

// save the headers for sfd_mps_restore. the system header's stream bounds
// distinguish audio from video
static void sfd_mps_save_header(SfdHandle *sfd, MpsHandle *mps,
                                const unsigned char *data, int size)
{
    SfdInfo *info = sfd->info.info;
    SfdMpsWork *work;
    SfdInfoSystem *saved;
    SfdMpsHeaders *headers;
    MpsSystemInfo system;
    unsigned char *to;
    int count;
    if (info == 0) {
        return;
    }
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    if (work->joins > 0) {
        return;
    }
    saved = &info->system;
    // @hack redundant: saved == 0, as a field's address is never 0
    if (saved == 0) {
        return;
    }
    if (saved->part.set != 0) {
        return;
    }
    headers = &saved->headers;
    MPS_GetLastSysHd(mps, &system);
    count = size < SFD_MPS_HEADER_SIZE ? size : SFD_MPS_HEADER_SIZE;
    if (system.video_bound > 0) {
        headers->video_size = count;
        to = headers->video;
    } else if (system.audio_bound > 0) {
        headers->audio_size = count;
        to = headers->audio;
    } else {
        return;
    }
    UTY_MemcpyByte(to, data, count);
}

// restore the first movie's saved headers, stream choices and timestamps. this
// only applies before the first join. this build never calls SFD_TRACK_SEEK
int sfd_mps_restore(SfdHandle *sfd)
{
    SfdInfo *info = sfd->info.info;
    SfdMpsWork *work;
    SfdInfoSystem *saved;
    int result;
    if (info != 0) {
        work = sfd->tracks[SFD_TRACK_SYSTEM].work;
        if (work->joins <= 0) {
            saved = &info->system;
            // @hack redundant: saved != 0, as a field's address is never 0
            if (saved != 0 && saved->part.set != 0) {
                SFHDS_ReprocessHdr(sfd);
                result = sfd_mps_decode_saved(work, saved, sfd);
                if (result != 0) {
                    return result;
                }
                work->video_first = saved->video_first;
                work->audio_first = saved->audio_first;
                sfd->clock.first_pts = saved->first_pts;
                work->audio_time = saved->audio_time;
            }
        }
    }
    return 0;
}

#define SFD_ERR_MPS_PACKET_HEADER ((int)0xff000d06)
#define SFD_ERR_PACKET_LENGTH ((int)0xff000d0e)

// route the packet to its stream's SJ or dispatch by packet kind. left counts
// available bytes at data. a longer payload must wait.
//
// *taken receives the handler's result. *size counts payload bytes consumed, or
// 0 if the packet must wait. return 0 or an error
static int sfd_mps_packet(SfdHandle *sfd, const unsigned char *data, int left,
                          int *size, int *taken)
{
    SfdMpsWork *work;
    MpsPacket packet;
    int id;
    int data_size;
    int result;
    MpsHandle *mps;
    *size = 0;
    *taken = NO_ROOM;
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    result = 0;
    mps = work->mps;
    // MPS already decoded the packet header
    if (MPS_GetPketHd(mps, &packet) != 0) {
        result = SFLIB_SetErr(sfd, SFD_ERR_MPS_PACKET_HEADER);
    }
    id = packet.stream_id;
    data_size = packet.size;
    if (data_size < 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_PACKET_LENGTH);
    }
    if (data_size == 0) {
        // @hack redundant: *size is already 0
        *size = 0;
        *taken = TAKEN;
        return 0;
    }
    if (left < data_size) {
        sfd_mps_check_end(sfd, 0);
        return 0;
    }
    if (work->streams[id - MPS_STREAM_FIRST] != 0) {
        // @hack spelling: object and func are read from work before
        // sfd_mps_sj_write. both reads could follow that call
        void *object = work->object;
        SfdMpsStreamFunc func = work->func;
        int copied = sfd_mps_sj_write(work->streams[id - MPS_STREAM_FIRST],
                                      data, data_size);
        if (copied == TAKEN && func != 0) {
            func(object, id);
        }
        *taken = copied;
    } else {
        // @bug memory: MPS_KIND_OTHER reads the function pointer one entry past
        // the end of sfd_mps_packet_funcs
        *taken = sfd_mps_packet_funcs[packet.kind](sfd, packet.channel, data,
                                                   data_size, packet.pts);
    }
    switch (*taken) {
    case NO_ROOM:
        break;
    case TAKEN:
        *size = data_size;
        break;
    default:
        result = *taken;
        break;
    }
    return result;
}

// byte offset of the Sofdec header within its pack
#define HEADER_PACK_BYTES                                                      \
    (MPS_PACK_BYTES + MPS_START_CODE_BYTES + MPS_LENGTH_BYTES)
// private channel that receives the entire Sofdec header pack
#define HEADER_CHANNEL 0

// copy a private packet to its channel, unless it holds a Sofdec header
int sfd_mps_private_packet(SfdHandle *sfd, int number,
                           const unsigned char *data, int size, __int64 time)
{
    int kept;
    if (SFHDS_SetHdr(sfd, number, data, size, &kept) != 0) {
        if (kept != 0) {
            sfd_mps_write_private(sfd, HEADER_CHANNEL, data - HEADER_PACK_BYTES,
                                  size + HEADER_PACK_BYTES);
        }
        return TAKEN;
    }
    return sfd_mps_write_private(sfd, number, data, size);
}

static void sfd_mps_prepare(SfdHandle *sfd)
{
    int audios;
    int videos;
    sfd_mps_count_streams(sfd, &audios, &videos);
    sfd_mps_update_prepared(sfd);
    sfd_mps_update_info(sfd);
    sfd_mps_update_conds(sfd);
    sfd_mps_save_state(sfd);
}

#define SFD_ERR_MPS_DECODE ((int)0xff000d03)

// consume one packet with its headers, headers alone, an end code or stray
// bytes. size and total have the same meaning as in sfd_mps_check_front.
//
// *used counts all bytes consumed. *stray counts bytes outside packets,
// excluding one sector starting at a skipped end code. return 0 or an error
static int sfd_mps_parse(SfdHandle *sfd, const unsigned char *data, int size,
                         int total, int *used, int *stray)
{
    SfdMpsWork *work;
    MpsHandle *mps;
    int result;
    int kind;
    int length;
    int kinds;
    int ended;
    int packet_size;
    int taken;
    *used = 0;
    *stray = 0;
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    result = 0;
    mps = work->mps;
    if (sfd_mps_check_front(sfd, data, size, total) == 0) {
        return 0;
    }
    if (size >= MPS_START_CODE_BYTES) {
        kind = MPSDEL_CheckDelim(data);
    } else {
        kind = 0;
    }
    mps_set_unk_ec_f0(mps, SFSET_GetCond(sfd, SFD_COND_87),
                      SFSET_GetCond(sfd, SFD_COND_88));
    mps_set_packet_callback(
        mps, (MpsPacketFunc)SFSET_GetCond(sfd, SFD_COND_PACKET_CALLBACK),
        (void *)SFSET_GetCond(sfd, SFD_COND_PACKET_OBJECT));
    if (MPS_DecHd(mps, data, size, &length, &kinds) != 0) {
        result = SFLIB_SetErr(sfd, SFD_ERR_MPS_DECODE);
    }
    if (kinds & MPS_SYSTEM) {
        sfd_mps_save_header(sfd, mps, data, size);
    }
    if (kinds == MPS_END && sfd_is_concat_play(sfd) != 0) {
        ((SfdMpsWork *)sfd->tracks[SFD_TRACK_SYSTEM].work)->joins++;
        *used = MPS_START_CODE_BYTES;
        work->skipped = MPS_START_CODE_BYTES;
    } else if (kinds == MPS_END && sfd_skips_system_end(sfd) != 0) {
        *used = MPS_START_CODE_BYTES;
        work->skipped = MPS_START_CODE_BYTES;
    } else if (kind == 0) {
        sfd_mps_skip_length(sfd, data, size, stray);
        *used = *stray;
        if (*stray > 0 && work->skipped >= 0) {
            if (work->skipped >= sfd->prm.sector_size) {
                work->skipped += *stray;
            } else if (work->skipped + *stray > sfd->prm.sector_size) {
                *stray = work->skipped - sfd->prm.sector_size + *stray;
                work->skipped = sfd->prm.sector_size + *stray;
            } else {
                work->skipped += *stray;
                *stray = 0;
            }
        }
    } else if ((kinds & MPS_PACKET) == 0) {
        // headers alone wait for their packet until size passes a sector
        sfd_mps_check_end(sfd, &ended);
        if (ended == 0 && size > sfd->prm.sector_size) {
            if (length > 0) {
                *used = length;
                *stray = length;
            } else {
                *used = 1;
                *stray = 1;
            }
        }
    } else {
        // @hack spelling: data and size advance past the headers before
        // sfd_mps_packet. the call could take data + length and size - length
        data += length;
        size -= length;
        result = sfd_mps_packet(sfd, data, size, &packet_size, &taken);
        if (taken == TAKEN) {
            *used = length + packet_size;
        }
        work->skipped = NOT_SKIPPING;
    }
    return result;
}

// consume and count as much input as possible. return the first error or 0
static int sfd_mps_read(SfdHandle *sfd)
{
    SfdStreamSpans spans;
    int used;
    int stray;
    int result = 0;
    int read = 0;
    int stray_total = 0;
    // @hack spelling: each stream call result goes into failed before result
    // takes it. result alone can hold the value
    int failed;
    int stream;
    int total;
    do {
        if (sfd->finish_requested != 0) {
            break;
        }
        stream = sfd->tracks[SFD_TRACK_SYSTEM].input;
        failed = SFBUF_RingGetRead(sfd, stream, &spans);
        if (failed != 0) {
            result = failed;
            break;
        }
        total = spans.pair.first.len + spans.pair.second.len;
        result = sfd_mps_parse(sfd, spans.pair.first.data, spans.pair.first.len,
                               total, &used, &stray);
        if (result != 0) {
            break;
        }
        if (used == 0) {
            break;
        }
        stream = sfd->tracks[SFD_TRACK_SYSTEM].input;
        failed = SFBUF_RingAddRead(sfd, stream, used);
        if (failed != 0) {
            result = failed;
            break;
        }
        stray_total += stray;
        read += used;
    } while (read < INT_MAX);
    sfd_mps_count_bytes(sfd, read, stray_total);
    return result;
}

static int sfd_mps_exec(SfdHandle *sfd)
{
    SfdMpsWork *work;
    MpsHandle *mps;
    int result;
    if (sfd_mps_outputs_ended(sfd) == 1) {
        return 0;
    }
    work = sfd->tracks[SFD_TRACK_SYSTEM].work;
    // @hack spelling: mps takes work->mps before the SFSET_GetCond calls.
    // mps_set_system_callback could receive work->mps directly
    mps = work->mps;
    mps_set_system_callback(
        mps, (MpsSystemFunc)SFSET_GetCond(sfd, SFD_COND_SYSTEM_CALLBACK),
        (void *)SFSET_GetCond(sfd, SFD_COND_SYSTEM_OBJECT));
    result = sfd_mps_read(sfd);
    if (sfd->stat == SFD_STAT_PREPARING) {
        sfd_mps_prepare(sfd);
    }
    return result;
}

int sfd_mps_exec_server(SfdHandle *sfd)
{
    return sfd_mps_exec(sfd);
}
