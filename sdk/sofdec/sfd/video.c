// the video track reads one unit between start codes. presentation timing
// determines whether MPV decodes or skips each picture. decoded frames leave in
// presentation order

#include <sj.h>
#include <string.h>
#include <limits.h>
#include <stddef.h>
#include "sofdec/mpv/header.h"
#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/sfd/video.h"
#include "sofdec/uty.h"

// the start codes that reading may resume at, by MPV_DELIM_ kinds:
// SfdVideoWork.resume_codes is SEQUENCE_CODES while the track waits for a
// sequence header, GROUP_CODES where a group start will do, and PICTURE_CODES
// once it reads on
#define SEQUENCE_CODES (MPV_DELIM_SEQUENCE | MPV_DELIM_END)
#define GROUP_CODES (SEQUENCE_CODES | MPV_DELIM_GROUP)
#define PICTURE_CODES (GROUP_CODES | MPV_DELIM_PICTURE)
// those that open headers
#define HEADER_CODES (MPV_DELIM_SEQUENCE | MPV_DELIM_GROUP | MPV_DELIM_PICTURE)
// the most of a start code that can lie before the end of a span
#define CODE_LOOKBEHIND (MPV_START_CODE_BYTES - 1)
#define TEMPORAL_REFERENCES 0x400 // a temporal reference has 10 bits
#define MACROBLOCK_SIZE 16 // in pixels a side
#define PITCH_ALIGNMENT 32 // a plane's pitch is a multiple of it, in bytes
#define LUMA_PER_CHROMA 2 // a chroma plane has half the width and height
// number of blocks of size unit needed to hold n
#define UNITS(n, unit) (((n) + ((unit) - 1)) / (unit))
// a joined movie's length until the audio track has counted its samples
#define AUDIO_LENGTH_UNKNOWN (-1)

// how one rate's drop-frame timecodes count frames. each minute skips dropped
// numbers, but the first of each block doesn't
typedef struct SfdDropFrameTable {
    int per_hour;
    int per_block; // in block_minutes minutes
    int first_minute; // in a minute that doesn't skip
    int per_minute; // in one that does
    int first_second; // in the first second of one that does
    int per_second;
    int block_minutes;
    int dropped;
} SfdDropFrameTable;

// the functions of SFD_COND_SIZE_CALLBACK and SFD_COND_SEQUENCE_CALLBACK
typedef int (*SfdSizeCallback)(void *object, int width, int height);
typedef void (*SfdSequenceCallback)(void *object, unsigned char *data,
                                    int size);

int sfd_video_init(void);
int sfd_video_finish(void);
int sfd_video_exec(SfdHandle *sfd);
int sfd_video_create(SfdHandle *sfd);
int sfd_video_destroy(SfdHandle *sfd);
int sfd_video_standby(SfdHandle *sfd);
int sfd_video_no_write(SfdHandle *sfd);
int sfd_video_get_frame(SfdHandle *sfd, SfdFrameInfo **out, int *id);
int sfd_video_release(SfdHandle *sfd, SfdFrameInfo *frame, int id);
int sfd_video_seek(SfdHandle *sfd);

// what SFD_SetMpvPara keeps for the handles made after it. a handle destroyed
// leaves its own here, for its rebuild
static unsigned char *sfd_kept_frames[SFD_REFERENCE_FRAMES];
static SfdVideoParam sfd_kept_sizes;
static unsigned char *sfd_kept_pool[SFD_FRAME_POOL];
#define VIDEO_DECODERS 8 // in sfd_mpv_work
static unsigned char
    sfd_mpv_work[(VIDEO_DECODERS + 1) * MPV_WORK_PAGE + MPV_WORK_ALIGNMENT];
// user data pool saved when a handle is destroyed, alongside its frames
static unsigned char *sfd_kept_user_data_base;
static int sfd_kept_user_data_size;
static int sfd_kept_user_data_count;

static int sfd_video_nothing(SfdHandle *sfd)
{
    return 0;
}

const SfdTrackFunc SFD_tr_vd_mpv[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_video_init,     (SfdTrackFunc)sfd_video_finish,
    (SfdTrackFunc)sfd_video_exec,     (SfdTrackFunc)sfd_video_create,
    (SfdTrackFunc)sfd_video_destroy,  (SfdTrackFunc)sfd_video_standby,
    (SfdTrackFunc)sfd_video_nothing,  (SfdTrackFunc)sfd_video_nothing,
    (SfdTrackFunc)sfd_video_nothing,  (SfdTrackFunc)sfd_video_no_write,
    (SfdTrackFunc)sfd_video_no_write, (SfdTrackFunc)sfd_video_get_frame,
    (SfdTrackFunc)sfd_video_release,  (SfdTrackFunc)sfd_video_seek,
};

// the frames a second that a timecode counts, by frame rate code
const int sfd_frame_counts[SFD_FRAME_RATE_CODES] = {
#include "sofdec/sfd/video/sfd_frame_counts.inc"
};

const SfdDropFrameTable sfd_drop_frame_2997 = {
#include "sofdec/sfd/video/sfd_drop_frame_2997.inc"
};

const SfdDropFrameTable sfd_drop_frame_5994 = {
#include "sofdec/sfd/video/sfd_drop_frame_5994.inc"
};

int unread_d1fadc; // sfd_video_init clears it, and nothing reads it

void SFD_SetMpvPara(SfdVideoParam *sizes, unsigned char **frames,
                    unsigned char **pool)
{
    int i;
    sfd_kept_sizes = *sizes;
    sfd_kept_sizes.references = 0;
    sfd_kept_sizes.output = 0;
    sfd_kept_frames[0] = SFD_ALIGNED(frames[0]);
    sfd_kept_frames[1] = SFD_ALIGNED(frames[1]);
    for (i = 0; i < SFD_FRAME_POOL; i++) {
        if (i < sizes->nfrm_pool_wk) {
            sfd_kept_pool[i] = SFD_ALIGNED(pool[i]);
        } else {
            sfd_kept_pool[i] = 0;
        }
    }
}

void sfd_picture_planes(unsigned char *data, int width, int height,
                        MpvFrame *planes)
{
    int luma_units, chroma_units; // pitches in units of PITCH_ALIGNMENT
    int rows; // of macroblocks
    planes->planes[2] = data;
    width = UNITS(width, MACROBLOCK_SIZE) * MACROBLOCK_SIZE;
    luma_units = UNITS(width, PITCH_ALIGNMENT);
    planes->luma_pitch = luma_units * PITCH_ALIGNMENT;
    chroma_units = UNITS(width / LUMA_PER_CHROMA, PITCH_ALIGNMENT);
    planes->chroma_pitch = chroma_units * PITCH_ALIGNMENT;
    rows = UNITS(height, MACROBLOCK_SIZE);
    planes->planes[0] =
        data + rows * MACROBLOCK_SIZE * (luma_units * PITCH_ALIGNMENT);
    planes->planes[1] =
        planes->planes[0] + rows * MACROBLOCK_SIZE / LUMA_PER_CHROMA *
                                (chroma_units * PITCH_ALIGNMENT);
}

#define SFD_ERR_SET_MPV_COND ((int)0xff000181)
#define SFD_ERR_MPV_COND ((int)0xff000f12)

int SFD_SetMpvCond(SfdHandle *sfd, int id, int value)
{
    MpvHandle *decoder;
    if (sfd == 0) {
        decoder = 0;
    } else {
        SfdVideoWork *video;
        if (SFLIB_CheckHn(sfd) != 0) {
            return SFLIB_SetErr(0, SFD_ERR_SET_MPV_COND);
        }
        video = sfd->tracks[SFD_TRACK_VIDEO].work;
        decoder = video->decoder;
    }
    if (id == MPV_COND_LUMA_OFFSET) {
        value = 0;
    }
    if (MPV_SetCond(decoder, id, value) != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_MPV_COND);
    }
    return 0;
}

int sfd_get_decoder_options(SfdHandle *sfd, int *values, int size)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    int count, i;
    if (decoder == 0) {
        return 0;
    }
    count = size / sizeof(int) > MPV_CONDITIONS ? MPV_CONDITIONS
                                                : size / sizeof(int);
    for (i = 0; i < count; i++) {
        mpv_get_cond(decoder, i, &values[i]);
    }
    return count;
}

void sfd_set_decoder_options(SfdHandle *sfd, int *values, int count)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    int i;
    if (decoder == 0) {
        return;
    }
    for (i = 0; i < count; i++) {
        MPV_SetCond(decoder, i, values[i]);
    }
}

int sfd_video_finish(void)
{
    MPV_Finish();
    return 0;
}

// decode the sequence header the game gives, where the stream has given none,
// and read on from the next group start
static void sfd_video_decode_given_sequence(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    SJCK chunk;
    int used;
    chunk.data = (unsigned char *)SFSET_GetCond(sfd, SFD_COND_SEQUENCE_DATA);
    chunk.len = SFSET_GetCond(sfd, SFD_COND_SEQUENCE_SIZE);
    if (chunk.data != 0 && chunk.len != 0 &&
        video->resume_codes == SEQUENCE_CODES) {
        if (mpv_decode_chunk(decoder, &chunk, &used) == 0) {
            video->reference_state = SFD_REFERENCES_NONE;
            video->resume_codes = GROUP_CODES;
        }
    }
}

// count the spans as one continuous buffer. return the byte offset of p, or 0
// if neither span contains it
static int sfd_spans_offset(SfdSpanPair *pair, unsigned char *p)
{
    int offset;
    if (pair->first.data <= p && p < pair->first.data + pair->first.len) {
        offset = p - pair->first.data;
    } else if (pair->second.data <= p &&
               p < pair->second.data + pair->second.len) {
        offset = p - pair->second.data + pair->first.len;
    } else {
        offset = 0;
    }
    return offset;
}

// return 0, or report and return SFD_ERR_VIDEO_STREAM_FULL when the stream has
// less room than a sector
static int sfd_video_check_room(SfdHandle *sfd)
{
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    int held = sfd_stream_data_bytes(sfd, stream);
    if (sfd_stream_buffer_size(sfd, stream) - held < sfd->prm.sector_size) {
        return SFLIB_SetErr(sfd, SFD_ERR_VIDEO_STREAM_FULL);
    }
    return 0;
}

// return the first start code in pair of a kind in mask, or null, and set *code
// to its MPV_DELIM_ kinds, or 0. it finds one across the seam of the spans
static unsigned char *sfd_spans_find_code(SfdSpanPair *pair, int mask,
                                          int *code)
{
    unsigned char *p;
    unsigned char seam[2 * MPV_START_CODE_BYTES];
    int head, tail, i;
    *code = 0;
    p = MPV_SearchDelim(pair->first.data, pair->first.len, mask);
    if (p != 0) {
        *code = MPV_CheckDelim(p);
        return p;
    }
    if (pair->second.len == 0) {
        return 0;
    }
    head =
        pair->first.len < CODE_LOOKBEHIND ? pair->first.len : CODE_LOOKBEHIND;
    tail =
        pair->second.len < CODE_LOOKBEHIND ? pair->second.len : CODE_LOOKBEHIND;
    memcpy(seam, pair->first.data + pair->first.len - head, head);
    memcpy(seam + head, pair->second.data, tail);
    for (i = 0; i < head + tail - CODE_LOOKBEHIND; i++) {
        int found = MPV_CheckDelim(&seam[i]);
        if (found & mask) {
            *code = found;
            return pair->first.data + pair->first.len - head + i;
        }
    }
    p = MPV_SearchDelim(pair->second.data, pair->second.len, mask);
    if (p != 0) {
        *code = MPV_CheckDelim(p);
        return p;
    }
    return 0;
}

