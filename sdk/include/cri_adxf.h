// ADXF reads whole sectors asynchronously from files or AFS archive entries
#ifndef CRI_ADXF_H
#define CRI_ADXF_H

#include <sj.h>

struct ADXSTM_OBJ;
struct WxFicCache;

#define ADXF_OBJ_MAX 16 // the files open at once
#define ADXF_PART_MAX 256 // the partitions, numbered from 0
// a partition keeps its archive's name in this many bytes. a name of as many
// characters or more is cut, and has no null
#define ADXF_FNAME_MAX 256
// an archive of this many files loads empty, and one of more won't load
#define ADXF_FILE_MAX 0x10000
#define ADXF_DEF_SCT_SIZE 2048 // a sector's bytes
#define ADXF_DEF_REQ_RD_SCT 512 // the sectors a stream asks for at a time

// the state of a handle, or of a partition's load. the values are ADXSTM's
#define ADXF_STAT_STOP 1
#define ADXF_STAT_READING 2
#define ADXF_STAT_READEND 3
#define ADXF_STAT_ERROR 4

// the calls' results. ADXT_EntryErrFunc's function gets most failures too
#define ADXF_ERR_OK 0
#define ADXF_ERR_FATAL (-1) // any failure without a code of its own
#define ADXF_ERR_INTERNAL (-2) // no joint was free for the read
#define ADXF_ERR_PRM (-3) // a bad argument
#define ADXF_ERR_STM_OPEN (-5) // the file didn't open, or a read failed

// the command history: the last entries that the calls below wrote. a call
// writes one as it starts, and one as it ends, unless it ends early
#define ADXF_CMD_HSTRY_MAX 16
#define ADXF_CMD_OPEN 1
#define ADXF_CMD_OPEN_AFS 2
#define ADXF_CMD_CLOSE 3
#define ADXF_CMD_READ_NW32 4
#define ADXF_CMD_STOP 5
#define ADXF_CMD_NUM_MAX 16
#define ADXF_HSTRY_ENTRY 0
#define ADXF_HSTRY_EXIT 1
#define ADXF_HSTRY_NO_PRM (-1) // stands for an argument the call lacks

// an open file
typedef struct ADX_FS {
    char used;
    signed char stat; // an ADXF_STAT_
    // 1 when the last request was ADXF_ReadSj32's, into the caller's joint
    char sjflag;
    char stopping; // nothing sets it
    struct ADXSTM_OBJ *stm;
    SJ_OBJ *sj; // the joint over buf that ADXF_ReadNw made, or null
    int fnsct; // the file's sectors
    int fsize; // the file's bytes
    int skpos; // the read position, in sectors
    int rdstpos; // the request's first sector, counted from fname's start
    int rqsct; // the sectors the request asked for
    int rdsct; // the sectors it has read
    void *buf;
    int bsize;
    int rqrdsct; // the sectors the stream asks for at a time
    int ofst; // the file's first sector in fname: 0 unless it is in an AFS
    void *dir; // a directory record, or null. no device here reads it
    // the caller's string, or for a file of a partition, the partition's
    const char *fname;
    // these keep ofst and fnsct from the open. nothing reads them
    int open_ofst;
    int open_fnsct;
} ADX_FS;

// a partition: the list of an AFS archive's files, in the caller's memory
typedef struct ADXF_PTINFO {
    struct ADXF_PTINFO *next; // always null
    int size; // the bytes of the struct and its table
    int nfile; // the archive's files
    unsigned short nentry; // nfile, as 16 bits
    char type; // always 0
    // 1 where top holds l, or 0 for w, as ADXF_LoadPartitionNw makes it
    char wide;
    char fname[ADXF_FNAME_MAX]; // the file the archive is in
    void *curdir; // fname's directory record, or null
    int ofst; // the archive's first sector in that file
    // the first file's place in the archive, then each file's size. the table
    // runs on past the struct
    union {
        int l[1]; // in bytes
        unsigned short w[2]; // in sectors
    } top;
} ADXF_PTINFO;

typedef struct ADXF_CMD_HSTRY {
    char cmdid; // an ADXF_CMD_
    char fg; // ADXF_HSTRY_ENTRY or ADXF_HSTRY_EXIT
    short ncall; // which of the command's calls it is, from 1
    int prm[3];
} ADXF_CMD_HSTRY;

// for adx_fic_create's depth
#define ADX_FIC_ALL_LEVELS (-1)
#define ADX_FIC_TOP_LEVEL 0

