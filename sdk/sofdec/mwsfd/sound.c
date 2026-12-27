// audio output selection for the player's two sound slots

#include <sj.h>
#include <stddef.h>
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/sound.h"
#include "sofdec/sfd/mps_track.h"

// by MwsfdSound.kind. nothing sets one up
MwsfdSoundKind mwsfd_sound_kinds[MWSFD_SOUND_KINDS] = {0};

static int mwsfd_sound_ready(MwsfdSound *sound)
{
    if (mwsfd_sound_kinds[sound->kind].funcs == NULL) {
        return 0;
    }
    if (sound->used != 1) {
        return 0;
    }
    if (sound->handle == NULL) {
        return 0;
    }
    return 1;
}

void mwsfd_sound_start(MwsfdSound *sound)
{
    if (mwsfd_sound_ready(sound) && sound->funcs != NULL &&
        sound->funcs->start != NULL) {
        sound->funcs->start(sound->handle, sound->sj);
    }
}

void mwsfd_sound_stop(MwsfdSound *sound)
{
    if (mwsfd_sound_ready(sound) && sound->funcs != NULL &&
        sound->funcs->stop != NULL) {
        sound->funcs->stop(sound->handle);
    }
}

int mwsfd_sound_get_stat(MwsfdSound *sound)
{
    int stat = 0;
    if (!mwsfd_sound_ready(sound)) {
        return 0;
    }
    if (sound->funcs != NULL && sound->funcs->get_stat != NULL) {
        stat = sound->funcs->get_stat(sound->handle);
    }
    return stat;
}

void mwsfd_sound_pause(MwsfdSound *sound, int on)
{
    if (mwsfd_sound_ready(sound) && sound->funcs != NULL &&
        sound->funcs->pause != NULL) {
        sound->funcs->pause(sound->handle, on);
    }
}

void mwsfd_sound_set_volume(MwsfdSound *sound, int volume)
{
    if (mwsfd_sound_ready(sound) && sound->funcs != NULL &&
        sound->funcs->set_volume != NULL) {
        sound->funcs->set_volume(sound->handle, volume);
    }
}

void mwsfd_sound_set_link(MwsfdSound *sound, int on)
{
    if (mwsfd_sound_ready(sound) && sound->funcs != NULL &&
        sound->funcs->link != NULL) {
        sound->funcs->link(sound->handle, on);
    }
}

void mwsfd_sound_relink(MwsfdHandle *ply, int index)
{
    // @hack spelling: locals copy the SFD handle, SJ and channel before the
    // mwsfd_sound_ready test. each read could move to its use
    struct SfdHandle *sfd = ply->sfd;
    MwsfdSound *sound = &ply->sounds[index];
    SJ_OBJ *sj = sound->sj;
    int channel = sound->channel;
    if (mwsfd_sound_ready(sound)) {
        mwsfd_sound_stop(sound);
        sj->vtbl->Reset(sj);
        sfd_mps_set_stream_sj(sfd, channel + MPS_STREAM_AUDIO_FIRST, sj, NULL,
                              NULL);
    }
}

void mwsfd_sound_destroy(MwsfdSound *sound)
{
    // @hack spelling: kind takes a pointer to the sound kind before the ready
    // test. each use could index mwsfd_sound_kinds[sound->kind]
    MwsfdSoundKind *kind = &mwsfd_sound_kinds[sound->kind];
    void *handle;
    SJ_OBJ *sj;
    if (!mwsfd_sound_ready(sound)) {
        return;
    }
    // @hack spelling: handle and sj copy sound fields before
    // mwsfd_svr_goto_idle_border. later calls could read sound->handle
    // and sound->sj
    handle = sound->handle;
    sj = sound->sj;
    mwsfd_svr_goto_idle_border();
    mwsfd_sound_stop(sound);
    sound->used = 0;
    if (kind->funcs != NULL && kind->funcs->destroy != NULL) {
        kind->funcs->destroy(handle);
    }
    sj->vtbl->Destroy(sj);
    sound->handle = NULL;
    if (kind->funcs != NULL && kind->count != 0) {
        kind->count--;
        if (kind->count == 0 && kind->funcs->finish != NULL) {
            kind->funcs->finish();
        }
    }
}
