// SFD_tr_in_mem accepts input from the game and marks the stream ready on each
// pass. direct reads report an error

#include "sofdec/sfd/error.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/sfd/stream.h"
#include "sofdec/sfd/track.h"

static int sfd_supply_nothing(SfdHandle *sfd)
{
    return 0;
}

int sfd_supply_exec(SfdHandle *sfd)
{
    SFBUF_SetPrepFlg(sfd, sfd->tracks[SFD_TRACK_SUPPLY].outputs[SFD_OUTPUT], 1);
    return 0;
}

int sfd_supply_get_write(SfdHandle *sfd, SfdStreamSpans *spans)
{
    int stream = sfd->tracks[SFD_TRACK_SUPPLY].outputs[SFD_OUTPUT];
    return SFBUF_RingGetWrite(sfd, stream, spans);
}

int sfd_supply_add_write(SfdHandle *sfd, int size, int written)
{
    int stream = sfd->tracks[SFD_TRACK_SUPPLY].outputs[SFD_OUTPUT];
    return SFBUF_RingAddWrite(sfd, stream, size, written);
}

#define SFD_ERR_SUPPLY_READ ((int)0xff000501)

int sfd_supply_no_read(SfdHandle *sfd)
{
    return SFLIB_SetErr(sfd, SFD_ERR_SUPPLY_READ);
}

const SfdTrackFunc SFD_tr_in_mem[SFD_TRACK_CALLS] = {
    (SfdTrackFunc)sfd_supply_nothing,   (SfdTrackFunc)sfd_supply_nothing,
    (SfdTrackFunc)sfd_supply_exec,      (SfdTrackFunc)sfd_supply_nothing,
    (SfdTrackFunc)sfd_supply_nothing,   (SfdTrackFunc)sfd_supply_nothing,
    (SfdTrackFunc)sfd_supply_nothing,   (SfdTrackFunc)sfd_supply_nothing,
    (SfdTrackFunc)sfd_supply_nothing,   (SfdTrackFunc)sfd_supply_get_write,
    (SfdTrackFunc)sfd_supply_add_write, (SfdTrackFunc)sfd_supply_no_read,
    (SfdTrackFunc)sfd_supply_no_read,   (SfdTrackFunc)sfd_supply_nothing,
};
