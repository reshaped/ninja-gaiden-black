// the linking stream controller (LSC) feeds queued files to a player

#include <cri_lsc.h>
#include <stddef.h>
#include "sofdec/mwsfd/handle.h"
#include "sofdec/mwsfd/library.h"
#include "sofdec/mwsfd/server.h"
#include "sofdec/mwsfd/sound.h"
#include "sofdec/sfd/sfd.h"
#include "sofdec/mwsfd/link/text.inc"

int mwsfsvr_lsc_failed(LSC_OBJ *lsc)
{
    return LSC_GetStat(lsc) == LSC_STAT_ERR;
}

void mwsfd_set_flow_limit(MwsfdHandle *ply, int limit)
{
    if (ply->lsc != NULL) {
        LSC_SetFlowLimit(ply->lsc, limit);
    }
}

void mwPlyLinkStm(MwsfdHandle *ply, int on)
{
    SfdHandle *sfd;
    if (mwsfd_handle_used(ply) != 1) {
        mwsfd_error(LINK_HANDLE_INVALID_TEXT);
        return;
    }
    // @hack spelling: sfd copies ply->sfd before the tests. SFD_SetConcatPlay
    // could take ply->sfd as its argument
    sfd = ply->sfd;
    if (ply->linked == 1 && on == 0) {
        ply->link_ended = 1;
    }
    if (ply->linked == 0 && on == 1 && SFD_SetConcatPlay(sfd) != 0) {
        mwsfd_error(LINK_FAILED_TEXT);
    }
    mwsfd_sound_set_link(&ply->sounds[0], on);
    mwsfd_sound_set_link(&ply->sounds[1], on);
    ply->linked = on;
}