// the same for the last start code
static unsigned char *sfd_spans_find_last_code(SfdSpanPair *pair, int mask,
                                               int *code)
{
    unsigned char *p;
    unsigned char seam[2 * MPV_START_CODE_BYTES];
    int head, tail, i;
    *code = 0;
    if (pair->second.len != 0) {
        p = MPV_BsearchDelim(pair->second.data + pair->second.len,
                             pair->second.len, mask);
        if (p != 0) {
            *code = MPV_CheckDelim(p);
            return p;
        }
        head = pair->first.len < CODE_LOOKBEHIND ? pair->first.len
                                                 : CODE_LOOKBEHIND;
        tail = pair->second.len < CODE_LOOKBEHIND ? pair->second.len
                                                  : CODE_LOOKBEHIND;
        memcpy(seam, pair->first.data + pair->first.len - head, head);
        memcpy(seam + head, pair->second.data, tail);
        for (i = 0; i < head + tail - CODE_LOOKBEHIND; i++) {
            int found = MPV_CheckDelim(&seam[i]);
            if (found & mask) {
                *code = found;
                return pair->first.data + pair->first.len - head + i;
            }
        }
    }
    p = MPV_BsearchDelim(pair->first.data + pair->first.len, pair->first.len,
                         mask);
    if (p != 0) {
        *code = MPV_CheckDelim(p);
        return p;
    }
    return 0;
}

// set *chunk to the first span of what the stream holds
static void sfd_video_get_chunk(SfdHandle *sfd, SJCK *chunk)
{
    SfdStreamSpans spans;
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    if (SFBUF_RingGetRead(sfd, stream, &spans) != 0) {
        chunk->data = 0;
        chunk->len = 0;
    } else {
        *chunk = spans.pair.first;
    }
}

// note the sequence end code at the head of the stream, if it is the first, in
// the track's end_at and in SFD_TIME_END
static void sfd_video_mark_end(SfdHandle *sfd)
{
    SfdTime *end = &sfd->clock.times[SFD_TIME_END];
    // @hack spelling: local stream loads the input before the end_at test. the
    // call could name sfd->tracks[SFD_TRACK_VIDEO].input directly
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    if (sfd->tracks[SFD_TRACK_VIDEO].end_at < 0) {
        sfd->tracks[SFD_TRACK_VIDEO].end_at =
            sfd_stream_read_total(sfd, stream) + MPV_START_CODE_BYTES;
    }
    if (end->time < 0) {
        *end = sfd->clock.times[SFD_TIME_LATEST];
    }
}

#define NO_AUDIO_RATE 44100 // for a handle whose audio track isn't ADXT's

// consume the next ADXT sample count and return the movie's duration in
// SFD_TIME_START ticks. an empty ADXT queue returns AUDIO_LENGTH_UNKNOWN
static int sfd_movie_take_length_by_audio(SfdHandle *sfd)
{
    int samples, rate, length;
    int start_unit;
    if (sfd->prm.tables->tables[SFD_TRACK_AUDIO] != SFD_tr_ad_adxt) {
        samples = 0;
        rate = NO_AUDIO_RATE;
    } else if (sfd_concat_get_samples(sfd, &samples, &rate) == 0) {
        return AUDIO_LENGTH_UNKNOWN;
    }
    // @hack spelling: start_unit is read before the add to samples_joined. the
    // read could follow the add
    start_unit = sfd->clock.times[SFD_TIME_START].unit;
    sfd->clock.samples_joined += samples;
    length = UTY_MulAbDivC(sfd->clock.samples_joined, start_unit, rate) -
             sfd->clock.concat_time;
    if (length < 0) {
        length = 0;
    }
    return length;
}

// flag a discontinuity if the timecode fails to advance past SFD_TIME_LATEST or
// jumps ahead by at least SFD_COND_TIMECODE_GAP seconds
static int sfd_timecode_discontinuous(SfdHandle *sfd)
{
    SfdTimecode timecode;
    int unit, time, latest;
    int gap;
    if (sfd->clock.times[SFD_TIME_LATEST].valid == 0) {
        return 0;
    }
    timecode = sfd->clock.timecode;
    SFTIM_Tc2Time(&timecode, &time, &unit);
    SFTIM_Tc2Time(&sfd->clock.times[SFD_TIME_LATEST].timecode, &latest, &unit);
    // @hack spelling: the gap is computed before the early return, though only
    // the final test needs it
    gap = SFSET_GetCond(sfd, SFD_COND_TIMECODE_GAP) * unit;
    if (time <= latest) {
        return 1;
    }
    return time >= latest + gap;
}

// the rates whose timecodes drop here, in SFD_FPS_UNIT
#define FPS_29_97 29970
#define FPS_59_94 59940

// recover the group timecode from a picture's timestamp in SFD_PTS_RATE ticks
// and its temporal reference. leave temporal_reference and shown unchanged in
// *out
static void sfd_pts_to_timecode(int rate, __int64 time, int drop, int reference,
                                SfdTimecode *out)
{
    int per_second = sfd_frame_rates[rate];
    int fps = sfd_frame_counts[rate];
    int fields = sfd_scale64(time, per_second * 2, SFD_PTS_RATE * SFD_FPS_UNIT);
    int frames;
    int hours, minutes, seconds;
    out->rate = rate;
    out->field = fields & 1;
    out->drop = drop;
    frames = (fields >> 1) - reference;
    frames = frames > 0 ? frames : 0;
    if (drop != 0 && (per_second == FPS_29_97 || per_second == FPS_59_94)) {
        const SfdDropFrameTable *table = per_second == FPS_29_97
                                             ? &sfd_drop_frame_2997
                                             : &sfd_drop_frame_5994;
        int blocks;
        hours = frames / table->per_hour;
        frames %= table->per_hour;
        blocks = frames / table->per_block;
        frames %= table->per_block;
        if (frames < table->first_minute) {
            minutes = 0;
            seconds = frames / table->per_second;
            frames %= table->per_second;
        } else {
            int in_minute;
            frames -= table->first_minute;
            minutes = frames / table->per_minute + 1;
            in_minute = frames % table->per_minute;
            if (in_minute < table->first_second) {
                seconds = 0;
                frames = in_minute + table->dropped;
            } else {
                in_minute -= table->first_second;
                seconds = in_minute / table->per_second + 1;
                frames = in_minute % table->per_second;
            }
        }
        minutes += blocks * table->block_minutes;
    } else {
        seconds = frames / fps;
        frames %= fps;
        minutes = seconds / 60;
        seconds %= 60;
        hours = minutes / 60;
        minutes %= 60;
    }
    out->hours = hours;
    out->minutes = minutes;
    out->seconds = seconds;
    out->frames = frames;
}

// advance *out to the next picture's timecode. leave its temporal_reference and
// shown fields unchanged
static void sfd_timecode_next(SfdTimecode *in, SfdTimecode *out)
{
    int rate = in->rate;
    int fields = in->shown + in->field;
    int fps = sfd_frame_counts[rate];
    int frames = in->frames + in->temporal_reference + fields / 2 + 1;
    int parity = fields % 2;
    int seconds = in->seconds + frames / fps;
    int minutes, hours;
    frames %= fps;
    minutes = in->minutes + seconds / 60;
    seconds %= 60;
    hours = in->hours + minutes / 60;
    minutes %= 60;
    // @bug arithmetic: at a drop-frame boundary, only frame numbers 0 and 1
    // advance, and both become 2. the result can be two frames early, or four
    // at 59.94 fps. this affects movie durations derived from video and group
    // timecodes inferred without a timestamp
    if (in->drop != 0 && seconds == 0 && minutes % SFD_KEPT_MINUTES != 0 &&
        (frames == 0 || frames == 1)) {
        frames = SFD_DROPPED_FRAMES;
    }
    out->rate = rate;
    out->drop = in->drop;
    out->hours = hours;
    out->minutes = minutes;
    out->seconds = seconds;
    out->frames = frames;
    out->field = parity;
}

// set SFD_TIME_START, once, to the time of the group read
static void sfd_time_set_start(SfdHandle *sfd)
{
    SfdTime *start = &sfd->clock.times[SFD_TIME_START];
    SfdTimecode timecode;
    int time, unit;
    if (start->valid != 0) {
        return;
    }
    timecode = sfd->clock.timecode;
    timecode.temporal_reference = 0;
    SFTIM_Tc2Time(&timecode, &time, &unit);
    start->timecode = timecode;
    start->time = time;
    start->unit = unit;
    start->valid = 1;
}

// store the picture's time in SFD_TIME_CURRENT. update SFD_TIME_LATEST too if
// the new time equals or exceeds the previous maximum
static void sfd_time_set_current(SfdHandle *sfd)
{
    SfdTime *latest = &sfd->clock.times[SFD_TIME_LATEST];
    SfdTime *current = &sfd->clock.times[SFD_TIME_CURRENT];
    SfdTimecode timecode = sfd->clock.timecode;
    int time, unit;
    SFTIM_Tc2Time(&timecode, &time, &unit);
    current->timecode = timecode;
    current->time = time - sfd->clock.times[SFD_TIME_START].time;
    current->unit = unit;
    current->valid = 1;
    if (latest->time <= current->time) {
        *latest = *current;
    }
}

// return 1 where the decoder lacks a reference that coding_type needs
static __inline int sfd_video_lacks_reference_inline(SfdHandle *sfd,
                                                     int coding_type)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    int lacks = 0;
    switch (video->reference_state) {
    case SFD_REFERENCES_NONE:
        if (coding_type == SFD_PICTURE_P || coding_type == SFD_PICTURE_B) {
            lacks = 1;
        }
        break;
    case SFD_REFERENCES_ONE:
        if (coding_type == SFD_PICTURE_B) {
            lacks = 1;
        }
        break;
    }
    return lacks;
}

static int sfd_video_lacks_reference(SfdHandle *sfd, int coding_type)
{
    return sfd_video_lacks_reference_inline(sfd, coding_type);
}

// move reference_state on for the picture read, by its group and by whether it
// is skipped
static void sfd_video_update_reference_state(SfdHandle *sfd, MpvPicture *header,
                                             int skipped)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    int state = video->reference_state;
    int closed, broken;
    if (video->group_started != 0) {
        MPV_GetLinkFlg(video->decoder, &closed, &broken);
        if (closed == 1) {
            state = SFD_REFERENCES_BOTH;
        } else if ((sfd->clock.times[SFD_TIME_FIRST].valid == 0 &&
                    SFSET_GetCond(sfd, SFD_COND_OPEN_START_BROKEN) == 1) ||
                   broken == 1) {
            state = SFD_REFERENCES_NONE;
        }
    }
    if (skipped == 1) {
        if (header->coding_type == SFD_PICTURE_I ||
            header->coding_type == SFD_PICTURE_P) {
            state = SFD_REFERENCES_NONE;
        }
    } else if (state == SFD_REFERENCES_NONE) {
        state = SFD_REFERENCES_ONE;
    } else if (state == SFD_REFERENCES_ONE) {
        state = SFD_REFERENCES_BOTH;
    }
    video->reference_state = state;
}

// return 1 where the video still skips to sfd->info.time, and the picture read
// comes before it
static int sfd_video_before_skip_time(SfdHandle *sfd)
{
    if (sfd->info.time < 0) {
        return 0;
    }
    if (sfd->clock.times[SFD_TIME_FIRST].valid != 0) {
        return 0;
    }
    if (UTY_CmpTime(sfd->info.time, sfd->info.unit,
                    sfd->clock.times[SFD_TIME_CURRENT].time,
                    sfd->clock.times[SFD_TIME_CURRENT].unit) == 0) {
        return 1;
    }
    return 0;
}

static __inline int sfd_video_type_disabled_inline(SfdHandle *sfd,
                                                   int coding_type)
{
    int enabled;
    switch (coding_type) {
    case SFD_PICTURE_I:
        enabled = sfd->conds[SFD_COND_DECODE_I];
        break;
    case SFD_PICTURE_P:
        enabled = sfd->conds[SFD_COND_DECODE_P];
        break;
    case SFD_PICTURE_B:
        enabled = sfd->conds[SFD_COND_DECODE_B];
        break;
    default:
        return 1;
    }
    if (enabled == 0) {
        return 1;
    }
    return 0;
}

static int sfd_video_type_disabled(SfdHandle *sfd, int coding_type)
{
    return sfd_video_type_disabled_inline(sfd, coding_type);
}

