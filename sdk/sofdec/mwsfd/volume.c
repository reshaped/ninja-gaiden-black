// movie volume control

#include "sofdec/mwsfd/handle.h"
#include "sofdec/sfd/audio.h"

void mwsfd_set_out_vol(MwsfdHandle *ply, int volume)
{
    sfd_set_out_vol(ply->sfd, volume);
}
