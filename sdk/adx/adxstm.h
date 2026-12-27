// an ADXSTM stream reads a range of sectors from a file into a joint (<sj.h>).
// the ADX file server, ADXT_ExecFsSvr, opens, reads and closes the file for
// each stream
#ifndef ADX_ADXSTM_H
#define ADX_ADXSTM_H

#include <sj.h>

#include "adx/cvfs.h"

// a stream's states
#define ADXSTM_STAT_STOP 1
#define ADXSTM_STAT_READING 2
#define ADXSTM_STAT_READEND 3 // at its range's end, or its limit
// the open failed, or a failed read's retry failed or was refused because
// another file was reading
#define ADXSTM_STAT_ERROR 4

#define ADXSTM_OBJ_MAX 40

#define ADXSTM_SCT_SIZE 2048
// a count of sectors for a range to the file's end, or a read with no limit
#define ADXSTM_SCT_ALL 0xfffff
// ADXSTM_SetEos's sct for the range's end
#define ADXSTM_EOS_RANGE_END (-1)
// the pools of streams
#define ADXSTM_POOL_RT 0 // real time: the players'
#define ADXSTM_POOL_NORMAL 0x100 // ADXF's

// the file server calls this when a read reaches the end sector. the callback
// can seek to resume reading at a new position
typedef void (*AdxstmEosFunc)(void *obj);

// a stream. position and eossct count from its range's first sector
typedef struct ADXSTM_OBJ {
    char used;
    signed char stat; // an ADXSTM_STAT_ state
    char reading; // nonzero while a read is out
    char realtime; // 1 for a stream of ADXSTM_POOL_RT. nothing reads it
    SJ_OBJ *sj;
    CvFsFile *file; // null until the server opens it
    int ofst; // the range's first sector in the file
    int fsize; // the range's bytes
    int fnsct; // the range's sectors
    int rdsize; // the most bytes of room a read takes from sj
    int bufsize; // a read starts only while sj holds fewer bytes than this
    int rdsct; // the sectors that the read that is out asked for
    SJCK ck; // the room that read took
    int maxsct; // the most sectors a read asks for
    int eossct; // the end sector, which no read passes
    int rdbyte; // the bytes read since the start
    AdxstmEosFunc eosfunc;
    void *eosobj;
    int capacity; // the bytes of sj's data and room when it was given
    char pause; // 1 to start no read
    // 1 from bind until the server finishes its attempt to open the file
    char open_request;
    char close_request; // 1 from a release until the server closes the file
    char started; // 1 from a start to the server's next step
    // 1 from a stop until the read that is out ends. the server then stops the
    // stream, unless started says that it was started again
    char stop_request;
    char opened; // 1 while the file is open, or being opened
    int nretry; // the reads that have failed in a row
    const char *fname; // the caller's
    void *dir; // passed to cvFsOpen
    int position; // the read position
    // the most sectors to read after a start, or ADXSTM_SCT_ALL
    unsigned int limit_sct;
} ADXSTM_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// set ADXSTM up, and shut it down. pairs nest. the first ADXSTM_Init and the
// last ADXSTM_Finish free every stream but close no file, so destroy each
// stream first. ADXSTM_Init returns 1
int ADXSTM_Init(void);
void ADXSTM_Finish(void);

// a call whose name ends in Nw asks the file server for its work, and returns
// at once. the same call without the Nw runs the server until the work is
// done

// make a stopped stream from pool, an ADXSTM_POOL_. it returns null when the
// pool has none free. the stream reads nothing until it has a joint, a file and
// an end sector. sj may be null, for ADXSTM_SetSj to give later
ADXSTM_OBJ *ADXSTM_Create(SJ_OBJ *sj, int pool);
// release the stream's file, as ADXSTM_ReleaseFile does, and free the stream. a
// null stm is ignored
void ADXSTM_Destroy(ADXSTM_OBJ *stm);
// have the stream read into sj, which must not be null, whenever sj has room.
// this undoes ADXSTM_SetBufSize
void ADXSTM_SetSj(ADXSTM_OBJ *stm, SJ_OBJ *sj);

