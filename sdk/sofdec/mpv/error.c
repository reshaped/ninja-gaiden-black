// error callbacks for the library and individual decoders

#include <stddef.h>
#include "sofdec/mpv/mpv.h"
#include "sofdec/sfd/error.h"

static void mpv_error_report(SfdErrorInfo *error, int code)
{
    error->code = code;
    if (code != 0 && error->func != NULL) {
        error->func(error->object, code);
    }
}

SfdErrorInfo mpv_lib_error; // receives errors reported with a null handle

void MPVERR_Init(void)
{
    mpv_lib_error.func = NULL;
    mpv_lib_error.object = NULL;
    mpv_lib_error.code = 0;
    mpv_lib_error.fault_count = 0;
    mpv_lib_error.recover_count = 0;
}

int MPVERR_SetCode(MpvHandle *mpv, int code)
{
    if (mpv == NULL) {
        mpv_error_report(&mpv_lib_error, code);
    } else {
        mpv_error_report(&mpv->error, code);
    }
    return code;
}

int MPV_SetErrFunc(MpvHandle *mpv, MPV_ERRFN func, void *object)
{
    if (MPVLIB_CheckHn(mpv) != 0) {
        return MPVERR_SetCode(NULL, MPV_ERR_SET_ERR_FUNC);
    }
    mpv->error.func = func;
    mpv->error.object = object;
    return 0;
}
