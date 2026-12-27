// RNADMY ports discard samples and use mwg_rna_clock to report playback
// position without a sound device
#ifndef ADX_RNADMY_H
#define ADX_RNADMY_H

#include "adx/mwrna.h"

#define RNADMY_PORT_MAX 16

// a port. its times and counts are in samples at 44,100 Hz
typedef struct RnaDmyPort {
    MwRnaSnd snd;
    int used;
    // 1 to time each play from the last stop, not from its own start. only
    // rnadmy_set_start_at_stop, which nothing calls, sets it
    int start_at_stop;
    int frequency; // stored sample rate, unused for timing
    unsigned int buffer_samples;
    int start; // the time its play counts from
    int stop; // the time of its last stop
    int played; // from start to the last get_play_pos
} RnaDmyPort;

#ifdef __cplusplus
extern "C" {
#endif

extern MwRnaSndInterface rnadmy_interface;
// return the performance counter in microseconds, which wraps after 2^32
unsigned int rnadmy_clock(void);

// MWSND's ports use the three calls below too

// set both results to 0
void rnadmy_get_ex_prm(RnaDmyPort *port, int kind, int *res0, int *res1);
int rnadmy_get_trns_stat(RnaDmyPort *port, int ch); // returns 1
int rnadmy_nothing(RnaDmyPort *port); // the unk_64. returns 0

#ifdef __cplusplus
}
#endif

#endif
