// select the next picture for display. picture indices correspond to frame
// slots on the same handle

#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/frame.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/track.h"
#include "sofdec/sfd/video.h"

SfdPicture *sfd_picture_of_frame(SfdHandle *sfd, SfdFrameInfo *frame)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdPicture *pictures = video->pictures;
    int i;
    for (i = 0; i < SFD_FRAMES; i++) {
        if (&sfd->frames[i].frame == frame) {
            return &pictures[i];
        }
    }
    return 0;
}

SfdPicture *sfd_picture_by_id(SfdHandle *sfd, int id)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdPicture *picture = video->pictures;
    int i;
    for (i = 0; i < SFD_PICTURES; i++, picture++) {
        if (picture->frame_id == id) {
            return picture;
        }
    }
    return 0;
}

SfdFrameSlot *sfd_frame_of_picture(SfdHandle *sfd, SfdPicture *picture)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    int count = video->picture_count;
    SfdPicture *each = video->pictures;
    int i;
    for (i = 0; i < count; i++, each++) {
        if (each == picture) {
            return &sfd->frames[i];
        }
    }
    return 0;
}

void SFMPVF_TermDec(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    video->decode_ended = 1;
}

int SFMPVF_IsTermDec(SfdHandle *sfd)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    return video->decode_ended;
}

void SFMPVF_SetGopStat(SfdHandle *sfd, int flush)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    video->flush = flush;
}

int SFMPVF_GetNumFrm(SfdHandle *sfd)
{
    int lock;
    SfdVideoWork *video;
    SfdPicture *picture;
    int waiting;
    int i;
    SFLIB_LockCs(&lock);
    video = sfd->tracks[SFD_TRACK_VIDEO].work;
    picture = video->pictures;
    waiting = 0;
    for (i = 0; i < video->picture_count; i++, picture++) {
        if ((picture->state == SFD_PICTURE_DECODED ||
             picture->state == SFD_PICTURE_DECODED_REFERENCE) &&
            picture->frame_id == SFD_NO_FRAME_ID) {
            waiting++;
        }
    }
    if (video->decode_ended == 1 && waiting == 0) {
        waiting = SFMPVF_ENDED;
    }
    SFLIB_UnlockCs(&lock);
    return waiting;
}

SfdPicture *SFMPVF_AllocFrm(SfdHandle *sfd)
{
    int lock;
    SfdVideoWork *video;
    SfdPicture *picture;
    int count;
    int i;
    SFLIB_LockCs(&lock);
    video = sfd->tracks[SFD_TRACK_VIDEO].work;
    count = video->picture_count;
    picture = video->pictures;
    for (i = 0; i < count; i++, picture++) {
        if (picture->state == SFD_PICTURE_FREE && picture->unk_4 == 0) {
            picture->state = SFD_PICTURE_DECODING;
            break;
        }
    }
    if (i == count) {
        picture = 0;
    }
    SFLIB_UnlockCs(&lock);
    return picture;
}

void SFMPVF_FreeFrm(SfdPicture *picture)
{
    if (picture != 0) {
        picture->state = SFD_PICTURE_FREE;
    }
}

void SFMPVF_StbyFrm(SfdPicture *picture)
{
    if (picture != 0) {
        picture->state = SFD_PICTURE_DECODED;
    }
}

void sfd_picture_set_decoded_reference(SfdPicture *picture)
{
    if (picture != 0) {
        picture->state = SFD_PICTURE_DECODED_REFERENCE;
    }
}

void sfd_picture_release(SfdPicture *picture)
{
    if (picture != 0) {
        picture->frame_id = SFD_NO_FRAME_ID;
        picture->state = picture->state == SFD_PICTURE_DECODED_REFERENCE
                             ? SFD_PICTURE_REFERENCE
                             : SFD_PICTURE_FREE;
    }
}

void sfd_picture_drop_reference(SfdPicture *picture)
{
    if (picture != 0) {
        picture->state = picture->state == SFD_PICTURE_DECODED_REFERENCE
                             ? SFD_PICTURE_DECODED
                             : SFD_PICTURE_FREE;
    }
}

