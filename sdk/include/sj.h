// CRI stream joints pass chunks from one writer to one reader
#ifndef SJ_H
#define SJ_H

// the writer takes a chunk from SJ_LIN_FREE, fills it and appends it to
// SJ_LIN_DATA. the reader returns the consumed chunk to SJ_LIN_FREE
#define SJ_LIN_FREE 0
#define SJ_LIN_DATA 1

#define SJ_ERR_PRM (-3) // only error code used by stream joints

struct SJ_IF;

// len bytes at data
typedef struct SJCK {
    unsigned char *data;
    int len;
} SJCK;

// called with EntryErrFunc's obj and SJ_ERR_PRM
typedef void (*SjErrorFunc)(void *obj, int ecode);

// each implementation stores its own fields after the vtable pointer
typedef struct SJ_OBJ {
    const struct SJ_IF *vtbl;
} SJ_OBJ;

// id selects one of the two lines. an invalid id reports an error and moves no
// bytes, but may clear the chunk. PutChunk and UngetChunk ignore empty chunks
typedef struct SJ_IF {
    void *QueryInterface; // three unused COM slots
    void *AddRef;
    void *Release;
    // the caller retains ownership of the backing memory
    void (*Destroy)(SJ_OBJ *sj);
    // 16-byte identifier for the joint type
    const void *(*GetUuid)(SJ_OBJ *sj);
    // restore both lines to their initial state
    void (*Reset)(SJ_OBJ *sj);
    // take up to nbyte bytes from the front of a line. ck->len may be less than
    // the available total and is zero for an empty line
    void (*GetChunk)(SJ_OBJ *sj, int id, int nbyte, SJCK *ck);
    // put the unused tail of the last chunk back at the front
    void (*UngetChunk)(SJ_OBJ *sj, int id, SJCK *ck);
    // append the chunk to the selected line
    void (*PutChunk)(SJ_OBJ *sj, int id, SJCK *ck);
    // available bytes on the selected line
    int (*GetNumData)(SJ_OBJ *sj, int id);
    // report whether GetChunk can supply nbyte and store the available length
    // in *rbyte
    int (*IsGetChunk)(SJ_OBJ *sj, int id, int nbyte, int *rbyte);
    // report joint errors to func with obj. pass null for func to disable
    // callbacks. new joints inherit the handler set by ADXT_EntryErrFunc
    void (*EntryErrFunc)(SJ_OBJ *sj, SjErrorFunc func, void *obj);
} SJ_IF;

// byte counters for SJRBF_GetFlowCnt
#define SJRBF_FLOW_GET 0 // bytes taken minus bytes returned
#define SJRBF_FLOW_PUT 1 // bytes appended

#ifdef __cplusplus
extern "C" {
#endif

// each joint type counts nested Init calls. the last Finish releases every
// joint of that type
void SJRBF_Init(void);
void SJRBF_Finish(void);
void SJMEM_Init(void);
void SJMEM_Finish(void);
void SJUNI_Init(void);
void SJUNI_Finish(void);

// buf needs bsize bytes for the initially empty ring plus xsize bytes for
// chunks that wrap around. return chunks in order and start each data chunk
// inside the ring. the joint checks neither condition, so the reader may
// receive incorrect data
//
// creation returns null when all 256 ring joints are busy
SJ_OBJ *SJRBF_Create(unsigned char *buf, int bsize, int xsize);
// original buffer, ring size and wraparound space
unsigned char *SJRBF_GetBufPtr(SJ_OBJ *sj);
int SJRBF_GetBufSize(SJ_OBJ *sj);
int SJRBF_GetXtrSize(SJ_OBJ *sj);
// bytes transferred on this line since creation or reset
int SJRBF_GetFlowCnt(SJ_OBJ *sj, int id, int type);

// expose bsize bytes at data to a reader. this joint accepts no writes.
// creation returns null when all 32 memory joints are busy
SJ_OBJ *SJMEM_Create(unsigned char *data, int bsize);
int SJMEM_GetBufSize(SJ_OBJ *sj);

// split off the first nbyte bytes into *ck1 and store the remainder in *ck2.
// either output may alias ck
void SJ_SplitChunk(SJCK *ck, int nbyte, SJCK *ck1, SJCK *ck2);
// each block begins with a seven-character tag. byte 8 starts a seven-digit
// hexadecimal length and byte 16 starts the payload
//
// return the block and store its payload in *found. reaching the end of the
// chunk or an optional end_tag first returns null and clears *found
char *SJ_SearchTag(SJCK *ck, const char *tag, const char *end_tag, SJCK *found);

#ifdef __cplusplus
}
#endif

#endif
