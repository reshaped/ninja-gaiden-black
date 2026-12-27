// movie playback controls and subtitle timing

#include <cri_lsc.h>
#include <cri_mwsfd.h>
#include <limits.h>
#include <sj.h>
#include <stdio.h>
#include <string.h>
#include "adx/adxstm.h"
#include "sofdec/mwsfd/create.h"
#include "sofdec/mwsfd/frame.h"
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/mwstm.h"
#include "sofdec/mwsfd/server.h"
#include "sofdec/mwsfd/sfx.h"
#include "sofdec/mwsfd/sound.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/uty.h"
#include "sofdec/mwsfd/player/text.inc"

// the header of a tagged block, as SJ_SearchTag reads one
#define BLOCK_HEADER_SIZE 16
// the share of its ring that a stream keeps full by default
#define BUFFER_MIN_SHARE 0.8

// the subtitle starts at intime and lasts durtime ticks, with tunit ticks per
// second
typedef struct MwsfdSubtitleBlock {
    int is_new; // 0 for a repeat of the last subtitle returned
    unsigned char *data; // or null for one without a CONTENT_TAG_TEXT block
    int size;
    int tunit;
    int intime;
    int durtime;
} MwsfdSubtitleBlock;

// it returns 0, or reports and returns MWSFD_ERR_STANDBY
int mwPlySfdStandby(MwsfdHandle *ply);

// return 1 once time / unit reaches at / tunit. a negative time counts as 0
static int mwsfd_time_reached(int at, int tunit, int time, int unit)
{
    if (at < 0) {
        at = 0;
    }
    if (time < 0) {
        time = 0;
    }
    return UTY_CmpTime(at, tunit, time, unit);
}

// return value itself, put together again from its bytes
static __inline int mwsfd_reassemble_word(int value)
{
    unsigned int i, word = 0;
    for (i = 0; i < sizeof(value); i++) {
        word |= (unsigned int)value & (0xffU << (CHAR_BIT * i));
    }
    return (int)word;
}

int mwPlySfdStart(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    if (SFD_Start(sfd) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_START);
        mwsfd_error(START_FAILED_TEXT);
        return MWSFD_ERR_START;
    }
    return 0;
}

void mwsfd_stop_playback(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    if (sfd == NULL) {
        return;
    }
    mwsfsvr_wait_idle(ply);
    ply->stat = MWE_PLY_STAT_STOP;
    ply->sfd = NULL;
    if (SFD_Stop(sfd) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_STOP);
        mwsfd_error(STOP_FAILED_TEXT);
    }
    ply->sfd = sfd;
    mwsfd_sound_stop(&ply->sounds[0]);
    mwsfd_sound_stop(&ply->sounds[1]);
    ply->subtitle.last = NULL;
    if (ply->stm != NULL) {
        MWSTM_ReqStop(ply->stm);
    }
    if (ply->lsc != NULL) {
        LSC_Stop(ply->lsc);
    }
}

#ifndef NGB_ARM64
void mwPlyPause(MwsfdHandle *ply, int on)
{
    MwsfdHandle *player = ply;
    SfdHandle *sfd;
    int audio;
    if (mwsfd_handle_used(player) != 1) {
        mwsfd_error(PAUSE_HANDLE_INVALID_TEXT);
        return;
    }
    sfd = player->sfd;
    if (player->paused == 0 && on == 0) {
        return;
    }
    if (mwsfd_pause_waits() == 1 && player->cprm.ftype == MWSFD_FTYPE_SFD &&
        (SFD_GetCond(sfd, SFD_COND_AUDIO, &audio) != 0 || audio == 1)) {
        mwsfsvr_wait_idle(player);
    }
    if (SFD_Pause(sfd, on) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_PAUSE);
        mwsfd_error(PAUSE_FAILED_TEXT, on == 1 ? ON_TEXT : OFF_TEXT);
    }
    mwsfd_sound_pause(&player->sounds[0], on);
    mwsfd_sound_pause(&player->sounds[1], on);
    player->paused = on;
}
#endif

void mwsfd_set_default_read_limits(MwsfdHandle *ply)
{
    mwsfd_set_read_limits(ply, (int)(ply->sj_size * BUFFER_MIN_SHARE),
                          ply->sj_size);
}