// return 1, and count it, where the picture in chunk is an empty B or P picture
// and SFD_COND_DECODE_EMPTY is 0
static int sfd_video_check_empty(SfdHandle *sfd, int coding_type, SJCK *chunk)
{
    int empty;
    if (SFSET_GetCond(sfd, SFD_COND_DECODE_EMPTY) != 0) {
        return 0;
    }
    if (coding_type == SFD_PICTURE_B) {
        empty = MPV_IsEmptyBpic(chunk->data, chunk->len,
                                sfd->movie.mb_height * sfd->movie.mb_width);
        if (empty != 0) {
            sfd->counts.empty_b_skipped++;
        }
        return empty;
    }
    if (coding_type == SFD_PICTURE_P) {
        empty = mpv_is_droppable_p_picture(chunk->data, chunk->len,
                                           sfd->movie.mb_height *
                                               sfd->movie.mb_width);
        if (empty != 0) {
            sfd->counts.empty_p_skipped++;
        }
        return empty;
    }
    return 0;
}

// a picture's pitches in bytes by width, and its macroblock rows by height
#define LUMA_PITCH(width)                                                      \
    (UNITS(UNITS(width, MACROBLOCK_SIZE) * MACROBLOCK_SIZE, PITCH_ALIGNMENT) * \
     PITCH_ALIGNMENT)
#define CHROMA_PITCH(width)                                                    \
    (UNITS(UNITS(width, MACROBLOCK_SIZE) * MACROBLOCK_SIZE / LUMA_PER_CHROMA,  \
           PITCH_ALIGNMENT) *                                                  \
     PITCH_ALIGNMENT)
#define MACROBLOCK_ROWS(height) UNITS(height, MACROBLOCK_SIZE)
#define NO_PICTURE_FREE (-1)

// prepare a decode request in a free picture slot. a second field reuses the
// first field's slot. for I and P pictures, the old future reference becomes
// the past reference and the new picture becomes the future reference. return 0
// or NO_PICTURE_FREE
static int sfd_video_prepare_decode(MpvDecodeRequest *request, SfdHandle *sfd,
                                    MpvPicture *header, SfdPicture **picture)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    if (video->first_field != 0) {
        *picture = video->first_field;
    } else {
        *picture = SFMPVF_AllocFrm(sfd);
        if (*picture == 0) {
            sfd->counts.no_free_picture = 1;
            return NO_PICTURE_FREE;
        }
    }
    (*picture)->header = *header;
    (*picture)->pts = video->last_pts;
    if (sfd->prm.buffer_format == SFD_BUFFER_PLANAR) {
        int height, luma_bytes, chroma_bytes;
        unsigned char *data;
        int width;
        if ((header->coding_type == SFD_PICTURE_I ||
             header->coding_type == SFD_PICTURE_P) &&
            video->first_field == 0) {
            sfd_picture_drop_reference(video->past);
            video->past = video->future;
            video->future = *picture;
        }
        width = header->width;
        height = header->height;
        request->references[0].luma_pitch = LUMA_PITCH(width);
        request->references[0].chroma_pitch = CHROMA_PITCH(width);
        data = video->past->data;
        request->references[0].planes[2] = data;
        luma_bytes =
            MACROBLOCK_ROWS(height) * MACROBLOCK_SIZE * LUMA_PITCH(width);
        request->references[0].planes[0] = data + luma_bytes;
        chroma_bytes = MACROBLOCK_ROWS(height) * MACROBLOCK_SIZE /
                       LUMA_PER_CHROMA * CHROMA_PITCH(width);
        request->references[0].planes[1] =
            request->references[0].planes[0] + chroma_bytes;
        request->references[1].luma_pitch = LUMA_PITCH(width);
        request->references[1].chroma_pitch = CHROMA_PITCH(width);
        data = video->future->data;
        request->references[1].planes[2] = data;
        request->references[1].planes[0] = data + luma_bytes;
        request->references[1].planes[1] =
            request->references[1].planes[0] + chroma_bytes;
    } else {
        MpvFrame *frame_planes;
        if (header->coding_type == SFD_PICTURE_I ||
            header->coding_type == SFD_PICTURE_P) {
            video->past_frame ^= 1;
            video->future_frame ^= 1;
            video->future = *picture;
        }
        frame_planes = video->frame_planes;
        request->references[0] = frame_planes[video->past_frame];
        request->references[1] = frame_planes[video->future_frame];
    }
    request->output = (*picture)->data;
    request->picture = &(*picture)->header;
    request->faults = 0;
    request->recoveries = 0;
    sfd->counts.no_free_picture = 0;
    return 0;
}

// in planar mode, P pictures inherit fault and recovery counts from the past
// reference. B pictures inherit both references' counts. otherwise return zeros
static void sfd_video_reference_faults(SfdHandle *sfd, SfdVideoWork *video,
                                       int *faults, int *recoveries)
{
    if (sfd->prm.buffer_format == SFD_BUFFER_PLANAR) {
        switch (video->header.coding_type) {
        case SFD_PICTURE_P:
            *faults = video->past->faults;
            *recoveries = video->past->recoveries;
            return;
        case SFD_PICTURE_B:
            *faults = video->future->faults + video->past->faults;
            *recoveries = video->future->recoveries + video->past->recoveries;
            return;
        }
    }
    *faults = 0;
    *recoveries = 0;
}

// set SFD_TIME_FIRST, once, to the picture read, or to its group's start where
// B pictures may come before it
static void sfd_time_set_first(SfdHandle *sfd)
{
    SfdTime *first = &sfd->clock.times[SFD_TIME_FIRST];
    SfdTimecode timecode;
    int time, unit;
    if (first->valid != 0) {
        return;
    }
    timecode = sfd->clock.times[SFD_TIME_CURRENT].timecode;
    if (sfd_video_lacks_reference_inline(sfd, SFD_PICTURE_B) == 0 &&
        sfd_video_type_disabled_inline(sfd, SFD_PICTURE_B) == 0) {
        timecode.temporal_reference = 0;
    }
    SFTIM_Tc2Time(&timecode, &time, &unit);
    first->timecode = timecode;
    first->time = time - sfd->clock.times[SFD_TIME_START].time;
    first->unit = unit;
    first->valid = 1;
}

static void sfd_video_count_written(SfdHandle *sfd)
{
    SJ_OBJ *sj;
    int written, read;
    sfd_stream_get_sj(sfd, sfd->tracks[SFD_TRACK_VIDEO].input, &sj);
    if (sj != 0) {
        sfd_sj_get_totals(sj, &written, &read);
        sfd->counts.video_written =
            sfd_total_widen(sfd->counts.video_written, written);
    }
}

// return 0 where SFD_SetMpvPara kept every frame a handle needs, else -1
int sfd_video_check_buffers(void)
{
    int count = sfd_kept_sizes.nfrm_pool_wk;
    int i;
    if (count <= 0 || count > SFD_FRAME_POOL) {
        return -1;
    }
    if (sfd_kept_sizes.references == 0 || sfd_kept_sizes.output == 0) {
        for (i = 0; i < SFD_REFERENCE_FRAMES; i++) {
            if (sfd_kept_frames[i] == 0) {
                return -1;
            }
        }
        for (i = 0; i < count; i++) {
            if (sfd_kept_pool[i] == 0) {
                return -1;
            }
        }
    }
    return 0;
}

// MPV's error function, with the handle as object. it leaves the two codes for
// a stream without a start code to the track's reads, which report them only
// when MPV took nothing
void sfd_video_decoder_error(void *object, int code)
{
    switch (code) {
    case MPV_END_OF_INPUT:
    case MPV_MISSED_DELIMITER:
    // @hack redundant: case 0 handles a code MPV never hands its error
    // function. the two cases above are enough
    case 0:
        break;
    default:
        SFLIB_SetErr(object, code);
    }
}

// stop the decoder for good, as mpv_request_stop says. nothing calls it
int sfd_video_standby(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    if (decoder != 0) {
        mpv_request_stop(decoder);
    }
    return 0;
}

#define SFD_ERR_VIDEO_WRITE ((int)0xff000f0d)

int sfd_video_no_write(SfdHandle *sfd)
{
    return SFLIB_SetErr(sfd, SFD_ERR_VIDEO_WRITE);
}

// set *out to picture's frame, and hold it until sfd_video_release
static void sfd_video_hand_out(SfdHandle *sfd, SfdPicture *picture,
                               SfdFrameInfo **out)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdFrameSlot *slot = sfd_frame_of_picture(sfd, picture);
    *out = &slot->frame;
    slot->stat = SFD_SLOT_HELD;
    video->picture = picture;
    (*out)->width = picture->header.width;
    (*out)->height = picture->header.height;
    (*out)->mb_width = picture->header.mb_width;
    (*out)->mb_height = picture->header.mb_height;
    (*out)->coding_type = picture->header.coding_type;
    (*out)->shown_time = picture->shown_time;
    (*out)->time_unit = picture->time_unit;
    (*out)->buffer_format = sfd->prm.buffer_format;
    (*out)->image = picture->data;
    (*out)->faults = picture->faults;
    (*out)->recoveries = picture->recoveries;
    (*out)->movie = picture->movie;
    (*out)->movie_time = picture->movie_time;
    (*out)->run_time = picture->run_time;
    (*out)->user_data = picture->user_data;
    (*out)->chromapos[0] = picture->header.chromapos[0];
    (*out)->chromapos[1] = picture->header.chromapos[1];
    if (picture->header.chromapos[0] == 0) {
        (*out)->format.mpeg = MPV_MPEG_2;
    } else {
        (*out)->format.mpeg = MPV_MPEG_1;
    }
    (*out)->format.pts = picture->pts;
    (*out)->format.pstruct = picture->header.pstruct;
    (*out)->format.chroma_format = picture->header.chroma_format;
    (*out)->format.bit_rate = picture->header.bit_rate;
    (*out)->format.vbv_size = picture->header.vbv_size;
    (*out)->format.unk_20 = picture->header.unk_50;
    (*out)->format.unk_22 = picture->header.unk_52;
    (*out)->format.progressive = picture->header.progressive;
    (*out)->format.unk_25 = picture->header.unk_56;
    (*out)->format.unk_26 = picture->header.unk_57;
    (*out)->format.aspect_ratio = picture->header.aspect_ratio;
    (*out)->format.constrained = picture->header.constrained;
    (*out)->format.unk_29[0] = picture->header.unk_5b;
    (*out)->format.unk_29[1] = picture->header.unk_5c;
    (*out)->format.unk_29[2] = picture->header.unk_5d;
    (*out)->format.unk_29[3] = picture->header.unk_5e;
    (*out)->format.unk_29[4] = picture->header.unk_5f;
    (*out)->format.unk_29[5] = picture->header.unk_60;
    (*out)->format.unk_29[6] = picture->header.unk_61;
    (*out)->format.unk_29[7] = picture->header.unk_62;
    (*out)->format.unk_29[8] = picture->header.unk_63;
    (*out)->format.unk_29[9] = picture->header.unk_64;
}

static __inline void sfd_user_data_clear(SfdUserDataPool *pool)
{
    int i;
    pool->base = 0;
    pool->count = 0;
    pool->size = 0;
    pool->next = 0;
    pool->next_size = 0;
    for (i = 0; i < SFD_USER_DATA_BLOCKS; i++) {
        pool->blocks[i].data = 0;
        pool->blocks[i].len = 0;
    }
}

#define SFD_ERR_TOO_FEW_USER_DATA_BLOCKS ((int)0xff000f1d)

// cut the pool into count blocks of size bytes: MPV's, then each picture's
static int sfd_user_data_pool_init(SfdHandle *sfd, unsigned char *base,
                                   int count, int size)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdUserDataPool *pool = &video->user_data;
    int i;
    if (base == 0 || count == 0 || size == 0) {
        sfd_user_data_clear(pool);
        return 0;
    }
    if (count < sfd->prm.nfrm_pool_wk + SFD_USER_DATA_EXTRA_BLOCKS) {
        return SFLIB_SetErr(sfd, SFD_ERR_TOO_FEW_USER_DATA_BLOCKS);
    }
    // @hack spelling: stores to the pool fields interleave with the steps past
    // MPV's block. all the stores could come ahead of those steps
    pool->base = base;
    pool->next = base;
    pool->count = count;
    base += size;
    pool->size = size;
    count--;
    pool->next_size = 0;
    for (i = 0;
         i < (count < SFD_USER_DATA_BLOCKS ? count : SFD_USER_DATA_BLOCKS);
         i++) {
        pool->blocks[i].data = base;
        base += size;
        pool->blocks[i].len = 0;
    }
    return 0;
}

#define SFD_ERR_MPV_INIT ((int)0xff000f01)
#define SFD_ERR_MPV_SECTION_ORDER ((int)0xff000f13)

