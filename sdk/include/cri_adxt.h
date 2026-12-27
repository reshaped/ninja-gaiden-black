// Xbox ADX initialization and streaming playback from AFS archives
#ifndef CRI_ADXT_H
#define CRI_ADXT_H

#include <sj.h>

struct ADXAMP_OBJ;
struct ADXSJD_OBJ;
struct ADXSTM_OBJ;
struct LSC_OBJ;
struct MWRNA_OBJ;

#define ADXT_MAX_OBJ 16 // the players in use at once
#define ADXT_MAX_NCH 2 // the channels of one player

// a player's state, in the order a play passes through them
#define ADXT_STAT_STOP 0
#define ADXT_STAT_DECINFO 1 // reading the header
#define ADXT_STAT_PREP 2 // decoding ahead, or ready and held
#define ADXT_STAT_PLAYING 3
#define ADXT_STAT_DECEND 4 // playing what is already decoded
#define ADXT_STAT_PLAYEND 5
#define ADXT_STAT_ERROR 6

// what a player reads. only ADXT_PMODE_AFS and ADXT_PMODE_SJ can start here
#define ADXT_PMODE_FNAME 0
#define ADXT_PMODE_AFS 1 // a file of a partition
#define ADXT_PMODE_MEM 2
#define ADXT_PMODE_SJ 3 // the caller's joint
#define ADXT_PMODE_SLFILE 4 // the files of its lsc

// what a player does after an error. nothing acts on it here
#define ADXT_RMODE_NOACT 0
#define ADXT_RMODE_STOP 1
#define ADXT_RMODE_REPLAY 2

// a player's ercode. a file that won't open or read sets ADXT_ERR_SHRTBUF. data
// that can't be decoded sets only ADXT_STAT_ERROR
#define ADXT_ERR_OK 0
#define ADXT_ERR_SHRTBUF (-1)
#define ADXT_ERR_SNDBLK (-2)

#define ADXT_TMODE_SFREQ 0 // ADXT_GetTime counts samples, not blanks

// ADXT_PAN_AUTO puts a mono channel in the center, and a stereo pair at the far
// left and right
#define ADXT_PAN_AUTO (-128)
#define ADXT_PAN_LEFT (-15)
#define ADXT_PAN_CENTER 0
#define ADXT_PAN_RIGHT 15

// the speakers a player can be sent to: one, or a pair
#define ADXT_SPEAKER_FL 0
#define ADXT_SPEAKER_FR 1
#define ADXT_SPEAKER_BL 2
#define ADXT_SPEAKER_BR 3
#define ADXT_SPEAKER_C 4
#define ADXT_SPEAKER_LFE 5
#define ADXT_SPEAKER_FRONT 6
#define ADXT_SPEAKER_BACK 7
#define ADXT_SPEAKER_C_LFE 8

// a player's work area starts at its first ADXT_WORK_ALIGN boundary. it holds
// an output ring for each channel, the input ring, and ADXF_FNAME_MAX bytes for
// its archive's name. the input ring is the whole sectors that are left
#define ADXT_WORK_ALIGN 64
#define ADXT_OBUF_SIZE 0x2000 // an output ring's samples
#define ADXT_OBUF_DIST 0x2060 // samples from one output ring to the next
#define ADXT_IBUF_XLEN 0x24 // the bytes past the input ring, for its wrap