void mwsfd_end_supply_at_eof(MwsfdHandle *ply)
{
    // @hack spelling: sfd copies ply->sfd before the stream test.
    // SFD_TermSupply could receive the field itself
    SfdHandle *sfd = ply->sfd;
    if (ply->stm != NULL && MWSTM_GetStat(ply->stm) == ADXSTM_STAT_READEND) {
        SFD_TermSupply(sfd);
    }
}

void mwsfd_set_file_name(MwsfdHandle *ply, const char *name)
{
    // @bug memory: a name of exactly file_name_size characters passes, and
    // strcpy writes its terminator past the buffer
    if ((int)strlen(name) > ply->file_name_size) {
        mwsfd_error(NAME_TOO_LONG_TEXT);
        // @bug memory: a longer name is cut without a terminator, and the
        // stream reads it on past the buffer when it opens the file
        strncpy(ply->file_name, name, ply->file_name_size);
        return;
    }
    strcpy(ply->file_name, name);
}

// rebuild ply's SFD handle and have it stand by, in MWE_PLY_STAT_PREP, where
// the server starts it. a failed rebuild is reported, and leaves ply stopped
static void mw_sfd_start_ex(MwsfdHandle *ply)
{
    // @hack redundant: a mwsfd_get_library call whose result nothing reads
    mwsfd_get_library();
    if (ply->sfd != NULL) {
        if (MWSFCRE_ResetSfdHn(ply) != 0) {
            mwsfd_error(RESET_FAILED_TEXT);
            return;
        }
        mwsfd_sound_relink(ply, 0);
        mwsfd_sound_relink(ply, 1);
        mwsfsfx_reset_addinf_sj(ply);
        if (mwsfsfx_attach_addinf_sj(ply) != 0) {
            mwsfd_error(ADDINF_FAILED_TEXT);
            return;
        }
        mwsfsfx_reset_addinf(ply);
        mwsffrm_reset_headers(ply);
    }
    ply->frames_got = 0;
    ply->frames_released = 0;
    mwPlySfdStandby(ply);
    mwPlyPause(ply, ply->paused);
    mwsfd_sound_pause(&ply->sounds[0], 1);
    mwsfd_sound_pause(&ply->sounds[1], 1);
    mwsfd_sound_start(&ply->sounds[0]);
    mwsfd_sound_start(&ply->sounds[1]);
    ply->frames_skipped = 0;
    ply->link_ended = 0;
    ply->frame_api = 0;
    ply->stat = MWE_PLY_STAT_PREP;
}

#ifndef NGB_ARM64
void mwSfdStop(MwsfdHandle *ply)
{
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(STOP_HANDLE_INVALID_TEXT);
        return;
    }
    mwsfd_stop_playback(ply);
    mwPlyLinkStm(ply, 0);
    ply->unk_74 = 0;
    LSC_Stop(ply->lsc);
}
#endif

void mwsfd_start_fname(MwsfdHandle *ply, const char *name, const char *a, int b)
{
    mwsfsvr_set_busy(1);
    ply->supply_sj = ply->sj;
    mwsfd_stop_playback(ply);
    mw_sfd_start_ex(ply);
    mwsfsvr_set_busy(0);
    mwsfd_set_file_name(ply, name);
    ply->file_directory = NULL;
    ply->file_offset = 0;
    ply->file_sectors = ADXSTM_SCT_ALL;
    ply->stream_pending = 1;
    // @hack redundant: both calls, as mwsfd_start_fname_hook does nothing
    mwsfd_start_fname_hook(ply, a, b);
    mwsfd_start_fname_hook(ply, a, b);
}

#ifndef NGB_ARM64
void mwPlyStartFname(MwsfdHandle *ply, const char *name)
{
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(START_HANDLE_INVALID_TEXT);
        return;
    }
    if (name == NULL) {
        mwsfd_error(START_NAME_NULL_TEXT);
        return;
    }
    mwsfd_start_fname(ply, name, NULL, -1);
}
#endif

void mwsfd_set_subtitle_channel(MwsfdHandle *ply, int channel)
{
    ply->subtitle.channel = channel;
}

