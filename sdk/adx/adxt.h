// shared player internals for ADXT, AIXP and ADXSTM. the game uses <cri_adxt.h>
#ifndef ADX_ADXT_H
#define ADX_ADXT_H

#include <cri_adxt.h>

#define ADXT_NO_LIMIT 0x7fffffff // an end sector that no read reaches
#define ADXT_NO_TRAP (-1) // trpnsmpl for no trap

// maxdecsmpl is the samples a player plays in this many server passes, or in
// half as many for data that doesn't loop
#define ADXT_LOOPED_PASSES 3
#define ADXT_LIMIT_BLOCKS 2 // maxdecsmpl is a multiple of this many blocks

// what the file server is doing: nothing, or a step of ADXT_ExecFsSvr
#define ADXT_FSSVR_IDLE 0
#define ADXT_FSSVR_CLAIMED 1 // taken by a thread, before its first step
#define ADXT_FSSVR_CVFS 3
#define ADXT_FSSVR_ADXSTM 4
#define ADXT_FSSVR_ADXF 5
#define ADXT_FSSVR_ADXSTM_AGAIN 6
#define ADXT_FSSVR_CVFS_AGAIN 7

#ifdef __cplusplus
extern "C" {
#endif

// the players. a free one holds zeros
extern ADX_TALK adxt_obj[ADXT_MAX_OBJ];
// the vertical blanks so far, for ADXT_GetTime. nothing counts them
extern int adxt_vsync_cnt;
// nonzero to play every channel in the center. nothing sets it
extern int adxt_center_pan;
// ADXT's version and build, then after a null the build's compiler and SDK
extern const char adxt_build_text[73];
extern int adxt_fssvr_stat; // an ADXT_FSSVR_

// start the player on the nsct sectors of fname from sector ofst. the caller
// has stopped it, and sets pmode. dir is passed to cvFsOpen. fname must stay
// valid until the player plays another file
void adxt_start_stm(ADX_TALK *adxt, const char *fname, void *dir, int ofst,
                    int nsct);
// make a player as ADXT_Create does, of one channel
ADX_TALK *adxt_create_mono(void *work, int worksize);
// send the player to an ADXT_SPEAKER_ at full volume. nothing tests speaker
void adxt_set_speakers(ADX_TALK *adxt, int speaker);

// step the queues of LSC, for the main thread's server
void adxt_exec_lsc_svr(void);
// run the file server once: it opens, reads and closes for ADX's streams. it
// does nothing while another thread runs it
void ADXT_ExecFsSvr(void);

#ifdef __cplusplus
}
#endif

#endif
