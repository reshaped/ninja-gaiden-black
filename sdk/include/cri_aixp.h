// AIXP plays synchronized audio tracks with separate speaker routing. the game
// uses it for surround sound in movies
#ifndef CRI_AIXP_H
#define CRI_AIXP_H

#include <cri_adxt.h>

struct Aixp;

#define AIXP_OBJ_MAX 4 // the players in use at once

#ifdef __cplusplus
extern "C" {
#endif

// start AIXP and end it, and ADXT with it. the calls nest. the last
// AIXP_Finish destroys every player
void AIXP_Init(void);
void AIXP_Finish(void);
// make a stopped player of maxtrack tracks, at most 32, of maxnch channels
// each, at most ADXT_MAX_NCH. nothing tests either. work must stay in place
// until AIXP_Destroy. each track takes 0x2080 bytes of it, and 0x40c0 more for
// each channel. the player reads ahead into the rest, which must be 0x2840 or
// more. it returns null when the tracks don't fit, or when no player, or no
// part that one needs, is free
struct Aixp *AIXP_Create(int maxtrack, int maxnch, void *work, int worksize);
// stop the player and free it
void AIXP_Destroy(struct Aixp *aixp);
// stop the player, and play the AIX file fname, which must stay valid until the
// player stops. dir is a directory record, or null. no device here reads it.
// the file must have no more than maxtrack tracks, which nothing tests. an ADX
// file never plays. nothing tells the caller of a file that won't play.
//
// with a maxnch of 2, the first three tracks go to the front, to the back, and
// to the center with the low frequencies. with 1, the first four go to the
// front left, the front right, the back left and the back right
void AIXP_StartFname(struct Aixp *aixp, const char *fname, void *dir);
// repeat the file's first segment while sw is 1
void AIXP_SetLpSw(struct Aixp *aixp, int sw);
// set the volume of one speaker for a stereo player in tenths of a decibel.
// zero gives full volume and -1000 gives silence. a speaker outside
// ADXT_SPEAKER_FL through ADXT_SPEAKER_LFE overwrites player state
void AIXP_SetSpeakerVolume(struct Aixp *aixp, int speaker, int vol);
// run every player once. ADXM's threads do it at each vertical blank
void AIXP_ExecServer(void);

#ifdef __cplusplus
}
#endif

#endif
