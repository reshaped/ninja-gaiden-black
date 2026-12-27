// internal layouts of the three stream joint types. <sj.h> declares the public
// interface
#ifndef ADX_SJ_H
#define ADX_SJ_H

#include <sj.h>

// the joints of each kind
#define SJRBF_OBJ_MAX 256
#define SJMEM_OBJ_MAX 32
#define SJUNI_OBJ_MAX 64

// a ring joint. its data and free lines are runs of the ring, which may wrap
typedef struct SJRBF_OBJ {
    SJ_OBJ sj;
    int used;
    const void *uuid;
    int ndata; // the bytes the data line holds
    int nfree; // the bytes the free line holds
    int free_pos; // the free line's front, in bytes from buf
    int data_pos; // the data line's front, in bytes from buf
    unsigned char *buf;
    int bsize; // the ring's bytes
    int xsize; // the bytes after the ring, which repeat its start
    int flow[2][2]; // SJRBF_GetFlowCnt's counts, by line and SJRBF_FLOW_
    SjErrorFunc err_func; // or null
    void *err_obj;
} SJRBF_OBJ;

// a memory joint. its free line is always empty
typedef struct SJMEM_OBJ {
    SJ_OBJ sj;
    int used;
    const void *uuid;
    int ndata; // the bytes the data line holds
    int data_pos; // the data line's front, in bytes from buf
    unsigned char *buf;
    int bsize;
    SjErrorFunc err_func; // or null
    void *err_obj;
} SJMEM_OBJ;

// a chunk in a line of a general joint
typedef struct SjuniNode {
    struct SjuniNode *next; // or null
    int unk_04; // never set
    SJCK ck;
} SjuniNode;

#define SJUNI_LIN_MAX 4 // a general joint's lines

// only SJUNI_MODE_SEPA returns an empty chunk if the first chunk on the line
// exceeds nbyte
#define SJUNI_MODE_SEPA 0
// GetChunk splits such a chunk, and chunks that touch are joined
#define SJUNI_MODE_JOIN 1

// a general joint. each of its lines is a list of chunks
typedef struct SJUNI_OBJ {
    SJ_OBJ sj;
    char used;
    char mode; // an SJUNI_MODE_
    char pad_06[2];
    const void *uuid;
    SjuniNode *work; // every node, in a line or in pool
    int nnode; // how many nodes work holds
    SjuniNode *pool; // the nodes that no line holds
    SjuniNode *line[SJUNI_LIN_MAX];
    SjErrorFunc err_func; // or null
    void *err_obj;
} SJUNI_OBJ;

#ifdef __cplusplus
extern "C" {
#endif

// report msg through SVM_CallErr1
void sj_error(const char *msg);
// add a user to SJ's count, and take one off. the count changes nothing
void sj_init(void);
void sj_finish(void);

// these wrappers share the SVM lock. only LSC and MWRNA accept a state pointer,
// which both ignore
void sj_lock(void);
void sj_unlock(void);
void lsc_lock(int *state);
void lsc_unlock(int *state);
void mwrna_lock(int *state);
void mwrna_unlock(int *state);
void adxenc_lock(void);
void adxenc_unlock(void);

#ifdef __cplusplus
}
#endif

#endif
