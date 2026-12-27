// this build never creates an amplitude monitor, so the player's amp pointer
// stays null
#ifndef ADX_ADXAMP_H
#define ADX_ADXAMP_H

#include <cri_adxt.h>
#include <sj.h>

// a monitor's states. ADXAMP sets no other
#define ADXAMP_STAT_STOP 0
#define ADXAMP_STAT_EXEC 2

// a monitor, with two joints for each channel, at sji and sjo. nothing reads
// the fields after sjo
typedef struct ADXAMP_OBJ {
    char used;
    signed char stat; // an ADXAMP_STAT_ state
    signed char maxnch;
    char pad_03;
    SJ_OBJ *sji[ADXT_MAX_NCH];
    SJ_OBJ *sjo[ADXT_MAX_NCH];
    int nsmpl[ADXT_MAX_NCH];
    int nch;
    int sfreq;
    float frmlen;
    float frmprd;
    int nfrm;
} ADXAMP_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// free the monitor. a null amp is ignored
void ADXAMP_Destroy(ADXAMP_OBJ *amp);
// clear the monitor's counts and joints, and start it
void ADXAMP_Start(ADXAMP_OBJ *amp);
void ADXAMP_Stop(ADXAMP_OBJ *amp);
void ADXAMP_SetSfreq(ADXAMP_OBJ *amp, int sfreq);

#ifdef __cplusplus
}
#endif

#endif