// subtitles use nested tagged blocks and decimal numbers. searches end at
// USER_INFO_END_TAG_TEXT
//
//   USER_INFO_TAG_TEXT            subtitles are of type SUBTITLE_TYPE_TEXT
//     TYPE_TAG_TEXT               the type's name
//     CHANNEL_TAG_TEXT            once for each channel
//       CHANNEL_NUMBER_TAG_TEXT
//       TUNIT_TAG_TEXT            ticks per second for this channel
//       TIMED_TAG_TEXT            once for each subtitle, by intime
//         INTIME_TAG_TEXT
//         DURTIME_TAG_TEXT
//         CONTENT_TAG_TEXT
//
// each search sets *out to the matching block. a failed search sets data to
// null and len to 0

// find the first block tagged tag before one tagged end_tag
static void mwsfd_find_tag(SJCK *in, const char *tag, const char *end_tag,
                           SJCK *out)
{
    SJCK chunk, found;
    if (in->data == NULL) {
        out->data = NULL;
        out->len = 0;
        return;
    }
    chunk.data = in->data;
    chunk.len = in->len;
    SJ_SearchTag(&chunk, tag, end_tag, &found);
    out->data = found.data;
    out->len = found.len;
}

// store the decimal value of the matching block in *out, or -1 if absent
static void mwsfd_read_tag_number(SJCK *in, const char *tag,
                                  const char *end_tag, int *out)
{
    SJCK found;
    long value;
    mwsfd_find_tag(in, tag, end_tag, &found);
    if (found.data != NULL) {
        // @bug uninitialized: value stays unset if the block holds no number
        sscanf((const char *)found.data, NUMBER_FORMAT_TEXT, &value);
    } else {
        value = -1;
    }
    *out = value;
}

// find the USER_INFO_TAG_TEXT block of a type
void mwsfd_find_type(SJCK *info, const char *type, SJCK *out)
{
    SJCK rest = *info;
    SJCK found, block, value;
    out->data = NULL;
    out->len = 0;
    while (rest.len >= BLOCK_HEADER_SIZE) {
        mwsfd_find_tag(&rest, USER_INFO_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                       &found);
        if (found.data == NULL) {
            return;
        }
        block.data = found.data;
        block.len = found.len;
        mwsfd_find_tag(&block, TYPE_TAG_TEXT, USER_INFO_END_TAG_TEXT, &value);
        // @bug logic: if a USER_INFO_TAG_TEXT block lacks TYPE_TAG_TEXT, the
        // search never advances past that block
        if (value.data != NULL) {
            if (strcmp((const char *)value.data, type) == 0) {
                *out = block;
                return;
            }
            rest.data = block.data + block.len;
            rest.len = info->data + info->len - block.data - block.len;
        }
    }
}

void mwsfd_find_channel(SJCK *info, int channel, SJCK *out)
{
    SJCK rest = *info;
    SJCK found, block;
    int number;
    out->data = NULL;
    out->len = 0;
    while (rest.len >= BLOCK_HEADER_SIZE) {
        mwsfd_find_tag(&rest, CHANNEL_TAG_TEXT, USER_INFO_END_TAG_TEXT, &found);
        if (found.data == NULL) {
            return;
        }
        block.data = found.data;
        block.len = found.len;
        mwsfd_read_tag_number(&block, CHANNEL_NUMBER_TAG_TEXT,
                              USER_INFO_END_TAG_TEXT, &number);
        if (number == channel) {
            *out = block;
            return;
        }
        rest.data = block.data + block.len;
        rest.len = info->data + info->len - block.data - block.len;
    }
}

