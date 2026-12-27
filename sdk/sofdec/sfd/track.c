// SFD track dispatch and stream connections

#include <string.h>
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"

static __inline void sfd_link_input(SfdHandle *sfd, int stream, int track)
{
    sfd->streams[stream].reader = track;
    sfd->tracks[track].input = stream;
}

static __inline void sfd_link_output(SfdHandle *sfd, int track, int output,
                                     int stream)
{
    SfdTrack *writer = &sfd->tracks[track];
    SfdStream *target = &sfd->streams[stream];
    writer->outputs[output] = stream;
    target->writer = track;
}

int SFTRN_CallTrSetup(SfdHandle *sfd, int call)
{
    int result = 0;
    int i;
    for (i = 0; i < SFD_TRACKS; i++) {
        const SfdTrackFunc *funcs = sfd->tracks[i].funcs;
        if (funcs != 0) {
            result = funcs[call](sfd, 0, 0, 0);
            if (result != 0) {
                break;
            }
        }
    }
    return result;
}

int SFTRN_CallTrtTrif(SfdHandle *sfd, int track, int call, void *first,
                      void *second)
{
    const SfdTrackFunc *funcs = sfd->tracks[track].funcs;
    if (funcs == 0) {
        return 0;
    }
    return funcs[call](sfd, first, second, 0);
}

void SFTRN_SetPrepFlg(SfdHandle *sfd, int track, int prepared)
{
    sfd->tracks[track].prepared = prepared;
}

int SFTRN_GetPrepFlg(SfdHandle *sfd, int track)
{
    return sfd->tracks[track].prepared;
}

void SFTRN_SetTermFlg(SfdHandle *sfd, int track, int ended)
{
    sfd->tracks[track].ended = ended;
}

int SFTRN_GetTermFlg(SfdHandle *sfd, int track)
{
    return sfd->tracks[track].ended;
}

int SFTRN_IsSetup(SfdHandle *sfd, int track)
{
    return sfd->tracks[track].funcs != 0;
}

int SFTRN_Init(const SfdTrackFunc **kinds, const SfdTrackFunc *const *tables)
{
    int result;
    int i;
    memcpy(kinds, tables, SFD_TRACK_KINDS * sizeof(*kinds));
    result = 0;
    for (i = 0; i < SFD_TRACK_KINDS; i++) {
        if (tables[i] == 0) {
            break;
        }
        result = tables[i][SFD_TRACK_INIT](0, 0, 0, 0);
        if (result != 0) {
            break;
        }
    }
    return result;
}

static void sfd_tracks_link_video(SfdHandle *sfd, SfdTrackTables *tables)
{
    sfd_link_input(sfd, SFD_STREAM_VIDEO, SFD_TRACK_VIDEO);
    sfd_link_output(sfd, SFD_TRACK_VIDEO, SFD_OUTPUT, SFD_STREAM_PICTURES);
    if (tables->tables[SFD_TRACK_VIDEO_POST] != 0) {
        sfd_link_input(sfd, SFD_STREAM_PICTURES, SFD_TRACK_VIDEO_POST);
        sfd_link_output(sfd, SFD_TRACK_VIDEO_POST, SFD_OUTPUT,
                        SFD_STREAM_POST_PICTURES);
        sfd_link_input(sfd, SFD_STREAM_POST_PICTURES, SFD_TRACK_VIDEO_OUT);
    } else {
        sfd_link_input(sfd, SFD_STREAM_PICTURES, SFD_TRACK_VIDEO_OUT);
    }
}

static void sfd_tracks_link_audio(SfdHandle *sfd, SfdTrackTables *tables)
{
    sfd_link_input(sfd, SFD_STREAM_AUDIO, SFD_TRACK_AUDIO);
    sfd_link_output(sfd, SFD_TRACK_AUDIO, SFD_OUTPUT, SFD_STREAM_SAMPLES);
    if (tables->tables[SFD_TRACK_AUDIO_POST] != 0) {
        sfd_link_input(sfd, SFD_STREAM_SAMPLES, SFD_TRACK_AUDIO_POST);
        sfd_link_output(sfd, SFD_TRACK_AUDIO_POST, SFD_OUTPUT,
                        SFD_STREAM_POST_SAMPLES);
        sfd_link_input(sfd, SFD_STREAM_POST_SAMPLES, SFD_TRACK_AUDIO_OUT);
    } else {
        sfd_link_input(sfd, SFD_STREAM_SAMPLES, SFD_TRACK_AUDIO_OUT);
    }
}