int sfd_video_init(void)
{
    int result = MPV_Init(VIDEO_DECODERS, sfd_mpv_work);
    if (result != 0) {
        if (result == MPV_ERR_SECTION_ORDER) {
            result = SFD_ERR_MPV_SECTION_ORDER;
        } else {
            result = SFD_ERR_MPV_INIT;
        }
        return SFLIB_SetErr(0, result);
    }
    memset(&sfd_kept_sizes, 0, sizeof(sfd_kept_sizes));
    memset(sfd_kept_frames, 0, sizeof(sfd_kept_frames));
    memset(sfd_kept_pool, 0, sizeof(sfd_kept_pool));
    unread_d1fadc = 0;
    return 0;
}

// start once prefill_bytes have arrived, the supply has provided a full buffer
// or the input has ended. variable-rate video needs no prefill
static int sfd_video_prefilled(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    int rate, supplied;
    if (SFBUF_GetTermFlg(sfd, stream) == 1) {
        return 1;
    }
    if (sfd->header.valid != 0 && sfd->header.video.fixed == 0) {
        return 1;
    }
    MPV_GetBitRate(decoder, &rate);
    if (rate == MPV_BIT_RATE_VARIABLE) {
        return 1;
    }
    if (sfd_stream_written_total(sfd, SFD_STREAM_VIDEO) >=
        video->prefill_bytes) {
        return 1;
    }
    supplied = SFTRN_IsSetup(sfd, SFD_TRACK_SYSTEM) != 0 ? SFD_STREAM_SYSTEM
                                                         : SFD_STREAM_VIDEO;
    if (sfd_stream_written_total(sfd, supplied) >=
        sfd_stream_buffer_size(sfd, supplied)) {
        return 1;
    }
    return 0;
}

// end the output after decoding finishes and only the game's held picture, if
// any, remains. clear SFD_COND_VIDEO if the decoder produced no pictures
static void sfd_video_check_end(SfdHandle *sfd)
{
    int waiting = SFMPVF_GetNumFrm(sfd);
    if (waiting == SFMPVF_ENDED ||
        (SFMPVF_IsTermDec(sfd) != 0 &&
         (waiting == 0 ||
          (sfd->frame_api == SFD_FRAME_API_FRAMES && waiting == 1 &&
           sfd->counts.frames_got > sfd->counts.frames_released)))) {
        SFBUF_SetTermFlg(sfd, sfd->tracks[SFD_TRACK_VIDEO].outputs[SFD_OUTPUT],
                         1);
        if (sfd->counts.decoded == 0) {
            SFSET_SetCond(sfd, SFD_COND_VIDEO, 0);
        }
    }
}

// return 1 if the start code at p can't end the current unit. a boundary needs
// a complete code in pair. the first group after a sequence header and the
// first picture after either header belong to the current unit
static int sfd_mark_cannot_end(SfdSpanPair *pair, int codes, unsigned char *p)
{
    unsigned char word[MPV_START_CODE_BYTES];
    unsigned char *first;
    int past;
    // @hack spelling: separate tests cover the head and the bytes just after
    // it. a single p >= pair->first.data test could cover both
    if (p == 0 || p == pair->first.data) {
        return 1;
    }
    if (p > pair->first.data && p - pair->first.data <= CODE_LOOKBEHIND) {
        return 1;
    }
    if (p >= pair->first.data && p < pair->first.data + pair->first.len) {
        past = p + MPV_START_CODE_BYTES - (pair->first.data + pair->first.len);
        if (past > 0) {
            if (past > pair->second.len) {
                return 1;
            }
            memcpy(word, p, MPV_START_CODE_BYTES - past);
            memcpy(word + MPV_START_CODE_BYTES - past, pair->second.data, past);
        } else {
            memcpy(word, p, MPV_START_CODE_BYTES);
        }
    } else {
        if (p < pair->second.data ||
            p >= pair->second.data + pair->second.len) {
            return 1;
        }
        past =
            p + MPV_START_CODE_BYTES - (pair->second.data + pair->second.len);
        if (past > 0) {
            return 1;
        }
        memcpy(word, p, MPV_START_CODE_BYTES);
    }
    // @hack spelling: the search writes its code into codes, which nothing
    // reads afterward. a separate local could receive it
    switch (MPV_CheckDelim(word)) {
    case MPV_DELIM_GROUP:
        if (codes & MPV_DELIM_SEQUENCE) {
            first = sfd_spans_find_code(pair, MPV_DELIM_GROUP, &codes);
            if (first == 0 || first == p) {
                return 1;
            }
        }
        break;
    case MPV_DELIM_PICTURE:
        if (codes & (MPV_DELIM_SEQUENCE | MPV_DELIM_GROUP)) {
            first = sfd_spans_find_code(pair, MPV_DELIM_PICTURE, &codes);
            if (first == 0 || first == p) {
                return 1;
            }
        }
        break;
    case MPV_DELIM_SEQUENCE:
    case MPV_DELIM_END:
        return 0;
    default:
        return 1;
    }
    return 0;
}

// return the length of the joined movie, up to the picture after its latest, or
// 0 before a picture is read
static int sfd_movie_length_by_video(SfdHandle *sfd)
{
    SfdTimecode timecode;
    int time, unit;
    if (sfd->clock.times[SFD_TIME_LATEST].valid == 0) {
        return 0;
    }
    sfd_timecode_next(&sfd->clock.times[SFD_TIME_LATEST].timecode, &timecode);
    timecode.temporal_reference = 0;
    SFTIM_Tc2Time(&timecode, &time, &unit);
    return time - sfd->clock.times[SFD_TIME_START].time;
}

static void sfd_video_skip_end_codes(SfdHandle *sfd, SJ_OBJ *sj)
{
    SJCK chunk;
    sj->vtbl->GetChunk(sj, SJ_LIN_DATA, MPV_START_CODE_BYTES, &chunk);
    while (chunk.len == MPV_START_CODE_BYTES &&
           MPV_CheckDelim(chunk.data) == MPV_DELIM_END) {
        sj->vtbl->PutChunk(sj, SJ_LIN_FREE, &chunk);
        sfd_stream_count_read(sfd, sfd->tracks[SFD_TRACK_VIDEO].input,
                              MPV_START_CODE_BYTES);
        sfd->counts.video_read += MPV_START_CODE_BYTES;
        sj->vtbl->GetChunk(sj, SJ_LIN_DATA, MPV_START_CODE_BYTES, &chunk);
    }
    sj->vtbl->UngetChunk(sj, SJ_LIN_DATA, &chunk);
}

// return the time of header's picture from the clock's first_pts, in
// SFD_PTS_RATE, given the stamp of the packet it starts in. the first picture
// under a stamp takes the stamp's time, and gives it in *last. the ones after
// it are timed by count's frames. new_group marks a group's first picture
static __int64 sfd_pts_count_elapsed(SfdClock *clock, SfdStampCount *count,
                                     SfdPtsEntry *pts, MpvPicture *header,
                                     int new_group, __int64 *last)
{
    int reference = header->temporal_reference;
    int per_second = sfd_frame_rates[header->frame_rate];
    __int64 elapsed;
    int frames;
    if (clock->first_pts < 0) {
        __int64 first = pts->time - (__int64)reference *
                                        (SFD_PTS_RATE * SFD_FPS_UNIT) /
                                        per_second;
        clock->first_pts = first > 0 ? first : 0;
    }
    elapsed = pts->time - clock->first_pts;
    elapsed = elapsed > 0 ? elapsed : 0;
    // the stamps are told apart by their low 32 bits
    if ((int)count->last.time != (int)pts->time) {
        count->last = *pts;
        count->reference = reference;
        count->frames_before = 0;
        // the future picture, read already, shows at least a frame after a B
        // picture
        count->group_frames = header->coding_type == SFD_PICTURE_B;
        *last = pts->time;
        return elapsed;
    }
    if (new_group != 0) {
        count->frames_before += count->group_frames + 1;
        count->group_frames = 0;
        count->reference = 0;
    }
    frames = reference - count->reference;
    count->group_frames =
        count->group_frames > frames ? count->group_frames : frames;
    elapsed += (__int64)(count->frames_before + frames) *
               (SFD_PTS_RATE * SFD_FPS_UNIT) / per_second;
    if (elapsed <= 0) {
        return 0;
    }
    return elapsed;
}

#define FIELDS_UNREAD (-1) // for a picture of SfdClock.references

// accumulate extra fields in display order. a B picture with extra fields
// delays the future reference, which has already been decoded, so recalculate
// that reference's display time
static void sfd_video_set_timecode(SfdHandle *sfd, MpvPicture *header,
                                   int new_group)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdReferenceFields *references = sfd->clock.references;
    int i, index, end;
    sfd->clock.timecode.rate = header->frame_rate;
    sfd->clock.timecode.drop = header->drop;
    sfd->clock.timecode.hours = header->hours;
    sfd->clock.timecode.minutes = header->minutes;
    sfd->clock.timecode.seconds = header->seconds;
    sfd->clock.timecode.frames = header->pictures;
    sfd->clock.timecode.temporal_reference = header->temporal_reference;
    sfd->clock.timecode.shown = header->shown;
    // @hack redundant: the field count below replaces this initial zero
    sfd->clock.timecode.field = 0;
    if (new_group != 0) {
        for (i = 0; i < SFD_REFERENCE_FIELDS; i++) {
            references[i].shown = FIELDS_UNREAD;
        }
        references[0].before = FIELDS_UNREAD;
    } else if (header->coding_type == SFD_PICTURE_I ||
               header->coding_type == SFD_PICTURE_P) {
        // the B pictures displayed between the previous reference and this
        // picture follow this picture in the stream
        //
        // @bug memory: outside planar mode, future stays null until the first I
        // or P picture is decoded. reaching this branch earlier dereferences
        // null. this build uses planar buffers
        i = video->future->header.temporal_reference;
        end = header->temporal_reference;
        if (end < i) {
            end += TEMPORAL_REFERENCES;
        }
        for (i++; i < end; i++) {
            references[i % SFD_REFERENCE_FIELDS].shown = FIELDS_UNREAD;
        }
    }
    index = header->temporal_reference % SFD_REFERENCE_FIELDS;
    references[index].shown = sfd->clock.timecode.shown;
    if (new_group != 0) {
        references[index].before = 0;
    } else if (header->temporal_reference == 0 &&
               references[0].before == FIELDS_UNREAD) {
        references[0].before = 0;
    } else {
        // start from the nearest known picture earlier in display order
        int at = index + SFD_REFERENCE_FIELDS - 1;
        for (i = 0; i < SFD_REFERENCE_FIELDS; i++, at--) {
            int before = at % SFD_REFERENCE_FIELDS;
            if (references[before].shown != FIELDS_UNREAD) {
                references[index].before =
                    references[before].before + references[before].shown;
                break;
            }
        }
    }
    sfd->clock.timecode.field = references[index].before;
    if (header->coding_type == SFD_PICTURE_B && references[index].shown != 0) {
        SfdPicture *future;
        SfdTime *time;
        int after =
            video->future->header.temporal_reference % SFD_REFERENCE_FIELDS;
        references[after].before =
            references[index].before + references[index].shown;
        video->future->time.timecode.field = references[after].before;
        future = video->future;
        {
            int ticks, unit;
            SFTIM_Tc2Time(&future->time.timecode, &ticks, &unit);
            future->time.time = ticks - sfd->clock.times[SFD_TIME_START].time;
            future->time.unit = unit;
        }
        future->time.valid = 1;
        if (sfd->clock.times[SFD_TIME_LATEST].time <= future->time.time) {
            sfd->clock.times[SFD_TIME_LATEST] = future->time;
        }
        future = video->future;
        time = &future->time;
        future->time_unit = time->unit;
        future->shown_time = sfd->clock.concat_time -
                             sfd->clock.times[SFD_TIME_FIRST].time + time->time;
        future->movie_time = time->time;
        future->run_time = sfd->clock.concat_time + time->time;
        if (sfd->clock.latest_time < future->shown_time) {
            sfd->clock.latest_time = future->shown_time;
            sfd->clock.latest_unit = future->time_unit;
        }
    }
}

