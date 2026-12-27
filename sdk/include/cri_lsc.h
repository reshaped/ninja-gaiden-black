// a linking stream controller (LSC) feeds queued files into one stream joint.
// each ADXT and Sofdec player owns one, but the game never starts them
#ifndef CRI_LSC_H
#define CRI_LSC_H

#include <sj.h>

struct ADXSTM_OBJ;

#define LSC_STM_MAX 16 // the files in one queue
#define LSC_OBJ_MAX 32 // the controllers in use at once

// a controller's state
#define LSC_STAT_STOP 0
#define LSC_STAT_WAIT 1 // started, with no file to read
#define LSC_STAT_EXEC 2 // reading
#define LSC_STAT_ERR 3

// a queued file's state
#define LSC_STM_STAT_WAIT 0
#define LSC_STM_STAT_READ 1
#define LSC_STM_STAT_END 2

// a queued file: fsct sectors of fname, from sector ofst
typedef struct LSC_SINFO {
    int sid; // its stream ID
    const char *fname; // the caller's
    int fname_sum; // the sum of fname's characters, to catch a change
    void *dir; // a directory record, or null. no device here reads it
    int ofst;
    int fsct;
    int stat; // an LSC_STM_STAT_
    int rdsct; // the sectors read
} LSC_SINFO;

typedef struct LSC_OBJ {
    char used;
    signed char stat; // an LSC_STAT_
    char rdflg; // 1 while fp has been started on a file
    char lpflg; // 1 to queue each file again once it is read
    char pause; // 1 to hold the controller
    char rsv1;
    short rsv2;
    SJ_OBJ *sj; // the caller's joint, which takes the data
    SJCK ck;
    int bufmin; // fp reads while sj holds less data than this, in bytes
    int bsize; // the bytes sj holds when full
    int wpos; // where in sinfo the next file goes
    int rpos; // the file being read, the first in the queue
    int nstm; // the files queued
    struct ADXSTM_OBJ *fp; // the caller's stream, or null
    int fsct; // the sectors of the file being read
    int reqsct;
    int errcnt;
    LSC_SINFO sinfo[LSC_STM_MAX]; // the queue, a ring
} LSC_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// a null lsc is reported, unless a comment says otherwise

// these calls nest. the last LSC_Finish destroys every controller
void LSC_Init(void);
void LSC_Finish(void);
// have func take LSC's errors with obj, or drop them for a null func
void LSC_EntryErrFunc(void (*func)(void *obj, const char *msg), void *obj);

// make a stopped controller that reads into sj, which stays the caller's. it
// returns null when every controller is in use
LSC_OBJ *LSC_Create(SJ_OBJ *sj);
// stop the controller and free it. a null lsc is ignored
void LSC_Destroy(LSC_OBJ *lsc);
// set the stream the controller reads through, which it needs before it
// reads. stm stays the caller's, and lsc must not be null
void LSC_SetStmHndl(LSC_OBJ *lsc, struct ADXSTM_OBJ *stm);
// queue nsct sectors of fname from sector ofst. fname must stay valid and
// unchanged while it is queued. it returns the file's stream ID, or -1 when
// the queue is full
int LSC_EntryFileRange(LSC_OBJ *lsc, const char *fname, void *dir, int ofst,
                       int nsct);
// stop the controller and its stream, and empty its queue
void LSC_Stop(LSC_OBJ *lsc);
// run every controller once
void LSC_ExecServer(void);
// return the controller's LSC_STAT_, or -1 for a null lsc
int LSC_GetStat(LSC_OBJ *lsc);
// return the files queued, or -1 for a null lsc
int LSC_GetNumStm(LSC_OBJ *lsc);
// set bufmin, which starts at eight tenths of bsize. a min outside 0 to bsize
// changes nothing
void LSC_SetFlowLimit(LSC_OBJ *lsc, int min);

#ifdef __cplusplus
}
#endif

#endif