// add offset to each subtitle's start time. at time / unit seconds, select the
// latest TIMED_TAG_TEXT block that has started. if its durtime has elapsed, no
// block is due
void mwsfd_find_due_block(SJCK *channel, int time, int unit, int offset,
                          SJCK *out)
{
    SJCK block, next, rest;
    int tunit, intime, next_intime, durtime;
    rest.data = channel->data;
    rest.len = channel->len;
    out->data = NULL;
    out->len = 0;
    mwsfd_read_tag_number(channel, TUNIT_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                          &tunit);
    mwsfd_find_tag(&rest, TIMED_TAG_TEXT, USER_INFO_END_TAG_TEXT, &next);
    if (next.data == NULL) {
        return;
    }
    block = next;
    mwsfd_read_tag_number(&block, INTIME_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                          &intime);
    rest.data = block.data + block.len;
    rest.len = channel->data + channel->len - block.data - block.len;
    if (mwsfd_time_reached(intime + offset, tunit, time, unit) != 1) {
        return;
    }
    while (rest.len >= BLOCK_HEADER_SIZE) {
        {
            SJCK in, found;
            if (rest.data == NULL) {
                break;
            }
            in = rest;
            SJ_SearchTag(&in, TIMED_TAG_TEXT, USER_INFO_END_TAG_TEXT, &found);
            next = found;
        }
        if (next.data == NULL) {
            break;
        }
        mwsfd_read_tag_number(&next, INTIME_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                              &next_intime);
        rest.data = next.data + next.len;
        rest.len = channel->data + channel->len - next.data - next.len;
        if (mwsfd_time_reached(next_intime + offset, tunit, time, unit) != 1) {
            break;
        }
        block = next;
        block.len = mwsfd_reassemble_word(block.len);
        intime = next_intime;
    }
    mwsfd_read_tag_number(&block, DURTIME_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                          &durtime);
    if (mwsfd_time_reached(durtime + intime + offset, tunit, time, unit) != 1) {
        *out = block;
    }
}

// fill *out for the subtitle due on the selected channel, save the block's data
// pointer in state->last and return 1. if none is due or ply is not playing,
// clear *out and return 0
int mwsfd_get_due_subtitle(MwsfdHandle *ply, const char *type,
                           MwsfdSubtitleState *state, int time, int unit,
                           MwsfdSubtitleBlock *out)
{
    SJCK info, found, channel, block, content;
    memset(out, 0, sizeof(*out));
    // @hack redundant: data, size and the times cleared again after the
    // memset, which clears all of *out
    out->data = NULL;
    out->size = 0;
    out->tunit = 0;
    out->intime = 0;
    out->durtime = 0;
    if (mwPlyGetStat(ply) != MWE_PLY_STAT_PLAYING) {
        return 0;
    }
    if (ply->additional_info.data == NULL) {
        return 0;
    }
    info = ply->additional_info;
    mwsfd_find_type(&info, type, &found);
    if (found.data == NULL) {
        return 0;
    }
    mwsfd_find_channel(&found, state->channel, &channel);
    mwsfd_find_due_block(&channel, time, unit, state->time_offset, &block);
    if (block.data == NULL) {
        return 0;
    }
    mwsfd_read_tag_number(&channel, TUNIT_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                          &out->tunit);
    mwsfd_read_tag_number(&block, INTIME_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                          &out->intime);
    mwsfd_read_tag_number(&block, DURTIME_TAG_TEXT, USER_INFO_END_TAG_TEXT,
                          &out->durtime);
    mwsfd_find_tag(&block, CONTENT_TAG_TEXT, USER_INFO_END_TAG_TEXT, &content);
    out->data = content.data;
    out->size = content.len;
    // @hack redundant: state->last != NULL, as block.data isn't null here
    if (state->last != NULL && state->last == block.data) {
        out->is_new = 0;
        return 1;
    }
    out->is_new = 1;
    state->last = block.data;
    return 1;
}

int mwsfd_get_subtitle(MwsfdHandle *ply, void *buffer, int size,
                       MwsfdSubtitle *subtitle)
{
    int time, unit;
    MwsfdSubtitleBlock block;
    int copied;
    int found;
    mwPlyGetTime(ply, &time, &unit);
    found = mwsfd_get_due_subtitle(ply, SUBTITLE_TYPE_TEXT, &ply->subtitle,
                                   time, unit, &block);
    if (block.data != NULL) {
        copied = size < block.size ? size : block.size;
        memcpy(buffer, block.data, copied);
        subtitle->is_new = block.is_new;
        subtitle->size = block.size;
        subtitle->tunit = block.tunit;
        subtitle->intime = block.intime;
        subtitle->durtime = block.durtime;
    } else {
        subtitle->is_new = 0;
        subtitle->size = 0;
        subtitle->tunit = 0;
        subtitle->intime = 0;
        subtitle->durtime = 0;
    }
    return found;
}

int mwPlySfdStandby(MwsfdHandle *ply)
{
    SfdHandle *sfd = ply->sfd;
    if (SFD_Standby(sfd) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_STANDBY);
        mwsfd_error(STANDBY_FAILED_TEXT);
        return MWSFD_ERR_STANDBY;
    }
    return 0;
}