// derive each group's timecode from its first picture timestamp. without a
// timestamp, advance one picture from SFD_TIME_LATEST. if no earlier time
// exists, start at zero or keep the group timecode when an information block is
// available
static void sfd_video_reckon_timecode(SfdHandle *sfd, MpvPicture *header,
                                      __int64 time, int new_group)
{
    int reference = header->temporal_reference;
    int rate = header->frame_rate;
    if (new_group != 0 && time >= 0) {
        sfd_pts_to_timecode(rate, time, header->drop, reference,
                            &sfd->clock.timecode);
    } else if (sfd->clock.times[SFD_TIME_LATEST].valid == 0) {
        if (sfd->info.info == 0) {
            sfd->clock.timecode.drop = 0;
            sfd->clock.timecode.hours = 0;
            sfd->clock.timecode.minutes = 0;
            sfd->clock.timecode.seconds = 0;
            sfd->clock.timecode.frames = 0;
            sfd->clock.timecode.rate = rate;
        }
    } else if (new_group != 0) {
        sfd_timecode_next(&sfd->clock.times[SFD_TIME_LATEST].timecode,
                          &sfd->clock.timecode);
        sfd->clock.references[0].before = sfd->clock.timecode.field;
        // @bug memory: unlike the other indices, reference isn't reduced modulo
        // SFD_REFERENCE_FIELDS. a value at or above that limit writes past
        // references into the hook state or later fields of the handle
        sfd->clock.references[reference].before = sfd->clock.timecode.field;
    } else {
        sfd->clock.timecode.rate =
            sfd->clock.times[SFD_TIME_LATEST].timecode.rate;
        sfd->clock.timecode.drop =
            sfd->clock.times[SFD_TIME_LATEST].timecode.drop;
        sfd->clock.timecode.hours =
            sfd->clock.times[SFD_TIME_LATEST].timecode.hours;
        sfd->clock.timecode.minutes =
            sfd->clock.times[SFD_TIME_LATEST].timecode.minutes;
        sfd->clock.timecode.seconds =
            sfd->clock.times[SFD_TIME_LATEST].timecode.seconds;
        sfd->clock.timecode.frames =
            sfd->clock.times[SFD_TIME_LATEST].timecode.frames;
    }
}

// return the video part of the information block, or null without a block or
// past the first of a run of movies
static __inline SfdInfoVideo *sfd_video_info(SfdHandle *sfd)
{
    SfdInfo *info = sfd->info.info;
    SfdVideoWork *video;
    if (info == 0) {
        return 0;
    }
    video = sfd->tracks[SFD_TRACK_VIDEO].work;
    if (video->movies_ended > 0) {
        return 0;
    }
    return &info->video;
}

#define BIT_RATE_BYTES 50 // bytes/s per bit rate unit in the header

// keep the first sequence header, in chunk, for a seek to decode again
static void sfd_video_keep_sequence(SfdHandle *sfd, int bit_rate, SJCK *chunk)
{
    SfdInfoVideo *info = sfd_video_info(sfd);
    SfdSequenceHeader *sequence;
    if (info == 0 || info->part.set != 0) {
        return;
    }
    sequence = &info->sequence;
    sequence->size = chunk->len < SFD_SEQUENCE_HEADER_SIZE
                         ? chunk->len
                         : SFD_SEQUENCE_HEADER_SIZE;
    UTY_MemcpyByte(sequence->data, chunk->data, sequence->size);
    if (bit_rate == MPV_BIT_RATE_VARIABLE) {
        info->part.byte_rate = 0;
        info->part.fixed = 0;
    } else {
        info->part.byte_rate = bit_rate * BIT_RATE_BYTES;
        info->part.fixed = 1;
    }
    info->start = sfd->clock.times[SFD_TIME_START];
    info->part.set = 1;
}

// the skip hook overrides SFD's lateness test. a B picture is late once the
// clock passes its display time minus SFD_COND_DECODE_TIME. later pictures need
// I and P references, so their deadline uses the next estimated I picture
static int sfd_video_check_late(SfdHandle *sfd, int coding_type)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdClock *clock = &sfd->clock;
    int time, unit, now, now_unit;
    int decode_time, decode_unit;
    if (clock->times[SFD_TIME_FIRST].valid == 0) {
        time = 0;
    } else {
        time = clock->concat_time - clock->times[SFD_TIME_FIRST].time +
               clock->times[SFD_TIME_CURRENT].time;
    }
    unit = clock->times[SFD_TIME_CURRENT].unit;
    if (clock->skip_hook != 0) {
        return clock->skip_hook(sfd, coding_type, time, unit);
    }
    if (coding_type == SFD_PICTURE_I) {
        SFTIM_UpdateItime(clock, time);
    }
    if (coding_type == SFD_PICTURE_I || coding_type == SFD_PICTURE_P) {
        time = SFTIM_GetNextItime(clock, time);
    }
    if (SFTIM_GetSpeed(sfd) <= SFD_NORMAL_SPEED &&
        video->late_skips >= sfd->conds[SFD_COND_LATE_SKIPS]) {
        return 0;
    }
    sfd_time_now(sfd, &now, &now_unit);
    if (now < 0) {
        return 0;
    }
    decode_unit = sfd->conds[SFD_COND_DECODE_UNIT];
    decode_time = sfd->conds[SFD_COND_DECODE_TIME];
    if (UTY_CmpTime(now, now_unit, time - decode_time * unit / decode_unit,
                    unit) != 0) {
        return 0;
    }
    video->late_skips++;
    return 1;
}

#define SFD_ERR_MPV_SKIP ((int)0xff000f07)

// pass the slices of the picture read, and count it skipped. it returns 0, or
// reports and returns SFD_ERR_MPV_SKIP when no unit follows them in sj
static int sfd_video_skip(SfdHandle *sfd, SJ_OBJ *sj)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    SfdTime *current = &sfd->clock.times[SFD_TIME_CURRENT];
    int before, result, used;
    if (current->time < sfd->clock.times[SFD_TIME_FIRST].time) {
        sfd->clock.times[SFD_TIME_SKIPPED] = *current;
    }
    before = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT);
    result = MPV_SkipFrm(decoder, sj);
    used = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT) - before;
    // @hack redundant: MPV_SkipFrm never returns MPV_END_OF_INPUT or
    // MPV_MISSED_DELIMITER, yet each has a case. the default case could
    // cover both
    switch (result) {
    case MPV_END_OF_INPUT:
        if (used > 0) {
            result = 0;
        } else {
            result = SFLIB_SetErr(sfd, MPV_END_OF_INPUT);
        }
        break;
    case MPV_MISSED_DELIMITER:
        if (used > 0) {
            result = 0;
        } else {
            result = SFLIB_SetErr(sfd, MPV_MISSED_DELIMITER);
        }
        break;
    case 0:
        // @hack redundant: the 0 that result holds stored again
        result = 0;
        break;
    default:
        result = SFLIB_SetErr(sfd, SFD_ERR_MPV_SKIP);
        break;
    }
    sfd_stream_count_read(sfd, sfd->tracks[SFD_TRACK_VIDEO].input, used);
    sfd->counts.video_read += used;
    if (result != 0) {
        return result;
    }
    if (video->header.second_field == 0) {
        video->last_skipped = 1;
    }
    SFPLY_AddSkipPic(sfd, 1, video->header.coding_type);
    return 0;
}

// copy the current picture time and advance latest_time if the display time is
// later
static void sfd_picture_set_time(SfdHandle *sfd, SfdPicture *picture)
{
    SfdTime *time = &picture->time;
    *time = sfd->clock.times[SFD_TIME_CURRENT];
    picture->time_unit = time->unit;
    picture->shown_time = sfd->clock.concat_time -
                          sfd->clock.times[SFD_TIME_FIRST].time + time->time;
    picture->movie_time = time->time;
    picture->run_time = sfd->clock.concat_time + time->time;
    if (sfd->clock.latest_time < picture->shown_time) {
        sfd->clock.latest_time = picture->shown_time;
        sfd->clock.latest_unit = picture->time_unit;
    }
}

// treat skipped bytes as padding if the first three bytes, or all bytes of a
// shorter run, are zero. otherwise count the run in SfdCounts.video_skipped
#define SKIPPED_BYTES_TESTED 3

// skip to the next start code selected by mask. retain a possible partial start
// code at the end. return the number of bytes skipped
static int sfd_video_skip_to_code(SfdHandle *sfd, int mask)
{
    SfdStreamSpans spans;
    unsigned char *p;
    int code, size, i;
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    if (SFBUF_RingGetRead(sfd, stream, &spans) != 0) {
        return 0;
    }
    if (spans.pair.first.len == 0) {
        return 0;
    }
    p = sfd_spans_find_code(&spans.pair, mask, &code);
    if (p == 0) {
        size = spans.pair.first.len + spans.pair.second.len - CODE_LOOKBEHIND;
        size = size <= 0 ? 0 : size;
    } else if (spans.pair.first.data <= p &&
               p < spans.pair.first.data + spans.pair.first.len) {
        size = p - spans.pair.first.data;
    } else if (spans.pair.second.data <= p &&
               p < spans.pair.second.data + spans.pair.second.len) {
        size = p - spans.pair.second.data + spans.pair.first.len;
    } else {
        size = 0;
    }
    SFBUF_RingAddRead(sfd, sfd->tracks[SFD_TRACK_VIDEO].input, size);
    for (i = 0; i < (size < SKIPPED_BYTES_TESTED ? size : SKIPPED_BYTES_TESTED);
         i++) {
        unsigned char *q =
            i < spans.pair.first.len
                ? spans.pair.first.data + i
                : spans.pair.second.data - spans.pair.first.len + i;
        if (*q != 0) {
            sfd->counts.video_skipped += size;
            break;
        }
    }
    sfd->counts.video_read += size;
    return size;
}

static void sfd_video_init_pictures(SfdPicture *pictures,
                                    unsigned char **buffers, int count)
{
    int i;
    for (i = 0; i < count; i++, pictures++) {
        pictures->state = SFD_PICTURE_FREE;
        pictures->unk_4 = 0;
        SFTIM_InitTtu(&pictures->time, 0);
        pictures->data = buffers[i];
        pictures->shown_time = 0;
        pictures->time_unit = SFD_NO_UNIT;
        pictures->faults = 0;
        pictures->recoveries = 0;
        pictures->movie = 0;
        pictures->movie_time = 0;
        pictures->run_time = 0;
        pictures->frame_id = SFD_NO_FRAME_ID;
        UTY_MemsetDword(&pictures->header, -1,
                        sizeof(MpvPicture) / sizeof(int));
    }
}

#define SFD_ERR_MPV_DESTROY ((int)0xff000f0c)

int sfd_video_destroy(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    // @bug memory: video is null where the handle was made while SFD_COND_VIDEO
    // was 0
    MpvHandle *decoder = video->decoder;
    if (decoder == 0) {
        return 0;
    }
    sfd_kept_sizes = video->sizes;
    sfd_kept_frames[0] = video->frames[0];
    sfd_kept_frames[1] = video->frames[1];
    memcpy(sfd_kept_pool, video->pool, sizeof(sfd_kept_pool));
    sfd_kept_user_data_base = video->user_data.base;
    sfd_kept_user_data_count = video->user_data.count;
    sfd_kept_user_data_size = video->user_data.size;
    if (MPV_Destroy(decoder) != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_MPV_DESTROY);
    }
    video->decoder = 0;
    return 0;
}

int sfd_video_get_frame(SfdHandle *sfd, SfdFrameInfo **out, int *id)
{
    SfdPicture *picture = SFMPVF_HoldFrm(sfd);
    if (picture == 0) {
        *out = 0;
        return 0;
    }
    sfd_video_hand_out(sfd, picture, out);
    sfd->clock.frame_time = (*out)->shown_time;
    sfd->clock.frame_unit = (*out)->time_unit;
    if (sfd_frame_check_due(sfd, *out) == 0) {
        *out = 0;
        return 0;
    }
    if (sfd->frame_api == SFD_FRAME_API_IDS) {
        picture->frame_id = sfd_take_frame_id(sfd);
        *id = picture->frame_id;
    }
    return 0;
}

#define SFD_ERR_FRAME_NOT_HELD ((int)0xff000f0e)
#define SFD_ERR_FRAME_NOT_HANDED_OUT ((int)0xff000f0f)