// a player. it owns what its pointers name, unless a field says otherwise
typedef struct ADX_TALK {
    char used;
    signed char stat; // an ADXT_STAT_
    char pmode; // an ADXT_PMODE_
    signed char maxnch;
    struct ADXSJD_OBJ *sjd;
    struct ADXSTM_OBJ *stm; // reads the file into sjf
    struct MWRNA_OBJ *rna;
    SJ_OBJ *sjf; // the input ring, over ibuf
    // the decoder's input: sjf or the caller's joint, and null while stopped
    SJ_OBJ *sji;
    SJ_OBJ *sjo[ADXT_MAX_NCH]; // the output rings, over obuf
    unsigned char *ibuf;
    int ibuflen; // the input ring's bytes, in whole sectors
    int ibufxlen;
    unsigned char *obuf;
    int obufsize; // in samples, as obufdist is
    int obufdist;
    int svrfreq; // the server's passes a second
    short maxsct; // the input ring's sectors
    short minsct; // stm reads while sjf holds fewer sectors than this
    short outvol; // as ADXT_SetOutVol took it
    short outpan[ADXT_MAX_NCH]; // as ADXT_SetOutPan took it
    short outbalance;
    int maxdecsmpl; // the most samples one server pass decodes
    int lpcnt; // the loops played since the start
    int lp_skiplen; // the bytes from the loop's end to the next sector
    int trp; // nothing reads trp, wpos or mofst
    int wpos;
    int mofst;
    short ercode; // an ADXT_ERR_
    short pad_62;
    int edecpos; // always 0, as edeccnt and eshrtcnt are
    short edeccnt;
    short eshrtcnt;
    char lpflg; // 1 to repeat the data's loop, as every player does here
    char autorcvr; // an ADXT_RMODE_
    char fltmode;
    char execflag;
    char pstwait_flag; // set to hold a ready player in ADXT_STAT_PREP
    char pstready_flag; // set once it is ready
    char pause_flag;
    char pad_73;
    struct ADXAMP_OBJ *amp; // an amplitude monitor, or null
    SJ_OBJ *ampsji[ADXT_MAX_NCH];
    SJ_OBJ *ampsjo[ADXT_MAX_NCH];
    int time_ofst; // added to ADXT_GetTime's count
    int lesct; // one past the loop's last sector, or 0x7fffffff
    int trpnsmpl; // the samples from the last loop point to the next, or -1
    struct LSC_OBJ *lsc;
    char lnkflg; // set to decode on into the data after a footer
    char pad_99[3];
    int tvofst; // the time at vertical blank svcnt, for the other time modes
    int svcnt;
    int lnk_nsmpl; // the samples decoded of the data before this, if linked
    char open_req; // set while the server has a file to open
    char hdrlvl_flg; // 1 to add the header's own volume and pans
    char pad_aa[2];
    char *afs_fname; // the archive's name, in the work area
    const char *fname; // the file that stm opens, which is afs_fname
    void *dir; // a directory record, or null. no device here reads it
    int ofst; // the data's first sector in fname
    int fnsct; // the data's sectors
    int trap_clear_decdtlen; // always 0
} ADX_TALK;

// the priorities of ADXM's threads, as SetThreadPriority takes them
typedef struct AdxmThreadPriorities {
    int border_priority; // idle thread priority while SVM waits
    int unk_4; // nothing reads it
    int vsync_priority;
    int fs_priority;
    int main_priority; // nothing reads it
    int mwidle_priority;
} AdxmThreadPriorities;

