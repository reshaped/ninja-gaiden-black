// this build leaves the decoder hooks and countdown callback empty

#include "sofdec/mpv/mpv.h"

void mpv_destroy_hook(MpvHandle *mpv)
{
}

void mpv_param_hook(MpvHandle *mpv, int id, int value)
{
}

void mpv_callback_default(void)
{
}

void mpv_picture_done_hook(MpvHandle *mpv)
{
}

int MPVVLC_IsVlcSizErr(void)
{
    return 0;
}

int mpv_create_hook(MpvHandle *mpv)
{
    return 0;
}
