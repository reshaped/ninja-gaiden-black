// AIXP reads the file through one stream and routes each track to its own ADXT
// player. the game uses <cri_aixp.h>
#ifndef ADX_AIXP_H
#define ADX_AIXP_H

#include <cri_adxt.h>
#include <cri_aixp.h>
#include <sj.h>

#include "adx/aixd.h"

#define AIXP_TRACK_MAX AIXD_TRACK_MAX

// a player's states
#define AIXP_STAT_STOP 0
#define AIXP_STAT_PREP 1 // reading ahead, with the tracks' players paused
#define AIXP_STAT_PLAYING 2
#define AIXP_STAT_PLAYEND 3
#define AIXP_STAT_ERROR 4

// channel count for each track's player
#define AIXP_MODE_MAXNCH 0 // the maxnch given to AIXP_Create
#define AIXP_MODE_MONO 1 // one. nothing asks for it

typedef struct Aixp {
    char used;
    signed char stat; // an AIXP_STAT_ state
    signed char maxnch;
    signed char maxtrack;
    Aixd *aixd;
    struct ADXSTM_OBJ *stm;
    ADX_TALK *adxt[AIXP_TRACK_MAX]; // the tracks' players
    SJ_OBJ *sji; // the input ring, over ibuf
    SJ_OBJ *sj; // what aixd reads: sji, and null while stopped
    SJ_OBJ *sjo[AIXP_TRACK_MAX]; // the tracks' rings, over obuf
    unsigned char *ibuf;
    int ibuflen;
    int ibufxlen;
    unsigned char *obuf[AIXP_TRACK_MAX];
    int obufsize;
    int obufxlen;
    int paused;
    // 1 from the start of the tracks' players until they all play. an ADX file
    // keeps it until the player stops
    int started;
    char lpsw; // 1 to repeat the segments from lp_start to before lp_end
    char follow_seg; // 1 to go on from each segment to the next
    char start_req; // 1 until the server starts the stream
    int unk_1b4;
    int unk_1b8; // set to 0. nothing reads it
    int segment; // the segment the stream reads
    int first_segment;
    int lp_start;
    int lp_end;
    const char *fname;
    void *dir;
    int ofst;
    int fnsct;
    int pmode; // an ADXT_PMODE_. only ADXT_PMODE_FNAME is started here
    float bufsec; // the seconds to read ahead, or 0 for half of ibuf
    char unk_1e4[132];
    int mode; // an AIXP_MODE_
    // nonzero once a track's player has its mix bins. mono tracks 3 to 5 have
    // no entry, and use the start of unk_278
    int mixbins_set[3];
    // aixp_start writes i to unk_278 for mono track i and i and i + 1 for
    // stereo. only mono tracks without a mixbins_set entry read this mapping
    int unk_278[6];
    int volume[ADXT_SPEAKER_LFE + 1]; // in hundredths of a decibel
    // nonzero to leave the tracks' players alone. only AIXP_SetSpeakerVolume
    // sets it, by mistake, when it is given speaker 6
    int skip_players;
} Aixp;

#endif