// display_order restarts at each group. compare the movie number, sequence
// count and group count first. a null picture sorts last
static int sfd_picture_shows_after(SfdPicture *picture, SfdPicture *other)
{
    if (picture == 0) {
        return 1;
    }
    if (other->movie < picture->movie) {
        return 1;
    }
    if (other->movie > picture->movie) {
        return 0;
    }
    if (other->header.sequences < picture->header.sequences) {
        return 1;
    }
    if (other->header.sequences > picture->header.sequences) {
        return 0;
    }
    if (other->header.groups < picture->header.groups) {
        return 1;
    }
    if (other->header.groups > picture->header.groups) {
        return 0;
    }
    return other->header.display_order < picture->header.display_order;
}

int sfd_take_frame_id(SfdHandle *sfd)
{
    int id = sfd->next_frame_id++;
    if (sfd->next_frame_id < 0) {
        sfd->next_frame_id = 0;
    }
    return id;
}

SfdPicture *SFMPVF_HoldFrm(SfdHandle *sfd)
{
    int lock;
    SfdVideoWork *video;
    SfdPicture *picture;
    SfdPicture *earliest;
    int waiting;
    int i;
    SFLIB_LockCs(&lock);
    video = sfd->tracks[SFD_TRACK_VIDEO].work;
    picture = video->pictures;
    earliest = 0;
    waiting = 0;
    for (i = 0; i < video->picture_count; i++, picture++) {
        if ((picture->state == SFD_PICTURE_DECODED ||
             picture->state == SFD_PICTURE_DECODED_REFERENCE) &&
            picture->frame_id == SFD_NO_FRAME_ID) {
            waiting++;
            if (sfd_picture_shows_after(earliest, picture)) {
                earliest = picture;
            }
        }
    }
    // an undecoded B picture shows before the reference decoded ahead of it
    if (waiting == 1 && video->decode_ended == 0 && video->flush == 0) {
        earliest = 0;
    }
    SFLIB_UnlockCs(&lock);
    return earliest;
}

// select the two earliest waiting pictures, using null for missing entries.
// until decoding ends, keep one picture in reserve even during a flush. the
// caller holds the lock
static void sfd_picture_two_earliest(SfdHandle *sfd, SfdPicture **first,
                                     SfdPicture **second)
{
    SfdVideoWork *video = sfd->tracks[SFD_TRACK_VIDEO].work;
    SfdPicture *picture = video->pictures;
    int count = video->picture_count;
    int waiting;
    int i;
    *first = 0;
    *second = 0;
    waiting = 0;
    for (i = 0; i < count; i++, picture++) {
        if ((picture->state == SFD_PICTURE_DECODED ||
             picture->state == SFD_PICTURE_DECODED_REFERENCE) &&
            picture->frame_id == SFD_NO_FRAME_ID) {
            waiting++;
            if (sfd_picture_shows_after(*first, picture)) {
                *second = *first;
                *first = picture;
            } else if (sfd_picture_shows_after(*second, picture)) {
                *second = picture;
            }
        }
    }
    if (video->decode_ended == 0) {
        waiting--;
    }
    if (waiting <= 0) {
        *first = 0;
        *second = 0;
    } else if (waiting == 1) {
        *second = 0;
    }
}

// return the second picture in display order if playback is active and the
// picture is due, else null. sfd_time_check_due updates the clock's history
static SfdPicture *sfd_picture_next_due(SfdHandle *sfd)
{
    int lock;
    SfdPicture *first;
    SfdPicture *second;
    SFLIB_LockCs(&lock);
    if (sfd->stat == SFD_STAT_PLAYING) {
        sfd_picture_two_earliest(sfd, &first, &second);
        if (second != 0 &&
            SFSET_GetCond(sfd, SFD_COND_CLOCK) != SFD_CLOCK_NONE &&
            sfd_time_check_due(sfd, second->shown_time, second->time_unit) ==
                0) {
            second = 0;
        }
    } else {
        second = 0;
    }
    SFLIB_UnlockCs(&lock);
    return second;
}

#define SFD_ERR_CHECK_NEXT_FRAME_DUE ((int)0xff000183)

int sfd_check_next_frame_due(SfdHandle *sfd)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        SFLIB_SetErr(0, SFD_ERR_CHECK_NEXT_FRAME_DUE);
        return 0;
    }
    return sfd_picture_next_due(sfd) != 0;
}