// sfd_video_release, under the lock
static int sfd_video_release_frame(SfdHandle *sfd, SfdFrameInfo *frame, int id)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdPicture *picture;
    SfdFrameSlot *slot;
    if (sfd->frame_api == SFD_FRAME_API_IDS) {
        picture = sfd_picture_by_id(sfd, id);
        if (picture == 0) {
            return SFLIB_SetErr(sfd, SFD_ERR_FRAME_ID_UNKNOWN);
        }
        slot = sfd_frame_of_picture(sfd, picture);
    } else {
        slot = (SfdFrameSlot *)((unsigned char *)frame -
                                offsetof(SfdFrameSlot, frame));
        if (slot->stat != SFD_SLOT_HELD) {
            return SFLIB_SetErr(sfd, SFD_ERR_FRAME_NOT_HELD);
        }
        picture = sfd_picture_of_frame(sfd, frame);
        if (video->picture != picture) {
            return SFLIB_SetErr(sfd, SFD_ERR_FRAME_NOT_HANDED_OUT);
        }
    }
    slot->stat = SFD_SLOT_FREE;
    sfd_picture_release(picture);
    return 0;
}

#define SFD_ERR_SEQUENCE_RESTORE ((int)0xff000f1b)

// decode the sequence header that the information block keeps, and take its
// SFD_TIME_START. *done becomes 1 where there is one, else 0. it returns 0, or
// reports and returns SFD_ERR_SEQUENCE_RESTORE
static int sfd_video_restore_sequence(SfdHandle *sfd, SfdVideoWork *video,
                                      int *done)
{
    SfdInfoVideo *info;
    MpvHandle *decoder;
    SfdSequenceHeader *sequence;
    SJCK chunk;
    int used;
    *done = 0;
    info = sfd_video_info(sfd);
    if (info == 0 || info->part.set == 0) {
        return 0;
    }
    sequence = &info->sequence;
    decoder = video->decoder;
    sfd->clock.times[SFD_TIME_START] = info->start;
    chunk.data = sequence->data;
    chunk.len = sequence->size;
    if (mpv_decode_chunk(decoder, &chunk, &used) != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_SEQUENCE_RESTORE);
    }
    *done = 1;
    return 0;
}

#define SFD_ERR_SET_USER_DATA_POOL ((int)0xff000185)

int sfd_set_user_data_pool(SfdHandle *sfd, unsigned char *data, int count,
                           int size)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_USER_DATA_POOL);
    }
    return sfd_user_data_pool_init(sfd, data, count, size);
}

// return 1 where the output may be prepared: SFD_COND_PREP_FRAMES pictures wait
// and the stream is prefilled, or its end is decoded
static int sfd_video_is_prepared(SfdHandle *sfd)
{
    int count, wanted, ready;
    if (SFMPVF_IsTermDec(sfd) != 0) {
        return 1;
    }
    count = sfd->prm.nfrm_pool_wk;
    wanted = sfd->conds[SFD_COND_PREP_FRAMES];
    if (wanted == SFD_ALL_FRAMES || count < wanted) {
        wanted = count;
    }
    ready = SFMPVF_GetNumFrm(sfd);
    if (sfd->frame_api == SFD_FRAME_API_IDS) {
        ready += sfd->counts.frames_got;
    }
    if (ready >= wanted && sfd_video_prefilled(sfd) != 0) {
        return 1;
    }
    return 0;
}

#define MAX(a, b) ((a) < (b) ? (b) : (a))

// inspect the unit at the head of the stream. *code identifies the start code.
// *size counts bytes up to the last marked boundary, or just the start code for
// an end code or an incomplete unit. return 0 or an error if the stream can't
// fit the rest of the unit.
//
// without a start code at the head, *code stays 0. *size counts the bytes safe
// to discard and *skip is 1 if that count is positive
static int sfd_video_find_unit(SfdHandle *sfd, int *size, int *code, int *skip)
{
    SfdStreamSpans spans;
    unsigned char *p, *start, *end;
    int head, last_code, result;
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    *size = 0;
    *code = 0;
    *skip = 0;
    result = SFBUF_RingGetRead(sfd, stream, &spans);
    if (result != 0) {
        return result;
    }
    if (spans.pair.first.len == 0) {
        return 0;
    }
    p = sfd_spans_find_code(&spans.pair, PICTURE_CODES | MPV_DELIM_FIRST_SLICE,
                            &head);
    if (p != spans.pair.first.data) {
        if (p != 0) {
            *size = sfd_spans_offset(&spans.pair, p);
        } else {
            *size = MAX(spans.pair.first.len + spans.pair.second.len -
                            CODE_LOOKBEHIND,
                        0);
        }
        if (*size > 0) {
            *skip = 1;
        }
        return 0;
    }
    *code = head;
    *size = MPV_START_CODE_BYTES;
    if (head & MPV_DELIM_END) {
        return 0;
    }
    SFBUF_RingGetDlm(sfd, stream, &start, &end);
    if (sfd_mark_cannot_end(&spans.pair, head, start) != 0) {
        unsigned char *data_end;
        // @hack redundant: a null that the search below replaces unread
        start = 0;
        if (spans.pair.second.len == 0) {
            data_end = spans.pair.first.data + spans.pair.first.len;
        } else {
            data_end = spans.pair.second.data + spans.pair.second.len;
        }
        // nothing came since the last search
        if (end == data_end) {
            return sfd_video_check_room(sfd);
        }
        end = data_end;
        start =
            sfd_spans_find_last_code(&spans.pair, PICTURE_CODES, &last_code);
        SFBUF_RingSetDlm(sfd, stream, start, end);
    }
    if (start == 0) {
        return sfd_video_check_room(sfd);
    }
    // @hack spelling: head receives the code from the search and goes unread
    // afterward. that output could have a local of its own
    switch (MPV_CheckDelim(start)) {
    case MPV_DELIM_GROUP:
        if (head & MPV_DELIM_SEQUENCE) {
            p = sfd_spans_find_code(&spans.pair, MPV_DELIM_GROUP, &head);
            if (p == 0 || p == start) {
                return sfd_video_check_room(sfd);
            }
        }
        break;
    case MPV_DELIM_PICTURE:
        if (head & (MPV_DELIM_SEQUENCE | MPV_DELIM_GROUP)) {
            p = sfd_spans_find_code(&spans.pair, MPV_DELIM_PICTURE, &head);
            if (p == 0 || p == start) {
                return sfd_video_check_room(sfd);
            }
        }
        break;
    }
    *size = sfd_spans_offset(&spans.pair, start);
    return 0;
}

// end a joined movie: add its length, measured by the audio if that plays, to
// the clock's concat_time, then wait for the next movie's sequence header.
// return 0, or AUDIO_LENGTH_UNKNOWN if this needs another try
static int sfd_video_end_movie(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    int length;
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        length = sfd_movie_length_by_video(sfd);
    } else {
        length = sfd_movie_take_length_by_audio(sfd);
        if (length < 0) {
            return AUDIO_LENGTH_UNKNOWN;
        }
    }
    if (length > 0) {
        SFCON_UpdateConcatTime(sfd, length);
        video->movies_ended++;
    }
    SFTIM_InitTtu(&sfd->clock.times[SFD_TIME_START], SFD_TIME_NEVER);
    SFTIM_InitTtu(&sfd->clock.times[SFD_TIME_LATEST], SFD_TIME_UNSEEN);
    video->resume_codes = SEQUENCE_CODES;
    return 0;
}

// set *elapsed to the time of the picture that starts at picture_start, by the
// stamp the stream keeps for those bytes, or to -1 without one. *last becomes
// the stamp's time for the first picture under it, else SFD_NO_STAMP
static void sfd_video_take_picture_pts(SfdHandle *sfd,
                                       unsigned char *picture_start,
                                       MpvPicture *header, int new_group,
                                       __int64 *elapsed, __int64 *last)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    SfdPtsEntry pts;
    *elapsed = -1;
    *last = SFD_NO_STAMP;
    if (picture_start == 0) {
        return;
    }
    sfd_pts_get(sfd, stream, picture_start, &pts);
    if (pts.time < 0) {
        return;
    }
    *elapsed = sfd_pts_count_elapsed(&sfd->clock, &video->stamp, &pts, header,
                                     new_group, last);
}

// derive timecodes when SFD_COND_RECKON_TIMECODES is 1. at 0, the first
// unreliable group timecode enables the option. MPV leaves unk_57 at -1, so the
// first picture always triggers it
static void sfd_video_start_timecode(SfdHandle *sfd, MpvPicture *header,
                                     int new_group, __int64 time)
{
    int reckon = SFSET_GetCond(sfd, SFD_COND_RECKON_TIMECODES);
    if (reckon == 0) {
        if (time >= 0 || header->groups == 0 || header->unk_57 != 0 ||
            (new_group != 0 && sfd_timecode_discontinuous(sfd) != 0)) {
            SFSET_SetCond(sfd, SFD_COND_RECKON_TIMECODES, 1);
        } else {
            return;
        }
    } else if (reckon != 1) {
        return;
    }
    sfd_video_reckon_timecode(sfd, header, time, new_group);
}

// return the bytes of the pool, each frame the size of the largest picture
static __forceinline int sfd_video_pool_size(SfdVideoParam *sizes)
{
    return SFD_PICTURE_SIZE(sizes->luma_width, sizes->luma_height) *
           sizes->nfrm_pool_wk;
}

static __inline void sfd_video_set_frames(unsigned char **frames,
                                          unsigned char *base, int size)
{
    frames[0] = base;
    frames[1] = base + size;
}

static __inline int sfd_buffer_format(int format)
{
    switch (format) {
    case 1:
        return 1;
    case 2:
        return 2;
    default:
        return SFD_BUFFER_PLANAR;
    }
}

// assign one picture per pool frame at the movie's dimensions. in planar mode
// the two extra reference frames hold the initial past and future pictures.
// return 0 or report SFD_ERR_PICTURE_TOO_LARGE
static int sfd_video_layout(SfdMovieInfo *movie, SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdPicture *pictures = video->pictures;
    MpvFrame *planes = video->frame_planes;
    int width = movie->width;
    int height = movie->height;
    int chroma_units; // the pitch of Cb and Cr, by PITCH_ALIGNMENT
    int units; // the picture's SFD_PICTURE_UNITS
    int frame_width, frame_rows, frame_size, count, i;
    unsigned char *pool, *references;
    frame_width =
        UNITS(video->sizes.luma_width, MACROBLOCK_SIZE) * MACROBLOCK_SIZE;
    frame_rows = UNITS(video->sizes.luma_height, MACROBLOCK_SIZE);
    // @hack redundant: a call whose result nothing reads
    sfd_buffer_format(sfd->prm.buffer_format);
    width = UNITS(width, MACROBLOCK_SIZE) * MACROBLOCK_SIZE;
    chroma_units = UNITS(width / LUMA_PER_CHROMA, PITCH_ALIGNMENT);
    height = UNITS(height, MACROBLOCK_SIZE);
    units = SFD_PICTURE_UNITS(width, height);
    if (SFD_PICTURE_BYTES(units) * SFD_REFERENCE_FRAMES >
        SFD_PICTURE_BYTES(SFD_PICTURE_UNITS(frame_width, frame_rows)) *
            SFD_REFERENCE_FRAMES) {
        return SFLIB_SetErr(sfd, SFD_ERR_PICTURE_TOO_LARGE);
    }
    pool = video->sizes.output;
    if (pool == 0) {
        count = video->sizes.nfrm_pool_wk;
    } else {
        // SFD_SetMpvPara keeps sizes.output as null, so this never runs
        // @hack spelling: the loop works out the pool size again for each
        // count. one calculation before the loop is enough
        for (count = 1; count <= SFD_FRAME_POOL; count++) {
            if (SFD_PICTURE_BYTES(units) * count >
                sfd_video_pool_size(&video->sizes)) {
                count--;
                break;
            }
        }
        if (count < video->sizes.nfrm_pool_wk) {
            return SFLIB_SetErr(sfd, SFD_ERR_PICTURE_TOO_LARGE);
        }
        references = video->sizes.references;
        frame_size = SFD_PICTURE_BYTES(units);
        sfd_video_set_frames(video->frames, references, frame_size);
        for (i = 0; i < count; i++) {
            video->pool[i] = pool + i * frame_size;
        }
    }
    planes[0].luma_pitch = UNITS(width, PITCH_ALIGNMENT) * PITCH_ALIGNMENT;
    planes[0].chroma_pitch = chroma_units * PITCH_ALIGNMENT;
    planes[0].planes[2] = video->frames[0];
    planes[0].planes[0] = planes[0].planes[2] +
                          height * MACROBLOCK_SIZE *
                              (UNITS(width, PITCH_ALIGNMENT) * PITCH_ALIGNMENT);
    planes[0].planes[1] =
        planes[0].planes[0] + height * MACROBLOCK_SIZE / LUMA_PER_CHROMA *
                                  (chroma_units * PITCH_ALIGNMENT);
    planes[1].luma_pitch = UNITS(width, PITCH_ALIGNMENT) * PITCH_ALIGNMENT;
    planes[1].chroma_pitch = chroma_units * PITCH_ALIGNMENT;
    planes[1].planes[2] = video->frames[1];
    planes[1].planes[0] = planes[1].planes[2] +
                          height * MACROBLOCK_SIZE *
                              (UNITS(width, PITCH_ALIGNMENT) * PITCH_ALIGNMENT);
    planes[1].planes[1] =
        planes[1].planes[0] + height * MACROBLOCK_SIZE / LUMA_PER_CHROMA *
                                  (chroma_units * PITCH_ALIGNMENT);
    if (sfd->prm.buffer_format == SFD_BUFFER_PLANAR) {
        count = count < SFD_PICTURES - SFD_REFERENCE_FRAMES
                    ? count
                    : SFD_PICTURES - SFD_REFERENCE_FRAMES;
        video->picture_count = count + SFD_REFERENCE_FRAMES;
        sfd_video_init_pictures(pictures, video->frames, SFD_REFERENCE_FRAMES);
        sfd_video_init_pictures(pictures + SFD_REFERENCE_FRAMES, video->pool,
                                count);
        video->past = SFMPVF_AllocFrm(sfd);
        video->future = SFMPVF_AllocFrm(sfd);
        return 0;
    }
    count = count < SFD_PICTURES ? count : SFD_PICTURES;
    video->picture_count = count;
    sfd_video_init_pictures(pictures, video->pool, count);
    return 0;
}

