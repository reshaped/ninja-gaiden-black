// private stream joints, playback controls for the audio track and decoded
// frames for the game

#include "sofdec/sfd/audio.h"
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"

int sfd_private_no_buffer(SfdHandle *sfd);
int sfd_private_exec(SfdHandle *sfd);
int sfd_private_create(SfdHandle *sfd);
int sfd_audio_out_standby(SfdHandle *sfd);
int sfd_audio_out_start(SfdHandle *sfd);
int sfd_audio_out_stop(SfdHandle *sfd);
int sfd_audio_out_pause(SfdHandle *sfd, int kind);
int sfd_audio_out_no_buffer(SfdHandle *sfd);
int sfd_audio_out_create(SfdHandle *sfd);
int sfd_audio_out_exec(SfdHandle *sfd);
int sfd_video_out_no_write(SfdHandle *sfd, void *first);
int sfd_video_out_get_read(SfdHandle *sfd, SfdFrameInfo **frame, int *id);
int sfd_video_out_add_read(SfdHandle *sfd, SfdFrameInfo *frame, int id);
int sfd_video_out_exec(SfdHandle *sfd);

static int sfd_output_nothing(SfdHandle *sfd)
{
    return 0;
}

const SfdTrackFunc sfd_private_track[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_output_nothing,    (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_private_exec,      (SfdTrackFunc)sfd_private_create,
    (SfdTrackFunc)sfd_output_nothing,    (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_output_nothing,    (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_output_nothing,    (SfdTrackFunc)sfd_private_no_buffer,
    (SfdTrackFunc)sfd_private_no_buffer, (SfdTrackFunc)sfd_private_no_buffer,
    (SfdTrackFunc)sfd_private_no_buffer, (SfdTrackFunc)sfd_output_nothing,
};

const SfdTrackFunc SFD_tr_ao_auto_p[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_audio_out_exec,
    (SfdTrackFunc)sfd_audio_out_create,
    (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_audio_out_standby,
    (SfdTrackFunc)sfd_audio_out_start,
    (SfdTrackFunc)sfd_audio_out_stop,
    (SfdTrackFunc)sfd_audio_out_pause,
    (SfdTrackFunc)sfd_audio_out_no_buffer,
    (SfdTrackFunc)sfd_audio_out_no_buffer,
    (SfdTrackFunc)sfd_audio_out_no_buffer,
    (SfdTrackFunc)sfd_audio_out_no_buffer,
    (SfdTrackFunc)sfd_output_nothing,
};

const SfdTrackFunc SFD_tr_vo_manu[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_output_nothing,     (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_video_out_exec,     (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_output_nothing,     (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_output_nothing,     (SfdTrackFunc)sfd_output_nothing,
    (SfdTrackFunc)sfd_output_nothing,     (SfdTrackFunc)sfd_video_out_no_write,
    (SfdTrackFunc)sfd_video_out_no_write, (SfdTrackFunc)sfd_video_out_get_read,
    (SfdTrackFunc)sfd_video_out_add_read, (SfdTrackFunc)sfd_output_nothing,
};

#define SFD_ERR_PRIVATE_NO_BUFFER ((int)0xff000601)

int sfd_private_no_buffer(SfdHandle *sfd)
{
    return SFLIB_SetErr(sfd, SFD_ERR_PRIVATE_NO_BUFFER);
}

#define SFD_ERR_SET_OUTPUT_SJ ((int)0xff000191)
#define SFD_ERR_NO_PRIVATE_STREAM ((int)0xff000602)

int sfd_set_output_sj(SfdHandle *sfd, int id, SJ_OBJ *sj, SfdOutputFunc notify)
{
    SfdOutputWork *work;
    SfdStreamOutput *output;
    int stream;
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_OUTPUT_SJ);
    }
    stream = sfd->tracks[SFD_TRACK_PRIVATE].input;
    work = sfd->tracks[SFD_TRACK_PRIVATE].work;
    if (stream == SFD_NO_STREAM) {
        return SFLIB_SetErr(sfd, SFD_ERR_NO_PRIVATE_STREAM);
    }
    output = &work->outputs[id];
    output->sj = sj;
    output->notify = notify;
    output->copied = 0;
    output->object = 0;
    SFBUF_SetUoch(sfd, stream, id, output);
    return 0;
}

int sfd_private_exec(SfdHandle *sfd)
{
    int stream;
    if (SFTRN_GetTermFlg(sfd, SFD_TRACK_PRIVATE) != 1 &&
        SFBUF_GetTermFlg(sfd, sfd->tracks[SFD_TRACK_PRIVATE].input) == 1) {
        SFTRN_SetTermFlg(sfd, SFD_TRACK_PRIVATE, 1);
    }
    // @hack spelling: stream takes sfd->tracks[SFD_TRACK_PRIVATE].input before
    // the second test. SFBUF_GetPrepFlg could receive that expression directly,
    // matching the first test
    if (SFTRN_GetPrepFlg(sfd, SFD_TRACK_PRIVATE) != 1) {
        stream = sfd->tracks[SFD_TRACK_PRIVATE].input;
        if (SFBUF_GetPrepFlg(sfd, stream) == 1) {
            SFTRN_SetPrepFlg(sfd, SFD_TRACK_PRIVATE, 1);
        }
    }
    return 0;
}

static void sfd_outputs_reset(SfdHandle *sfd, SfdOutputWork *work, int stream)
{
    int i;
    work->unk_0 = 0;
    for (i = 0; i < SFD_STREAM_OUTPUTS_MAX; i++) {
        SfdStreamOutput *output = &work->outputs[i];
        output->sj = 0;
        output->notify = 0;
        output->copied = 0;
        output->object = 0;
        SFBUF_SetUoch(sfd, stream, i, output);
    }
}

int sfd_private_create(SfdHandle *sfd)
{
    SfdOutputWork *work = &sfd->private_out;
    sfd->tracks[SFD_TRACK_PRIVATE].work = work;
    sfd_outputs_reset(sfd, work, sfd->tracks[SFD_TRACK_PRIVATE].input);
    return 0;
}

#define SFD_ERR_SET_OUT_VOL ((int)0xff0001a3)

void sfd_set_out_vol(SfdHandle *sfd, int volume)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        SFLIB_SetErr(0, SFD_ERR_SET_OUT_VOL);
        return;
    }
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) != 0) {
        SfdAudioOutput *output = sfd->tracks[SFD_TRACK_AUDIO_OUT].work;
        output->set_vol(sfd, volume);
    }
}

void sfd_audio_out_set_speed(SfdHandle *sfd, int speed)
{
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) != 0) {
        SfdAudioOutput *output = sfd->tracks[SFD_TRACK_AUDIO_OUT].work;
        if (output->set_speed != 0) {
            output->set_speed(sfd, speed);
        }
    }
}

