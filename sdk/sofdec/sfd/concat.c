// consecutive movies share a playback timeline. a queue tracks the sample count
// for each movie

#include <limits.h>
#include "sofdec/sfd/clock.h"
#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/library.h"
#include "sofdec/sfd/sfd.h"

#define SFD_ERR_SET_CONCAT_PLAY ((int)0xff000161)

int SFD_SetConcatPlay(SfdHandle *sfd)
{
    if (SFLIB_CheckHn(sfd) != 0) {
        return SFLIB_SetErr(0, SFD_ERR_SET_CONCAT_PLAY);
    }
    SFSET_SetCond(sfd, SFD_COND_CONCAT, 1);
    return 0;
}

int sfd_is_concat_play(SfdHandle *sfd)
{
    return SFSET_GetCond(sfd, SFD_COND_CONCAT) != 0;
}

int sfd_skips_system_end(SfdHandle *sfd)
{
    return SFSET_GetCond(sfd, SFD_COND_CONCAT) != 0 ||
           SFSET_GetCond(sfd, SFD_COND_SKIP_SYSTEM_END) != 0;
}

int sfd_skips_sequence_end(SfdHandle *sfd)
{
    return SFSET_GetCond(sfd, SFD_COND_CONCAT) != 0 ||
           SFSET_GetCond(sfd, SFD_COND_SKIP_SEQUENCE_END) != 0;
}

void SFCON_UpdateConcatTime(SfdHandle *sfd, int time)
{
    int state;
    SfdClock *clock = &sfd->clock;
    int count;
    SFLIB_LockCs(&state);
    clock->concat_time += time;
    // @hack spelling: the new count stays in local count until after the
    // history write. clock->concat_count could hold it directly
    count = clock->concat_count + 1;
    clock->concat_history[count % SFD_CONCAT_HISTORY] = clock->concat_time;
    clock->concat_count = count;
    SFLIB_UnlockCs(&state);
}

int sfd_concat_put_samples(SfdHandle *sfd, int samples, int rate)
{
    int state;
    SfdClock *clock = &sfd->clock;
    int result;
    SFLIB_LockCs(&state);
    if (clock->samples_put - clock->samples_taken >= SFD_CONCAT_SAMPLES) {
        result = 0;
    } else {
        result = 1;
        clock->samples_rate = rate;
        clock->samples[clock->samples_put % SFD_CONCAT_SAMPLES] = samples;
        clock->samples_put++;
    }
    SFLIB_UnlockCs(&state);
    return result;
}

int sfd_concat_get_samples(SfdHandle *sfd, int *samples, int *rate)
{
    int state;
    SfdClock *clock = &sfd->clock;
    int result;
    SFLIB_LockCs(&state);
    if (clock->samples_put - clock->samples_taken <= 0) {
        *samples = -1;
        result = 0;
    } else {
        result = 1;
        *rate = clock->samples_rate;
        *samples = clock->samples[clock->samples_taken % SFD_CONCAT_SAMPLES];
        clock->samples_taken++;
    }
    SFLIB_UnlockCs(&state);
    return result;
}

__int64 sfd_scale64(__int64 a, __int64 b, __int64 c)
{
    int sign;
    __int64 result;
    if (c == 0) {
        return (a ^ b) >= 0 ? _I64_MAX : _I64_MIN;
    }
    sign = 1;
    if (a < 0) {
        a = -a;
        sign = -1;
    }
    if (b < 0) {
        b = -b;
        sign = -sign;
    }
    if (c < 0) {
        c = -c;
        sign = -sign;
    }
    result = (a * b + c / 2) / c;
    if (sign < 0) {
        result = -result;
    }
    return result;
}