#ifdef __cplusplus
extern "C" {
#endif

#define ADXT_DEF_SVRFREQ 60 // a pass at each vertical blank

// a null adxt is reported and otherwise ignored, unless a comment says that
// adxt must not be null

// start ADXT and end it, with the joints, the file system and the streams that
// it plays through. the calls nest. the last ADXT_Finish destroys every player,
// and must come before the last ADXM_ShutdownThrd
void ADXT_Init(void);
void ADXT_Finish(void);
// have func take ADX's error reports with obj, or drop them for a null func.
// func may be told of an error twice
void ADXT_EntryErrFunc(void (*func)(void *obj, const char *msg), void *obj);
// set the server's passes a second, for players made from now on. the first
// ADXT_Init sets ADXT_DEF_SVRFREQ
void ADXT_SetDefSvrFreq(int freq);
// run every player once. ADXM's threads do it at each vertical blank
void ADXT_ExecServer(void);
void ADXT_ExecHndl(ADX_TALK *adxt);

// make a stopped player of up to maxnch channels, at most ADXT_MAX_NCH, in the
// worksize bytes at work, which must last until ADXT_Destroy. nothing tests
// that they are enough. the player loops, at full volume and ADXT_PAN_AUTO. it
// returns null when no player, or no part that one needs, is free
ADX_TALK *ADXT_Create(int maxnch, void *work, int worksize);
#define ADXT_RELOAD_SHARE 0.85F // minsct, as a share of maxsct
// stop the player and free it. it waits out a server pass that is running
void ADXT_Destroy(ADX_TALK *adxt);
void ADXT_DestroyAll(void);

// stop the player, and play file flid of the loaded partition ptid. the
// server opens it later, so ADXT_GetStat tells of a file that won't open. for
// a ptid or flid with no file, the player stays stopped. a file whose loop ends
// within the sectors read before its header is known plays the loop only once.
// the player may then stay ADXT_STAT_PLAYING, in silence
void ADXT_StartAfs(ADX_TALK *adxt, int ptid, int flid);
// stop the player, and play the ADX data that comes through sj, one piece
// after another. sj stays the caller's
void ADXT_StartSj(ADX_TALK *adxt, SJ_OBJ *sj);
// stop the player. the server closes its file later
void ADXT_Stop(ADX_TALK *adxt);
// return the player's ADXT_STAT_, or -1 for a null adxt
int ADXT_GetStat(ADX_TALK *adxt);
// set *ncount to the time played, in units of 1 / *tscale second: normally
// samples and the sampling rate. it is 0 before the data plays, and the data's
// whole length once it has
void ADXT_GetTime(ADX_TALK *adxt, int *ncount, int *tscale);
// return the data's samples a channel, sampling rate and channels. each is 0
// until the header is read, and -1 for a null adxt
int ADXT_GetNumSmpl(ADX_TALK *adxt);
int ADXT_GetSfreq(ADX_TALK *adxt);
int ADXT_GetNumChan(ADX_TALK *adxt);

// set or return the pan of channel ch, which must be below ADXT_MAX_NCH: from
// ADXT_PAN_LEFT to ADXT_PAN_RIGHT, or ADXT_PAN_AUTO
void ADXT_SetOutPan(ADX_TALK *adxt, int ch, int pan);
int ADXT_GetOutPan(ADX_TALK *adxt, int ch);
// set or return the volume, in tenths of a decibel: 0 is full, and -999 the
// least. the data's header may add its own
void ADXT_SetOutVol(ADX_TALK *adxt, int vol);
int ADXT_GetOutVol(ADX_TALK *adxt);
// set the server's passes a second, for this player
void ADXT_SetSvrFreq(ADX_TALK *adxt, int freq);
// set the player's ADXT_RMODE_. adxt must not be null
void ADXT_SetAutoRcvr(ADX_TALK *adxt, int rmode);
// return the player's ADXT_ERR_. it stays until ADXT_ClearErrCode
int ADXT_GetErrCode(ADX_TALK *adxt);
void ADXT_ClearErrCode(ADX_TALK *adxt);
// hold the player in ADXT_STAT_PREP once it is ready, until flg is 0
void ADXT_SetWaitPlayStart(ADX_TALK *adxt, int flg);
// pause the player for a sw of 1, and play on for 0
void ADXT_Pause(ADX_TALK *adxt, int sw);
// the pitch shift, transps semitones and detune cents. adxt must not be null
void ADXT_SetTranspose(ADX_TALK *adxt, int transps, int detune);
void ADXT_GetTranspose(ADX_TALK *adxt, int *transps, int *detune);
// say that no more data comes. ADX data ignores it. adxt must not be null
void ADXT_TermSupply(ADX_TALK *adxt);
// ask a paused player to drop nsmpl samples, and return the samples dropped.
// the renderer here drops none. adxt must not be null
int ADXT_DiscardSmpl(ADX_TALK *adxt, int nsmpl);
// set what ADXT_GetTime adds to its count. adxt must not be null
void ADXT_SetTimeOfst(ADX_TALK *adxt, int ofst);
// set whether to go on into data after a footer. adxt must not be null
void ADXT_SetLnkSw(ADX_TALK *adxt, int sw);
// add up to nsmpl samples of silence, in nch channels, to the data still to be
// decoded. it returns the samples added, which are 0 for a stopped player.
// adxt must not be null, nor nch 0
int ADXT_InsertSilence(ADX_TALK *adxt, int nch, int nsmpl);

// return whether the siz bytes at adr start with an ADX header. *hdrsiz then
// takes the header's bytes
int ADXT_IsHeader(char *adr, int siz, int *hdrsiz);
// return whether they start with the footer that ends ADX data. *endsiz then
// takes siz, not the footer's length
int ADXT_IsEndcode(char *adr, int siz, int *endsiz);

// a program sets ADX up in this order: the file system, the sound, the
// threads, then ADXT_Init

// let ADX open files, by names below the directory *params, or from the top of
// the drive for a null params
void adx_setup_file_system(const char **params);
void adx_shutdown_file_system(void);
// play through obj, an IDirectSound, or play nothing for a null obj
void adx_setup_sound(void *obj);
// start the threads that run ADX, at prio, or at their usual priorities for a
// null prio. nothing tells the caller of a failure
void adx_setup_threads(AdxmThreadPriorities *prio);
// start ADX's threads, as adx_setup_threads does, and end them. the calls nest.
// ADXM_ShutdownThrd may wait 30 seconds for a thread that won't end. by a
// shipped bug, once a failed start is ended, the next one makes no threads
void ADXM_SetupThrd(AdxmThreadPriorities *prio);
void ADXM_ShutdownThrd(void);
// run the servers that belong to the main thread, and every server while
// there are no ADX threads. call it each frame. it returns 0
int adxm_exec_main(void);
// does nothing, and returns 0
int adx_gsc_init(void);

// the player's sound buffer. each call needs a player made after
// adx_setup_sound was given an IDirectSound

// return the IDirectSoundBuffer in *buffer. the player retains ownership
void adxxb_get_sound_buffer(ADX_TALK *adxt, void **buffer);
// send the player to mixbins, a DSMIXBINS
void adxxb_set_mix_bins(ADX_TALK *adxt, void *mixbins);
// set the volumes of the mix bins it is sent to, from a DSMIXBINS
void adxxb_set_mix_bin_volumes(ADX_TALK *adxt, void *mixbins);
const char *adxxb_get_version(void);

#ifdef __cplusplus
}
#endif

#endif