#ifdef __cplusplus
extern "C" {
#endif

// start ADXF and end it. the calls nest, and ADXT_Init and ADXT_Finish make
// them too. the last ADXF_Finish closes every file
void ADXF_Init(void);
void ADXF_Finish(void);

// open the file fname and wait until it is open. fname must stay valid until
// ADXF_Close. dir is a directory record, or null. no device here reads it, but
// a record changes what ADXF_GetFsizeByte counts. it returns null when the file
// won't open or no handle is free
ADX_FS *ADXF_Open(const char *fname, void *dir);
// open file flid of the loaded partition ptid, as ADXF_Open does
ADX_FS *ADXF_OpenAfs(int ptid, int flid);
// close the file, and stop its request. a null adxf is ignored
void ADXF_Close(ADX_FS *adxf);
void ADXF_CloseAll(void);

// a request reads nsct sectors from the read position, or to the file's end
// if that is nearer. each call returns the sectors it asked for, without
// waiting. it returns 0 while another request runs, and at the file's end.
// a failure is below 0

// read into sj, which stays the caller's
int ADXF_ReadSj32(ADX_FS *adxf, int nsct, SJ_OBJ *sj);
// read into buf, which must lie on a 4-byte boundary and hold nsct sectors
// until the request ends
int ADXF_ReadNw(ADX_FS *adxf, int nsct, void *buf);
// stop the request, and return the read position in sectors. a request cut
// short leaves it where the request began
int ADXF_Stop(ADX_FS *adxf);
// run each open file's request once. ADXT's file server calls it
void ADXF_ExecServer(void);
// return the file's ADXF_STAT_, or ADXF_ERR_PRM for a null adxf
int ADXF_GetStat(ADX_FS *adxf);
// return the file's size in bytes, or a failure below 0. a file of a partition,
// or one opened with a directory record, counts whole sectors
int ADXF_GetFsizeByte(ADX_FS *adxf);
// return the file's size in sectors, rounded up. by a shipped bug, a failure
// returns 0. adxf must not be null
int ADXF_GetFsizeSct(ADX_FS *adxf);

// find file flid of the loaded partition ptid. fname takes the archive's
// name, in ADXF_FNAME_MAX bytes, *dir its directory record, *ofst the file's
// first sector and *fnsct its sectors. it returns ADXF_ERR_PRM, with *ofst
// and *fnsct -1, when there is no such file
int ADXF_GetFnameRangeEx(int ptid, int flid, char *fname, void **dir, int *ofst,
                         int *fnsct);

// start to load the AFS archive fname as partition ptid. call ADXF_GetPtStat
// until the load ends. ptinfo must hold the struct and a short for each file,
// and stay in place while the partition is used. a null fname loads the
// archive that is file 0 of partition 0.
//
// one load runs at a time: another gets ADXF_ERR_FATAL. so does an archive
// that won't open, which leaves the partition empty. after ADXF_ERR_INTERNAL,
// call ADXF_StopPtLd before another file opens, or the next load can close that
// file
int ADXF_LoadPartitionNw(int ptid, const char *fname, void *dir,
                         ADXF_PTINFO *ptinfo);
// do the next step of partition ptid's load, and return its ADXF_STAT_:
// ADXF_STAT_READEND once every file can be opened. ADXF_STAT_ERROR is final.
// it returns ADXF_ERR_PRM for a ptid other than the last one loaded
int ADXF_GetPtStat(int ptid);
// give up the load. a load stopped while it reads stays ADXF_STAT_READING, and
// every later load is refused until the last ADXF_Finish
void ADXF_StopPtLd(void);

// file caches: each keeps the files below a directory open, so that a read of
// one never waits for its open

// start and stop the cache system. calls nest, including those from
// adx_setup_file_system and adx_shutdown_file_system. after a full shutdown and
// restart, a cache from adx_fic_create_nw never opens its files and
// adx_fic_destroy on that cache never returns
void adx_fic_enter(void);
void adx_fic_leave(void);
// open the files of dirname, to depth levels below it, and return the cache, or
// null. the cache lives in the size bytes at memory. for a null memory it takes
// what it needs from the heap, and crashes where the heap has too little.
// adx_fic_create_nw returns before the files are open.
//
// once a file doesn't fit its cache, no later cache can open its files.
// adx_fic_create then never returns, nor does adx_fic_create_nw for a null
// memory
struct WxFicCache *adx_fic_create(const char *dirname, int depth, void *memory,
                                  int size);
struct WxFicCache *adx_fic_create_nw(const char *dirname, int depth,
                                     void *memory, int size);
// return the cache's WXFIC_STAT_, from adx/wxfic.h, or -1 for a null cache. a
// file that won't open or doesn't fit leaves WXFIC_STAT_ERROR for good
int adx_fic_get_stat(struct WxFicCache *cache);
// close the cache's files and free it. a null cache is ignored
void adx_fic_destroy(struct WxFicCache *cache);
// close fname in the first cache containing it so future opens read from disk.
// any non-null cache argument works
void adx_fic_disable_file(struct WxFicCache *cache, const char *fname);

#ifdef __cplusplus
}
#endif

#endif
