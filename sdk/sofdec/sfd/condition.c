// handle settings, playback state, standby, pause and speed control

#include "sofdec/sfd/audio.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/track.h"

// return 0 where value would turn on a track that sfd lacks, else 1
static __inline int sfd_cond_is_allowed(SfdHandle *sfd, int id, int value)
{
    if (id == SFD_COND_AUDIO && value == 1) {
        if (SFTRN_IsSetup(sfd, SFD_TRACK_AUDIO) == 0) {
            return 0;
        }
    }
    if (id == SFD_COND_VIDEO && value == 1) {
        if (SFTRN_IsSetup(sfd, SFD_TRACK_VIDEO) == 0) {
            return 0;
        }
    }
    return 1;
}

static __inline int sfd_pause_notify(SfdHandle *sfd, int kind)
{
    if (sfd->wanted_stat == SFD_STAT_STANDBY ||
        sfd->wanted_stat == SFD_STAT_PLAYING) {
        SFTIM_Pause(sfd, kind);
        return SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO_OUT, SFD_TRACK_PAUSE,
                                 (void *)kind, 0);
    }
    return 0;
}

#define SFD_ERR_GET_HN_STAT ((int)0xff000111)

int SFD_GetHnStat(SfdHandle *sfd)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        SFLIB_SetErr(0, SFD_ERR_GET_HN_STAT);
    }
    // @bug memory: a refused handle is read all the same, even a null one
    return sfd->stat;
}

int SFSET_GetCond(SfdHandle *sfd, int id)
{
    return sfd->conds[id];
}

void SFSET_SetCond(SfdHandle *sfd, int id, int value)
{
    if (sfd_cond_is_allowed(sfd, id, value)) {
        sfd->conds[id] = value;
    }
}

static void sfd_cond_assign_default(SfdHandle *sfd, int id, int value)
{
    if (sfd_cond_is_allowed(sfd, id, value)) {
        sfd->conds_default[id] = value;
    }
}

#define SFD_ERR_GET_COND ((int)0xff000113)

int SFD_GetCond(SfdHandle *sfd, int id, int *value)
{
    if (sfd == 0) {
        *value = SFLIB_libwork.conds[id];
        return 0;
    }
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_GET_COND);
    }
    *value = sfd->conds[id];
    return 0;
}

#define SFD_ERR_GET_TR_HN ((int)0xff000117)

int SFD_GetTrHn(SfdHandle *sfd, int track, void **handle)
{
    void **work;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_GET_TR_HN);
    }
    work = sfd->tracks[track].work;
    if (work == 0) {
        *handle = 0;
        return 0;
    }
    *handle = *work;
    return 0;
}

static void sfd_cond_assign_all(int id, int value)
{
    int i;
    for (i = 0; i < SFD_HANDLES; i++) {
        SfdHandle *sfd = SFLIB_libwork.handles[i];
        if (SFLIB_CheckHn(sfd) == 0 && sfd_cond_is_allowed(sfd, id, value)) {
            sfd->conds[id] = value;
        }
    }
}

#define SFD_ERR_SET_COND ((int)0xff000112)

int SFD_SetCond(SfdHandle *sfd, int id, int value)
{
    if (sfd == 0) {
        sfd_cond_assign_all(id, value);
        SFLIB_libwork.conds[id] = value;
        return 0;
    }
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_COND);
    }
    SFSET_SetCond(sfd, id, value);
    sfd_cond_assign_default(sfd, id, value);
    return 0;
}

int sfd_standby(SfdHandle *sfd)
{
    sfd->wanted_stat = SFD_STAT_STANDBY;
    return 0;
}

#define SFD_ERR_SET_SPEED ((int)0xff000144)

int SFD_SetSpeed(SfdHandle *sfd, int speed)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_SPEED);
    }
    SFTIM_SetSpeed(sfd, speed);
    sfd_audio_out_set_speed(sfd, speed);
    return 0;
}

#define SFD_ERR_SET_AUDIO_CH ((int)0xff000145)

int SFD_SetAudioCh(SfdHandle *sfd, int ch)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_AUDIO_CH);
    }
    SFD_SetCond(sfd, SFD_COND_AUDIO_CHANNEL, ch);
    return 0;
}

#define SFD_ERR_STANDBY ((int)0xff000143)

int SFD_Standby(SfdHandle *sfd)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_STANDBY);
    }
    sfd->wanted_stat = SFD_STAT_STANDBY;
    return 0;
}

int sfd_pause_count(SfdHandle *sfd, int kind)
{
    int result = 0;
    switch (kind) {
    case SFD_PAUSE_OFF:
        if (--sfd->pauses == 0) {
            result = sfd_pause_notify(sfd, SFD_PAUSE_OFF);
        }
        break;
    case SFD_PAUSE_ON:
        if (sfd->pauses++ == 0) {
            result = sfd_pause_notify(sfd, SFD_PAUSE_ON);
        }
        break;
    case SFD_PAUSE_STEP:
        if (sfd->stat == SFD_STAT_PLAYING) {
            result = sfd_pause_notify(sfd, SFD_PAUSE_STEP);
        }
        break;
    }
    return result;
}

#define SFD_ERR_PAUSE ((int)0xff000142)

int SFD_Pause(SfdHandle *sfd, int on)
{
    int kind;
    int result;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_PAUSE);
    }
    if (on == 0) {
        if (sfd->paused == 0) {
            return 0;
        }
        kind = SFD_PAUSE_OFF;
    } else {
        kind = sfd->paused != 0 ? SFD_PAUSE_STEP : SFD_PAUSE_ON;
    }
    sfd->paused = on;
    result = sfd_pause_count(sfd, kind);
    sfd->exec = 1;
    return result;
}