int sfd_audio_out_standby(SfdHandle *sfd)
{
    // @hack redundant: a test where both ways return 0
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    return 0;
}

int sfd_audio_out_start(SfdHandle *sfd)
{
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    return SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO, SFD_TRACK_START, 0, 0);
}

int sfd_audio_out_stop(SfdHandle *sfd)
{
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    return SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO, SFD_TRACK_STOP, 0, 0);
}

int sfd_audio_out_pause(SfdHandle *sfd, int kind)
{
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    return SFTRN_CallTrtTrif(sfd, SFD_TRACK_AUDIO, SFD_TRACK_PAUSE,
                             (void *)kind, 0);
}

#define SFD_ERR_AUDIO_OUT_NO_BUFFER ((int)0xff000a01)

int sfd_audio_out_no_buffer(SfdHandle *sfd)
{
    return SFLIB_SetErr(sfd, SFD_ERR_AUDIO_OUT_NO_BUFFER);
}

static int sfd_audio_out_update(SfdHandle *sfd)
{
    int stream;
    if (SFTRN_GetPrepFlg(sfd, SFD_TRACK_AUDIO_OUT) != 1 &&
        SFBUF_GetPrepFlg(sfd, sfd->tracks[SFD_TRACK_AUDIO_OUT].input) == 1) {
        SFTRN_SetPrepFlg(sfd, SFD_TRACK_AUDIO_OUT, 1);
    }
    // @hack spelling: stream takes sfd->tracks[SFD_TRACK_AUDIO_OUT].input
    // before the second test. SFBUF_GetTermFlg could receive that expression
    // directly, matching the first test
    if (SFTRN_GetTermFlg(sfd, SFD_TRACK_AUDIO_OUT) != 1) {
        stream = sfd->tracks[SFD_TRACK_AUDIO_OUT].input;
        if (SFBUF_GetTermFlg(sfd, stream) == 1) {
            SFTRN_SetTermFlg(sfd, SFD_TRACK_AUDIO_OUT, 1);
        }
    }
    return 0;
}