// return 1 to skip this picture. a second field follows the first field's skip
// decision. other pictures advance reference_state
static int sfd_video_check_skip(SfdHandle *sfd, SJCK *chunk)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvPicture *header = &video->header;
    int coding_type, skip;
    if (SFSET_GetCond(sfd, SFD_COND_PLAY_MODE) == SFD_PLAY_HEADERS) {
        return 1;
    }
    if (SFSET_GetCond(sfd, SFD_COND_DECODE_ALL) == 1) {
        return 0;
    }
    if (header->second_field != 0) {
        return video->last_skipped;
    }
    coding_type = header->coding_type;
    // @hack spelling: skip takes the first four tests, and lateness is checked
    // only if skip is clear. one expression could combine all five
    skip = sfd_video_before_skip_time(sfd) != 0 ||
           sfd_video_type_disabled(sfd, coding_type) != 0 ||
           sfd_video_check_empty(sfd, coding_type, chunk) != 0 ||
           sfd_video_lacks_reference(sfd, coding_type) != 0;
    if (!skip) {
        skip = sfd_video_check_late(sfd, coding_type) != 0;
    }
    sfd_video_update_reference_state(sfd, header, skip);
    return skip;
}

#define SFD_ERR_MPV_DECODE ((int)0xff000f06)

// decode the picture read, whose slices are in sj, and have it wait to be
// handed out, or for its second field. with no picture free to decode into, it
// does nothing, and the next run tries again. it returns 0, or reports and
// returns an error
static int sfd_video_decode(SfdHandle *sfd, SJ_OBJ *sj)
{
    SfdPicture *picture;
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    MpvPicture *header = &video->header;
    MpvDecodeRequest request;
    int faults, recoveries;
    int before, result, used;
    __int64 start;
    SJCK *user_data;
    if (sfd_video_prepare_decode(&request, sfd, header, &picture) != 0) {
        return 0;
    }
    sfd_video_reference_faults(sfd, video, &faults, &recoveries);
    user_data = picture->user_data;
    memcpy(user_data->data, video->user_data.next, video->user_data.next_size);
    user_data->len = video->user_data.next_size;
    sfd_time_set_first(sfd);
    start = sfd_get_time();
    before = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT);
    result = MPV_DecodeFrm(decoder, sj, &request);
    used = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT) - before;
    sfd_timer_record(&sfd->timers.decode[header->coding_type],
                     sfd_get_time() - start);
    sfd->error.fault_count += request.faults;
    sfd->error.recover_count += request.recoveries;
    switch (result) {
    case MPV_END_OF_INPUT:
        if (used > 0) {
            result = 0;
        } else {
            result = SFLIB_SetErr(sfd, MPV_END_OF_INPUT);
        }
        break;
    case MPV_MISSED_DELIMITER:
        if (used > 0) {
            result = 0;
        } else {
            result = SFLIB_SetErr(sfd, MPV_MISSED_DELIMITER);
        }
        break;
    case 0:
        // @hack redundant: the 0 that result holds stored again
        result = 0;
        break;
    default:
        result = SFLIB_SetErr(sfd, SFD_ERR_MPV_DECODE);
        break;
    }
    sfd_stream_count_read(sfd, sfd->tracks[SFD_TRACK_VIDEO].input, used);
    sfd->counts.video_read += used;
    if (result != 0) {
        SFMPVF_FreeFrm(picture);
        return result;
    }
    if (used > 0) {
        SFMPVF_SetGopStat(sfd, 0);
        sfd_picture_set_time(sfd, picture);
        picture->movie = video->movies_ended;
        picture->faults = video->out_of_order + request.faults + faults;
        picture->recoveries = request.recoveries + recoveries;
        // a first field's picture waits in first_field for its second field
        if (header->pstruct == SFD_FRAME_PICTURE || video->first_field != 0) {
            video->first_field = 0;
        } else {
            video->first_field = picture;
        }
        video->last_skipped = 0;
        video->header_pending = 0;
        if (video->first_field == 0) {
            if (sfd->prm.buffer_format == SFD_BUFFER_PLANAR &&
                (header->coding_type == SFD_PICTURE_I ||
                 header->coding_type == SFD_PICTURE_P)) {
                sfd_picture_set_decoded_reference(picture);
            } else {
                SFMPVF_StbyFrm(picture);
            }
            MPV_GetDctCnt(decoder, &sfd->counts.dct_counts[0],
                          &sfd->counts.dct_counts[1]);
            video->late_skips = 0;
        }
        SFPLY_AddDecPic(sfd, 1, header->coding_type);
        return 0;
    }
    if (video->first_field == 0) {
        SFMPVF_FreeFrm(picture);
    }
    return 0;
}

#define GROUPS_UNREAD (-1) // for SfdVideoWork.groups

// start the work on the frames SFD_SetMpvPara kept, without a decoder. it
// returns 0, or reports SFD_ERR_NO_FRAME_POOL to the library and returns it
static int sfd_video_work_init(SfdVideoWork *video)
{
    int i;
    if (sfd_video_check_buffers() != 0) {
        return SFLIB_SetErr(0, SFD_ERR_NO_FRAME_POOL);
    }
    video->sizes = sfd_kept_sizes;
    video->frames[0] = sfd_kept_frames[0];
    video->frames[1] = sfd_kept_frames[1];
    memcpy(video->pool, sfd_kept_pool, sizeof(video->pool));
    video->decoder = 0;
    video->picture = 0;
    video->reference_state = SFD_REFERENCES_BOTH;
    video->resume_codes = SEQUENCE_CODES;
    video->past_frame = 0;
    video->future_frame = 1;
    video->decode_ended = 0;
    video->flush = 0;
    video->past = 0;
    video->future = 0;
    video->first_field = 0;
    video->last_skipped = 0;
    video->header_pending = 0;
    video->out_of_order = 0;
    sfd_video_init_pictures(video->pictures, video->pool, SFD_PICTURES);
    video->late_skips = 0;
    video->movies_ended = 0;
    UTY_MemsetDword(&video->header, -1, sizeof(MpvPicture) / sizeof(int));
    video->groups = GROUPS_UNREAD;
    video->group_started = 0;
    video->prefill_bytes = INT_MAX;
    video->stamp.reference = 0;
    video->stamp.frames_before = 0;
    video->stamp.group_frames = 0;
    video->stamp.last.time = SFD_NO_STAMP;
    video->stamp.last.data = 0;
    video->stamp.last.size = -1;
    sfd_user_data_clear(&video->user_data);
    for (i = 0; i < SFD_PICTURES; i++) {
        video->pictures[i].user_data = &video->user_data.blocks[i];
    }
    return 0;
}

int sfd_video_release(SfdHandle *sfd, SfdFrameInfo *frame, int id)
{
    int lock, result;
    SFLIB_LockCs(&lock);
    result = sfd_video_release_frame(sfd, frame, id);
    SFLIB_UnlockCs(&lock);
    return result;
}

// have reading resume at the next sequence header after a seek. where the
// information block keeps one, it can resume at the next group start instead,
// under SFD_COND_SEEK_GROUP. nothing calls it
int sfd_video_seek(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    int done;
    int result = sfd_video_restore_sequence(sfd, video, &done);
    if (result != 0) {
        return result;
    }
    video->reference_state = SFD_REFERENCES_NONE;
    if (done != 0 && SFSET_GetCond(sfd, SFD_COND_SEEK_GROUP) != 0) {
        video->resume_codes = GROUP_CODES;
    } else {
        video->resume_codes = SEQUENCE_CODES;
    }
    return 0;
}

// mark the output prepared once it may be
static void sfd_video_check_prepared(SfdHandle *sfd)
{
    int stream = sfd->tracks[SFD_TRACK_VIDEO].input;
    int output = sfd->tracks[SFD_TRACK_VIDEO].outputs[SFD_OUTPUT];
    if (SFBUF_GetPrepFlg(sfd, output) == 1) {
        return;
    }
    if (SFBUF_GetPrepFlg(sfd, stream) != 1) {
        return;
    }
    if (sfd_video_is_prepared(sfd) == 0) {
        return;
    }
    SFBUF_SetPrepFlg(sfd, output, 1);
    // @hack redundant: valid, which sfd_time_set_first sets with the time
    if (sfd->clock.times[SFD_TIME_FIRST].time != SFD_TIME_NEVER) {
        sfd->clock.times[SFD_TIME_FIRST].valid = 1;
    }
}

#define SFD_ERR_BIT_RATE ((int)0xff000f16)

// take the movie's size and rates from its first sequence header, and lay the
// pictures out for them. later headers do nothing. it returns 0, or reports and
// returns an error
static int sfd_video_take_sequence(SfdHandle *sfd, MpvPicture *header,
                                   MpvHandle *decoder, SJCK *chunk)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdMovieInfo *movie = &sfd->movie;
    int buffer_size, bit_rate, vbv_bytes, vbv_size, vbv_delay;
    if (movie->bit_rate != 0) {
        return 0;
    }
    if (MPV_GetBitRate(decoder, &bit_rate) != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_BIT_RATE);
    }
    mpv_get_vbv(decoder, &vbv_size, &vbv_delay, &vbv_bytes);
    if (SFSET_GetCond(sfd, SFD_COND_VBV_PREFILL) == 0) {
        video->prefill_bytes = 0;
    } else {
        buffer_size = sfd_stream_buffer_size(sfd, SFD_STREAM_VIDEO);
        if (vbv_bytes == MPV_VBV_BYTES_VARIABLE) {
            vbv_bytes = vbv_size;
        }
        video->prefill_bytes =
            vbv_bytes < buffer_size ? vbv_bytes : buffer_size;
    }
    sfd_video_keep_sequence(sfd, bit_rate, chunk);
    movie->width = header->width;
    movie->height = header->height;
    movie->mb_width = header->mb_width;
    movie->mb_height = header->mb_height;
    movie->picture_rate = header->frame_rate;
    movie->bit_rate = bit_rate;
    movie->vbv_size = vbv_size;
    return sfd_video_layout(movie, sfd);
}

