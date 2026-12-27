// movie byte rate calculation from the information block

#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/header.h"
#include "sofdec/sfd/info.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"
#include "sofdec/uty.h"

void sfd_info_slot_init(SfdInfoSlot *slot)
{
    slot->info = 0;
    slot->unk_4 = 0;
    slot->time = SFD_INFO_NO_TIME;
    slot->unit = SFD_NO_UNIT;
}

#define SFD_ERR_SET_INFO ((int)0xff000151)

int sfd_set_info(SfdHandle *sfd, SfdInfo *info)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_INFO);
    }
    sfd->info.info = info;
    return 0;
}

void sfd_info_set_tracks(SfdHandle *sfd, int video, int audio)
{
    SfdInfo *info = sfd->info.info;
    if (info == 0) {
        return;
    }
    if (info->video_on < 0) {
        info->video_on = video;
    }
    if (info->audio_on < 0) {
        info->audio_on = audio;
    }
}

#define SFD_ERR_INFO_SET_SIZE_OFFSET ((int)0xff00015c)

int sfd_info_set_size_offset(SfdHandle *sfd, int offset)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_INFO_SET_SIZE_OFFSET);
    }
    if (sfd->info.info != 0) {
        sfd->info.info->size_offset = offset;
    }
    return 0;
}

// prefer the supplied byte rate, then supplied size divided by supplied
// duration, then the track rate. as a last resort divide size by duration using
// measured values for any missing inputs
static void sfd_info_update_byte_rate(SfdHandle *sfd)
{
    SfdInfo *info = sfd->info.info;
    int size;
    int duration;
    int unit;
    if (info->given_byte_rate > 0) {
        info->byte_rate = info->given_byte_rate;
        return;
    }
    size = info->given_size;
    duration = info->given_duration;
    unit = info->given_unit;
    if (size > 0 && duration > 0) {
        info->byte_rate = UTY_MulAbDivC(size, unit, duration);
        return;
    }
    if (info->part.byte_rate > 0) {
        info->byte_rate = info->part.byte_rate;
        return;
    }
    if (size <= 0) {
        size = info->measured_size;
    }
    if (duration <= 0) {
        duration = info->measured_duration;
        unit = info->measured_unit;
    }
    if (size > 0 && duration > 0) {
        info->byte_rate = UTY_MulAbDivC(size, unit, duration);
    } else {
        info->byte_rate = info->part.byte_rate;
    }
}

// first tool version with the full byte rate in pack headers. multiply older
// rates by 2048 / 2018
#define WHOLE_RATE_VERSION SFH_VERSION(1, 8)

void sfd_info_take_stream_byte_rate(SfdHandle *sfd)
{
    SfdInfo *info = sfd->info.info;
    int audio_plays;
    int video_plays;
    int byte_rate;
    int fixed;
    if (info->part.set != 0) {
        return;
    }
    if (SFTRN_IsSetup(sfd, SFD_TRACK_AUDIO) &&
        SFSET_GetCond(sfd, SFD_COND_AUDIO) == 1) {
        audio_plays = 1;
        if (info->audio.part.set == 0) {
            return;
        }
    } else {
        audio_plays = 0;
    }
    if (SFTRN_IsSetup(sfd, SFD_TRACK_VIDEO) &&
        SFSET_GetCond(sfd, SFD_COND_VIDEO) == 1) {
        video_plays = 1;
        if (info->video.part.set == 0) {
            return;
        }
    } else {
        video_plays = 0;
    }
    if (SFTRN_IsSetup(sfd, SFD_TRACK_SYSTEM)) {
        SfdInfoPart *system = &info->system.part;
        system->set = 1;
        if (info->header.valid != 0) {
            if (info->header.byte_rate > 0) {
                int size = info->given_size;
                int length = info->header.streams.max_video_length;
                if (size > 0 && length > 0) {
                    byte_rate =
                        UTY_MulAbDivC(size, SFD_MILLISECOND_UNIT, length);
                } else {
                    byte_rate = info->header.byte_rate;
                }
            } else if (SFHDS_GetMuxVerNum(sfd) < WHOLE_RATE_VERSION) {
                byte_rate = system->byte_rate * 2048 / 2018;
            } else {
                byte_rate = system->byte_rate;
            }
        } else {
            byte_rate = system->byte_rate;
        }
        fixed = system->fixed;
    } else if (video_plays) {
        byte_rate = info->video.part.byte_rate;
        fixed = info->video.part.fixed;
    } else if (audio_plays) {
        byte_rate = info->audio.part.byte_rate;
        fixed = info->audio.part.fixed;
    } else {
        return;
    }
    info->part.byte_rate = byte_rate;
    info->part.fixed = fixed;
    info->part.set = 1;
    sfd_info_update_byte_rate(sfd);
}

#define SFD_ERR_INFO_SET_SIZE ((int)0xff000159)

int sfd_info_set_size(SfdHandle *sfd, int size)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_INFO_SET_SIZE);
    }
    if (sfd->info.info != 0) {
        sfd->info.info->given_size = size;
        sfd_info_update_byte_rate(sfd);
    }
    return 0;
}

#define SFD_ERR_INFO_SET_DURATION ((int)0xff00015a)

int sfd_info_set_duration(SfdHandle *sfd, int duration, int unit)
{
    SfdInfo *info;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_INFO_SET_DURATION);
    }
    info = sfd->info.info;
    if (info != 0) {
        info->given_duration = duration;
        info->given_unit = unit;
        sfd_info_update_byte_rate(sfd);
    }
    return 0;
}

#define SFD_ERR_INFO_SET_BYTE_RATE ((int)0xff00015b)

int sfd_info_set_byte_rate(SfdHandle *sfd, int byte_rate)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_INFO_SET_BYTE_RATE);
    }
    if (sfd->info.info != 0) {
        sfd->info.info->given_byte_rate = byte_rate;
        sfd_info_update_byte_rate(sfd);
    }
    return 0;
}

static void sfd_info_take_size_and_duration(SfdHandle *sfd)
{
    SfdInfo *info = sfd->info.info;
    int changed;
    int offset;
    int reader;
    int size;
    if (sfd_is_concat_play(sfd) != 0) {
        return;
    }
    changed = 0;
    if (info->measured_size <= 0) {
        if (sfd->info.time == SFD_INFO_NO_TIME) {
            offset = 0;
        } else {
            offset = info->size_offset;
        }
        if (offset >= 0) {
            reader =
                sfd->streams[sfd->tracks[SFD_TRACK_SUPPLY].outputs[SFD_OUTPUT]]
                    .reader;
            size = sfd->tracks[reader].end_at;
            // @hack redundant: a test for SFD_END_UNSEEN, which is below 0
            if (size >= 0 && size != SFD_END_UNSEEN) {
                info->measured_size = size + offset;
                changed = 1;
            }
        }
    }
    if (info->measured_duration <= 0 &&
        sfd->clock.times[SFD_TIME_END].time > 0) {
        info->measured_duration = sfd->clock.times[SFD_TIME_END].time;
        info->measured_unit = sfd->clock.times[SFD_TIME_END].unit;
        changed = 1;
    }
    if (changed) {
        sfd_info_update_byte_rate(sfd);
    }
}

void sfd_info_update(SfdHandle *sfd)
{
    if (sfd->info.info == 0) {
        return;
    }
    sfd_info_take_stream_byte_rate(sfd);
    sfd_info_take_size_and_duration(sfd);
}
