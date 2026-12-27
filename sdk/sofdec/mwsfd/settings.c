// player status, playback time, handles and audio settings

#include <cri_mwsfd.h>
#include <stddef.h>
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/mwstm.h"
#include "sofdec/mwsfd/server.h"
#include "sofdec/mwsfd/sound.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/mwsfd/settings/text.inc"

int mwsfd_set_cond(MwsfdHandle *ply, int id, int value)
{
    return SFD_SetCond(ply != NULL ? ply->sfd : NULL, id, value);
}

void mwsfd_set_read_limits(MwsfdHandle *ply, int buffer_min, int read_max)
{
    MWSTM_SetBufSize(ply->stm, buffer_min, read_max);
    mwsfd_set_flow_limit(ply, buffer_min);
}

int mwsfd_handle_used(MwsfdHandle *ply)
{
    if (ply == NULL) {
        return 0;
    }
    return ply->used;
}

int mwPlyGetStat(MwsfdHandle *ply)
{
    int stat;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_set_error_code(MWSFD_ERR_UNUSED_HANDLE);
        mwsfd_error(STAT_HANDLE_INVALID_TEXT);
        return MWE_PLY_STAT_STOP;
    }
    if (ply->stat != MWE_PLY_STAT_PLAYING) {
        return ply->stat;
    }
    stat = SFD_GetHnStat(ply->sfd);
    if (stat == SFD_STAT_PLAYING || stat == SFD_STAT_FINISHED) {
        return MWE_PLY_STAT_PLAYING;
    }
    return stat < 0 ? MWE_PLY_STAT_ERROR : MWE_PLY_STAT_PREP;
}

void mwPlyGetTime(MwsfdHandle *ply, int *time, int *unit)
{
    SfdHandle *sfd;
    *time = 0;
    *unit = 1;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(TIME_HANDLE_INVALID_TEXT);
        return;
    }
    sfd = ply->sfd;
    if (sfd == NULL) {
        return;
    }
    if (SFD_GetTime(sfd, time, unit) != 0) {
        mwsfd_set_error_code(MWSFD_ERR_TIME);
        mwsfd_error(TIME_FAILED_TEXT);
    }
    if (*time < 0) {
        *time = 0;
        *unit = 1;
    }
}

void mwPlySetOutVol(MwsfdHandle *ply, int volume)
{
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(VOLUME_HANDLE_INVALID_TEXT);
        return;
    }
    mwsfd_set_out_vol(ply, volume);
    mwsfd_sound_set_volume(&ply->sounds[0], volume);
    mwsfd_sound_set_volume(&ply->sounds[1], volume);
}

void mwPlySetAudioSw(MwsfdHandle *ply, int on)
{
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(AUDIO_SWITCH_HANDLE_INVALID_TEXT);
        return;
    }
    SFD_SetCond(ply->sfd, SFD_COND_AUDIO, on);
}

void *mwPlyGetSfdHn(MwsfdHandle *ply)
{
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(GET_SFD_HANDLE_INVALID_TEXT);
        return NULL;
    }
    return ply->sfd;
}

void *mwPlyGetAdxtHn(MwsfdHandle *ply)
{
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(GET_ADXT_HANDLE_INVALID_TEXT);
        return NULL;
    }
    return ply->adxt;
}

void mwPlySetAudioCh(MwsfdHandle *ply, int channel)
{
    SfdHandle *sfd;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(CHANNEL_HANDLE_INVALID_TEXT);
        return;
    }
    sfd = ply->sfd;
    if (SFD_SetAudioCh(sfd, channel) != 0) {
        mwsfd_error(CHANNEL_INVALID_TEXT);
    }
}