// have the stream read the nsct sectors of fname from sector offset, or all
// from there for ADXSTM_SCT_ALL. dir is passed to cvFsOpen. release the
// stream's last file first. fname must stay valid until the stream takes
// another or is destroyed.
//
// once open, the range is cut at the file's end, and the read position is 0.
// the end sector stays as it was. a file that won't open is reported, and the
// stream becomes ADXSTM_STAT_ERROR
void ADXSTM_BindFileNw(ADXSTM_OBJ *stm, const char *fname, void *dir,
                       int offset, int nsct);
void ADXSTM_BindFile(ADXSTM_OBJ *stm, const char *fname, void *dir, int offset,
                     int nsct);
// wait until the stream's file is open, or has failed to open. a released file
// is opened again. a stream that was given no file returns at once
void ADXSTM_WaitOpen(ADXSTM_OBJ *stm);
// stop the stream and close its file. a file still to be opened stays closed
void ADXSTM_ReleaseFileNw(ADXSTM_OBJ *stm);
void ADXSTM_ReleaseFile(ADXSTM_OBJ *stm);

// start reading at the read position. a range of no sectors makes the stream
// ADXSTM_STAT_READEND at once. a read still out from before is dropped, and the
// room it took never goes back to sj. it returns 1
int ADXSTM_Start(ADXSTM_OBJ *stm);
// start as ADXSTM_Start does, to read nsct sectors at most. the stream becomes
// ADXSTM_STAT_READEND once it has read them
int ADXSTM_Start2(ADXSTM_OBJ *stm, int nsct);
// stop the stream once its read ends. a start before then cancels the stop
void ADXSTM_StopNw(ADXSTM_OBJ *stm);
void ADXSTM_Stop(ADXSTM_OBJ *stm);
// return the stream's ADXSTM_STAT_ state
int ADXSTM_GetStat(ADXSTM_OBJ *stm);
// move the read position to sct, or to the range's end for an sct past it. it
// returns the read position. a read that is out adds its sectors to the new
// position as it ends
int ADXSTM_Seek(ADXSTM_OBJ *stm, int sct);
// return the read position, or 0 while no file is open
int ADXSTM_Tell(ADXSTM_OBJ *stm);
// set the end sector. if the stream reaches it before the end of the range, the
// stream stays in ADXSTM_STAT_READING until the read position or end sector
// changes. if the end sector precedes the read position, each read fails
void ADXSTM_SetEos(ADXSTM_OBJ *stm, int sct);
// set the function called at the end sector, or null for none
void ADXSTM_EntryEosFunc(ADXSTM_OBJ *stm, AdxstmEosFunc func, void *obj);
// have reads start only while sj holds fewer than bufsize bytes, and take at
// most rdsize bytes of its room. bytes that sj's reader has taken but not put
// back count as held. it returns 1
int ADXSTM_SetBufSize(ADXSTM_OBJ *stm, int bufsize, int rdsize);
// set the most sectors a read asks for, which starts at 512. it returns 1
int ADXSTM_SetReqRdSize(ADXSTM_OBJ *stm, int nsct);
// start no read while pause is 1
void ADXSTM_SetPause(ADXSTM_OBJ *stm, int pause);
// return the range's bytes, and its sectors. a range to the file's end is
// ADXSTM_SCT_ALL sectors until the file is open. the bytes are those of whole
// sectors, except that a whole file with no dir gives its own size
int ADXSTM_GetFileLen(ADXSTM_OBJ *stm);
int ADXSTM_GetFileSct(ADXSTM_OBJ *stm);

// step every stream, unless another thread is doing so. a step stops, closes
// and opens as asked, then starts a read or ends the one that is out
void ADXSTM_ExecServer(void);
void adxstm_exec_cvfs_server(void);

#ifdef __cplusplus
}
#endif

#endif
