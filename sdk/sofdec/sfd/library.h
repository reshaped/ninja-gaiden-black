// SFD startup, active handles, vertical blanks, shared lock and timing
#ifndef SOFDEC_SFD_LIBRARY_H
#define SOFDEC_SFD_LIBRARY_H

#include "sofdec/sfd/condition.h"
#include "sofdec/sfd/error.h"
#include "sofdec/sfd/track.h"

#ifdef __cplusplus
extern "C" {
#endif

struct SfdHandle;
struct SfdTimer;

#define SFD_HANDLES 8
// MWSFD passes sizeof(SfdHandle) to sfd_is_version_compatible
#define SFD_HANDLE_SIZE 0x3640

typedef struct SfdInitParam {
    // SFTRN_Init copies all SFD_TRACK_KINDS pointers, then initializes each
    // track kind up to the first null pointer
    const SfdTrackFunc *const *tracks;
    int vhz_x1000; // vertical blank rate in millihertz
} SfdInitParam;

typedef struct SfdVsyncClock {
    volatile int count; // vertical blanks since SFD_Init
    int unk_4; // set to 0. nothing reads it
    int rate; // vertical blank rate in millihertz
} SfdVsyncClock;

typedef struct SfdLibrary {
    int conds[SFD_CONDITIONS]; // defaults for new handles
    SfdInitParam prm;
    int unk_198; // set to 0. nothing reads it
    SfdErrorInfo error; // errors with no associated handle
    SfdVsyncClock clock;
    int buffer_work; // unused by SFBUF_Init
    const SfdTrackFunc *tracks[SFD_TRACK_KINDS];
    int resetting; // 1 while SFD_Stop or SFD_Destroy rebuilds a handle
    void *adxt_kept; // ADXT player saved across a rebuild
    struct SfdHandle *handles[SFD_HANDLES]; // null for free slots
} SfdLibrary;

extern SfdLibrary SFLIB_libwork;
// last handle to pass SFLIB_CheckHn. freeing the handle leaves this set
extern struct SfdHandle *sfd_current;

// run SFD_TRACK_INIT for each registered track kind. return the first error or
// 0 on success
int SFD_Init(SfdInitParam *prm);
// return 1 if handle_size matches SFD_HANDLE_SIZE, else 0. version is ignored
int sfd_is_version_compatible(const char *version, int handle_size);
// return -1 for a null or free handle. otherwise set sfd_current and return 0.
// a failed rebuild in SFD_Stop can leave the handle free
int SFLIB_CheckHn(struct SfdHandle *sfd);
// both calls use the SVM lock and ignore state
void SFLIB_LockCs(int *state);
void SFLIB_UnlockCs(int *state);
// MWSFD calls this once per vertical blank for all handles
void SFD_VbIn(void);

// register a timer user. CFG_GetValue can override the channel. channel -1
// disables the performance counter
void sfd_tmr_init(int channel);
// after the last user leaves, the count drops to 0 but the frequency stays set.
// if the counter was usable, sfd_get_time now returns 0
void sfd_tmr_finish(void);
__int64 sfd_tmr_get_count(void); // 0 if disabled or idle
int sfd_tmr_unusable(void); // 1 for a frequency of 0 or 1
__int64 sfd_tmr_get_frequency(void); // 0 before init, 1 if disabled

// read the performance counter. if unavailable, try the current handle's
// external clock, then the vertical blank count times 1000. the product
// overflows after 2,147,483 blanks
__int64 sfd_get_time(void);
// ticks per second for the last reading. take a reading if needed
__int64 sfd_get_time_unit(void);
void sfd_timer_reset(struct SfdTimer *timer);
// record one sample and update the total, minimum and maximum
void sfd_timer_record(struct SfdTimer *timer, __int64 time);

#ifdef __cplusplus
}
#endif

#endif