int sfd_audio_out_create(SfdHandle *sfd)
{
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) != 0) {
        sfd->tracks[SFD_TRACK_AUDIO_OUT].work = &sfd->audio_out;
    }
    return 0;
}

int sfd_audio_out_exec(SfdHandle *sfd)
{
    if (SFSET_GetCond(sfd, SFD_COND_AUDIO) == 0) {
        return 0;
    }
    return sfd_audio_out_update(sfd);
}

#define SFD_ERR_VIDEO_OUT_WRITE ((int)0xff000701)

// @hack redundant: the parameter named first is unused
int sfd_video_out_no_write(SfdHandle *sfd, void *first)
{
    return SFLIB_SetErr(sfd, SFD_ERR_VIDEO_OUT_WRITE);
}

int sfd_video_out_get_read(SfdHandle *sfd, SfdFrameInfo **frame, int *id)
{
    int stream;
    if (sfd->stat != SFD_STAT_STANDBY && sfd->stat != SFD_STAT_PLAYING) {
        *frame = 0;
        return 0;
    }
    stream = sfd->tracks[SFD_TRACK_VIDEO_OUT].input;
    return SFBUF_VfrmGetRead(sfd, stream, frame, id);
}

int sfd_video_out_add_read(SfdHandle *sfd, SfdFrameInfo *frame, int id)
{
    int stream = sfd->tracks[SFD_TRACK_VIDEO_OUT].input;
    return SFBUF_VfrmAddRead(sfd, stream, frame, id);
}

// once the input ends, wait for the clock to pass the last picture. with no
// clock, end the track immediately
static void sfd_video_out_update_ended(SfdHandle *sfd)
{
    if (SFTRN_GetTermFlg(sfd, SFD_TRACK_VIDEO_OUT) == 1) {
        return;
    }
    if (SFBUF_GetTermFlg(sfd, sfd->tracks[SFD_TRACK_VIDEO_OUT].input) != 1) {
        return;
    }
    if (SFSET_GetCond(sfd, SFD_COND_CLOCK) != SFD_CLOCK_NONE &&
        SFTIM_IsVideoTerm(sfd) == 0) {
        return;
    }
    SFTRN_SetTermFlg(sfd, SFD_TRACK_VIDEO_OUT, 1);
}

int sfd_video_out_exec(SfdHandle *sfd)
{
    if (SFSET_GetCond(sfd, SFD_COND_VIDEO) == 0) {
        return 0;
    }
    sfd_video_out_update_ended(sfd);
    if (SFTRN_GetPrepFlg(sfd, SFD_TRACK_VIDEO_OUT) != 1 &&
        SFBUF_GetPrepFlg(sfd, sfd->tracks[SFD_TRACK_VIDEO_OUT].input) == 1) {
        SFTRN_SetPrepFlg(sfd, SFD_TRACK_VIDEO_OUT, 1);
    }
    return 0;
}