static void sfd_tracks_link_system(SfdHandle *sfd, SfdTrackTables *tables)
{
    sfd_link_input(sfd, SFD_STREAM_SYSTEM, SFD_TRACK_SYSTEM);
    if (tables->tables[SFD_TRACK_VIDEO] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SYSTEM, SFD_OUTPUT_VIDEO,
                        SFD_STREAM_VIDEO);
        sfd_tracks_link_video(sfd, tables);
    } else {
        SFSET_SetCond(sfd, SFD_COND_VIDEO, 0);
        sfd->conds_default[SFD_COND_VIDEO] = 0;
    }
    if (tables->tables[SFD_TRACK_AUDIO] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SYSTEM, SFD_OUTPUT_AUDIO,
                        SFD_STREAM_AUDIO);
        sfd_tracks_link_audio(sfd, tables);
    } else {
        SFSET_SetCond(sfd, SFD_COND_AUDIO, 0);
        sfd->conds_default[SFD_COND_AUDIO] = 0;
    }
    if (tables->tables[SFD_TRACK_PRIVATE] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SYSTEM, SFD_OUTPUT_PRIVATE,
                        SFD_STREAM_PRIVATE);
        sfd_link_input(sfd, SFD_STREAM_PRIVATE, SFD_TRACK_PRIVATE);
    }
}

static int sfd_tracks_link(SfdHandle *sfd, SfdTrackTables *tables)
{
    if (tables->tables[SFD_TRACK_SYSTEM] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SUPPLY, SFD_OUTPUT, SFD_STREAM_SYSTEM);
        sfd_tracks_link_system(sfd, tables);
        return 0;
    }
    if (tables->tables[SFD_TRACK_VIDEO] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SUPPLY, SFD_OUTPUT, SFD_STREAM_VIDEO);
        sfd_tracks_link_video(sfd, tables);
        SFSET_SetCond(sfd, SFD_COND_AUDIO, 0);
        sfd->conds_default[SFD_COND_AUDIO] = 0;
        return 0;
    }
    if (tables->tables[SFD_TRACK_AUDIO] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SUPPLY, SFD_OUTPUT, SFD_STREAM_AUDIO);
        sfd_tracks_link_audio(sfd, tables);
        SFSET_SetCond(sfd, SFD_COND_VIDEO, 0);
        sfd->conds_default[SFD_COND_VIDEO] = 0;
        return 0;
    }
    if (tables->tables[SFD_TRACK_PRIVATE] != 0) {
        sfd_link_output(sfd, SFD_TRACK_SUPPLY, SFD_OUTPUT, SFD_STREAM_PRIVATE);
        sfd_link_input(sfd, SFD_STREAM_PRIVATE, SFD_TRACK_PRIVATE);
        SFSET_SetCond(sfd, SFD_COND_AUDIO, 0);
        SFSET_SetCond(sfd, SFD_COND_VIDEO, 0);
        sfd->conds_default[SFD_COND_VIDEO] = 0;
        sfd->conds_default[SFD_COND_AUDIO] = 0;
        return 0;
    }
    return -1;
}

#define SFD_ERR_NO_TRACK_TO_FEED ((int)0xff000302)

int SFTRN_InitHn(SfdHandle *sfd, SfdTrack *tracks, SfdCreateParam *prm,
                 void *work)
{
    SfdTrackTables *tables = prm->tables;
    int i;
    for (i = 0; i < SFD_TRACKS; i++) {
        SfdTrack *track = &tracks[i];
        const SfdTrackFunc *funcs;
        int output;
        track->work = 0;
        // @hack spelling: funcs takes the table before track->ended is stored.
        // the read could move to the track->funcs assignment
        funcs = tables->tables[i];
        track->ended = 0;
        track->prepared = 0;
        track->funcs = funcs;
        track->input = SFD_NO_STREAM;
        for (output = 0; output < SFD_TRACK_OUTPUTS; output++) {
            track->outputs[output] = SFD_NO_STREAM;
        }
        track->end_at = SFD_END_UNSEEN;
    }
    if (sfd_tracks_link(sfd, tables) != 0) {
        return SFLIB_SetErr(sfd, SFD_ERR_NO_TRACK_TO_FEED);
    }
    return 0;
}