#define SFD_ERR_MPV_CREATE ((int)0xff000f0a)
#define SFD_ERR_MPV_ERR_FUNC ((int)0xff000f0b)

int sfd_video_create(SfdHandle *sfd)
{
    SfdVideoWork *video;
    MpvHandle *decoder;
    int result;
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 0) {
        return 0;
    }
    video = &sfd->video;
    sfd->tracks[SFD_TRACK_VIDEO].work = video;
    result = sfd_video_work_init(video);
    if (result != 0) {
        return result;
    }
    decoder = MPV_Create();
    if (decoder == 0) {
        return SFLIB_SetErr(0, SFD_ERR_MPV_CREATE);
    }
    if (MPV_SetErrFunc(decoder, sfd_video_decoder_error, sfd) != 0) {
        MPV_Destroy(decoder);
        return SFLIB_SetErr(0, SFD_ERR_MPV_ERR_FUNC);
    }
    MPV_SetCond(decoder, MPV_COND_RECOVER,
                SFSET_GetCond(sfd, SFD_COND_MPV_RECOVER));
    MPV_SetCond(decoder, MPV_COND_DECODE,
                SFSET_GetCond(sfd, SFD_COND_MPV_DECODE));
    MPV_SetCond(decoder, MPV_COND_BUFFER_FORMAT, sfd->prm.buffer_format);
    video->decoder = decoder;
    // a rebuilt handle takes back the user data pool it had
    if (sfd_resetting() != 0) {
        sfd_user_data_pool_init(sfd, sfd_kept_user_data_base,
                                sfd_kept_user_data_count,
                                sfd_kept_user_data_size);
    }
    return 0;
}

#define SFD_ERR_PICTURE_HEADER ((int)0xff000f04)
#define SFD_ERR_PICTURE_ATTRIBUTES ((int)0xff000f05)
// sfd_video_read passes a refused sequence as it does a missed start code
#define SEQUENCE_REFUSED MPV_MISSED_DELIMITER

// parse headers from the front of sj up to the picture slices in chunk. if
// decoding can resume at code, record the movie details and picture timing.
// return 0 or report an error.
//
// *status is 0 for a picture header or MPV_MISSED_DELIMITER if none was found
// or the sequence was rejected. the sequence dimensions must match the movie
// and pass the optional SFD_COND_SIZE_CALLBACK check
static int sfd_video_picture_header(SJ_OBJ *sj, SfdHandle *sfd, SJCK *chunk,
                                    int code, int *status)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    MpvHandle *decoder = video->decoder;
    MpvPicture *header = &video->header;
    int before, used, result, sequence;
    __int64 elapsed, last;
    unsigned char *picture_start;
    video->user_data.next_size = 0;
    mpv_set_picture_user_buffer(decoder, video->user_data.next,
                                video->user_data.size);
    before = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT);
    *status = MPV_DecodePicAtr(decoder, sj);
    used = SJRBF_GetFlowCnt(sj, SJ_LIN_FREE, SJRBF_FLOW_PUT) - before;
    switch (*status) {
    case MPV_END_OF_INPUT:
        if (used > 0) {
            result = 0;
        } else {
            result = SFLIB_SetErr(sfd, MPV_END_OF_INPUT);
        }
        break;
    case MPV_MISSED_DELIMITER:
        if (used > 0) {
            result = 0;
        } else {
            result = SFLIB_SetErr(sfd, MPV_MISSED_DELIMITER);
        }
        break;
    case 0:
        result = 0;
        break;
    default:
        result = SFLIB_SetErr(sfd, SFD_ERR_PICTURE_HEADER);
        break;
    }
    sfd_stream_count_read(sfd, sfd->tracks[SFD_TRACK_VIDEO].input, used);
    sfd->counts.video_read += used;
    if (result != 0) {
        return result;
    }
    if (*status == MPV_MISSED_DELIMITER) {
        return 0;
    }
    *status = MPV_GetPicAtr(decoder, header);
    if (*status != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_PICTURE_ATTRIBUTES);
    }
    sequence = code & MPV_DELIM_SEQUENCE;
    if (sequence != 0) {
        SfdSizeCallback refuse;
        void *object;
        if (sfd->movie.width > 0 && (sfd->movie.width != header->width ||
                                     sfd->movie.height != header->height)) {
            *status = SEQUENCE_REFUSED;
            return 0;
        }
        refuse = (SfdSizeCallback)SFSET_GetCond(sfd, SFD_COND_SIZE_CALLBACK);
        // @bug logic: the object is read from the function's own condition, not
        // the one after it, so the function is handed its own address. nothing
        // in this build sets the function
        object = (void *)SFSET_GetCond(sfd, SFD_COND_SIZE_CALLBACK);
        if (refuse != 0 && refuse(object, header->width, header->height) != 0) {
            *status = SEQUENCE_REFUSED;
            return 0;
        }
    }
    if (header->coding_type == SFD_PICTURE_I) {
        video->out_of_order = 0;
    } else if (sfd->prm.buffer_format == SFD_BUFFER_PLANAR &&
               video->future != 0) {
        // in display order, P pictures follow the future reference. if the
        // future picture's temporal reference is in the upper half of the
        // range, allow a smaller value on the next P picture in case of
        // wraparound
        int reference = video->future->header.temporal_reference;
        if (header->coding_type == SFD_PICTURE_P) {
            if (header->temporal_reference < reference &&
                reference < TEMPORAL_REFERENCES / 2) {
                video->out_of_order = 1;
            }
        } else if (header->coding_type == SFD_PICTURE_B) {
            // @bug logic: the B picture test ignores wraparound. a B picture
            // from before the wrap looks out of order once the future picture's
            // temporal reference wraps
            if (header->temporal_reference >= reference) {
                video->out_of_order = 1;
            }
        }
    }
    mpv_get_picture_user_data(decoder, 0, &video->user_data.next_size);
    if (video->groups != header->groups) {
        video->groups = header->groups;
        video->group_started = 1;
    } else {
        video->group_started = 0;
    }
    if (sequence != 0) {
        SfdSequenceCallback func =
            (SfdSequenceCallback)SFSET_GetCond(sfd, SFD_COND_SEQUENCE_CALLBACK);
        void *object = (void *)SFSET_GetCond(sfd, SFD_COND_SEQUENCE_OBJECT);
        if (func != 0) {
            unsigned char *slice =
                MPV_SearchDelim(chunk->data, chunk->len, MPV_DELIM_SLICE);
            if (slice != 0) {
                func(object, chunk->data,
                     slice - chunk->data + MPV_START_CODE_BYTES);
            }
        }
    }
    picture_start = MPV_SearchDelim(chunk->data, chunk->len, MPV_DELIM_PICTURE);
    sfd_video_take_picture_pts(sfd, picture_start, header, video->group_started,
                               &elapsed, &last);
    video->last_pts.time = last;
    if ((code & video->resume_codes) == 0) {
        return 0;
    }
    sfd_video_set_timecode(sfd, header, video->group_started);
    sfd_video_start_timecode(sfd, header, video->group_started, elapsed);
    sfd_time_set_start(sfd);
    sfd_time_set_current(sfd);
    return sfd_video_take_sequence(sfd, header, decoder, chunk);
}

// end the joined movie and pass its end codes. it returns what
// sfd_video_end_movie does
static __inline int sfd_video_join(SfdHandle *sfd, SJ_OBJ *sj)
{
    if (sfd_video_end_movie(sfd) == AUDIO_LENGTH_UNKNOWN) {
        return AUDIO_LENGTH_UNKNOWN;
    }
    sfd_video_skip_end_codes(sfd, sj);
    return 0;
}

// read the unit that sfd_video_find_unit found: its headers, its picture's
// slices or its end code. *more becomes 1 where the next can be read at once.
// it returns 0, or an error
static int sfd_video_read(int code, SfdHandle *sfd, int size, int skip,
                          int *more)
{
    SfdTrack *track = &sfd->tracks[SFD_TRACK_VIDEO];
    SfdVideoWork *video;
    int stream;
    SJCK chunk;
    SJ_OBJ *sj;
    int result, status;
    // @hack spelling: *more is cleared before track->work and track->input are
    // read
    *more = 0;
    video = track->work;
    stream = track->input;
    sfd->counts.video_starved = 0;
    if (video->resume_codes != PICTURE_CODES || video->header_pending == 0) {
        code &= PICTURE_CODES;
    }
    // @hack spelling: exits with no work left share a return of result.
    // sfd_stream_get_sj already set it to 0 on those paths
    result = sfd_stream_get_sj(sfd, stream, &sj);
    if (result != 0) {
        return 0;
    }
    if (sj == 0) {
        return 0;
    }
    if (code & GROUP_CODES) {
        SFMPVF_SetGopStat(sfd, 1);
    }
    if (code == MPV_DELIM_END) {
        sfd_video_mark_end(sfd);
        if (sfd_is_concat_play(sfd) != 0) {
            if (sfd_video_join(sfd, sj) != AUDIO_LENGTH_UNKNOWN) {
                *more = 1;
            }
            goto end;
        }
        if (sfd_skips_sequence_end(sfd) != 0) {
            sfd_video_skip_end_codes(sfd, sj);
            *more = 1;
            goto end;
        }
    }
    if (skip == 0) {
        if (code == MPV_DELIM_END) {
            SFMPVF_TermDec(sfd);
            goto end;
        }
        // only the start code is there
        if (size <= MPV_START_CODE_BYTES) {
            stream = track->input;
            if (SFBUF_GetTermFlg(sfd, stream) == 1) {
                SFMPVF_TermDec(sfd);
            } else {
                sfd->counts.video_starved = 1;
            }
            goto end;
        }
    }
    if (code & HEADER_CODES) {
        sfd_video_get_chunk(sfd, &chunk);
        result = sfd_video_picture_header(sj, sfd, &chunk, code, &status);
        if (result != 0) {
            return result;
        }
        if (status == 0) {
            if (video->resume_codes & code) {
                video->resume_codes = PICTURE_CODES;
            }
            video->header_pending = 1;
        }
        if (code == MPV_DELIM_SEQUENCE && status == MPV_MISSED_DELIMITER) {
            video->resume_codes = SEQUENCE_CODES;
        }
        *more = 1;
    } else if (code & MPV_DELIM_FIRST_SLICE) {
        sfd_video_get_chunk(sfd, &chunk);
        if (sfd_video_check_skip(sfd, &chunk) != 0) {
            result = sfd_video_skip(sfd, sj);
            if (result == 0) {
                *more = 1;
            }
        } else {
            result = sfd_video_decode(sfd, sj);
        }
    } else if (code != MPV_DELIM_END &&
               sfd_video_skip_to_code(sfd, PICTURE_CODES) > 0) {
        *more = 1;
    }
end:
    return result;
}

static int sfd_video_read_all(SfdHandle *sfd)
{
    int size, code, skip, more;
    int result = 0;
    do {
        if (sfd->finish_requested != 0) {
            break;
        }
        result = sfd_video_find_unit(sfd, &size, &code, &skip);
        if (result != 0) {
            break;
        }
        result = sfd_video_read(code, sfd, size, skip, &more);
        if (result != 0) {
            break;
        }
    } while (more != 0);
    sfd_video_count_written(sfd);
    return result;
}

static int sfd_video_server(SfdHandle *sfd)
{
    int color, offset, result;
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 0) {
        return 0;
    }
    if (SFBUF_GetTermFlg(
            sfd, sfd->tracks[SFD_TRACK_VIDEO].outputs[SFD_OUTPUT]) == 1) {
        return 0;
    }
    if (SFSET_GetCond(sfd, SFD_COND_Y16) != 0) {
        color = SFHDS_GetColType(sfd);
        if (color != SFD_NO_COLOR_TYPE) {
            if (color == 0) {
                offset = 1;
            } else {
                offset = 0;
            }
            SFD_SetMpvCond(sfd, MPV_COND_LUMA_OFFSET, offset);
        }
    }
    if (sfd->stat == SFD_STAT_PREPARING) {
        sfd_video_decode_given_sequence(sfd);
    }
    result = sfd_video_read_all(sfd);
    sfd_video_check_prepared(sfd);
    sfd_video_check_end(sfd);
    return result;
}

int sfd_video_exec(SfdHandle *sfd)
{
    return sfd_video_server(sfd);
}
