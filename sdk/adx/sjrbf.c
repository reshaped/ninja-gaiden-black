// the data and free lines share one ring buffer

#include <sj.h>
#include <string.h>
#include "adx/sj.h"
#include "adx/sjrbf/text.inc"

#define MIN(a, b) ((a) < (b) ? (a) : (b))

// the calls in sjrbf_vtbl
void SJRBF_Destroy(SJ_OBJ *sj);
const void *SJRBF_GetUuid(SJ_OBJ *sj);
void SJRBF_EntryErrFunc(SJ_OBJ *sj, SjErrorFunc func, void *obj);
void SJRBF_Reset(SJ_OBJ *sj);
int SJRBF_GetNumData(SJ_OBJ *sj, int id);
void SJRBF_GetChunk(SJ_OBJ *sj, int id, int nbyte, SJCK *ck);
void SJRBF_PutChunk(SJ_OBJ *sj, int id, SJCK *ck);
void SJRBF_UngetChunk(SJ_OBJ *sj, int id, SJCK *ck);
int SJRBF_IsGetChunk(SJ_OBJ *sj, int id, int nbyte, int *rbyte);

// SJ's version and build, which nothing reads
const char sj_build_text[46] = {
#include "adx/sjrbf/sj_build_text.inc"
};

const char sjrbf_uuid[16] = {
#include "adx/sjrbf/sjrbf_uuid.inc"
};

SJ_IF sjrbf_vtbl = {
#include "adx/sjrbf/sjrbf_vtbl.inc"
};

int sjrbf_init_cnt = 0;

SJRBF_OBJ sjrbf_obj[SJRBF_OBJ_MAX];

static void sjrbf_error_default(void *obj, int ecode)
{
    sj_error(DEFAULT_ERROR_TEXT);
}

// @hack link: each joint type has its own copy, here sjrbf_error. one shared
// copy in adx/sj.h would change adxsjd_decode_prep
static void sjrbf_error(const char *code, const char *message)
{
    char text[64];
    strcpy(text, code);
    strcat(text, message);
    sj_error(text);
}

static void rbf_destroy(SJRBF_OBJ *rbf)
{
    if (rbf == 0) {
        sjrbf_error(DESTROY_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (rbf->used == 0) {
        sjrbf_error(DESTROY_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    memset(rbf, 0, sizeof(*rbf));
    // @hack redundant: the store to used, which the memset has cleared
    rbf->used = 0;
}

static const void *rbf_get_uuid(SJRBF_OBJ *rbf)
{
    if (rbf == 0) {
        sjrbf_error(GET_UUID_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_UUID_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return rbf->uuid;
}

static void rbf_entry_err_func(SJRBF_OBJ *rbf, SjErrorFunc func, void *obj)
{
    if (rbf == 0) {
        sjrbf_error(ENTRY_ERR_FUNC_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (rbf->used == 0) {
        sjrbf_error(ENTRY_ERR_FUNC_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    rbf->err_func = func;
    rbf->err_obj = obj;
}

static void rbf_reset(SJRBF_OBJ *rbf)
{
    if (rbf == 0) {
        sjrbf_error(RESET_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (rbf->used == 0) {
        sjrbf_error(RESET_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    rbf->ndata = 0;
    rbf->nfree = rbf->bsize;
    rbf->free_pos = 0;
    rbf->data_pos = 0;
    rbf->flow[SJ_LIN_FREE][SJRBF_FLOW_GET] = 0;
    rbf->flow[SJ_LIN_FREE][SJRBF_FLOW_PUT] = 0;
    rbf->flow[SJ_LIN_DATA][SJRBF_FLOW_GET] = 0;
    rbf->flow[SJ_LIN_DATA][SJRBF_FLOW_PUT] = 0;
}

static int rbf_get_num_data(SJRBF_OBJ *rbf, int id)
{
    if (rbf == 0) {
        sjrbf_error(GET_NUM_DATA_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_NUM_DATA_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    if (id == SJ_LIN_DATA) {
        return rbf->ndata;
    }
    if (id == SJ_LIN_FREE) {
        return rbf->nfree;
    }
    if (rbf->err_func != 0) {
        rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
    }
    return 0;
}

static void rbf_get_chunk(SJRBF_OBJ *rbf, int id, int nbyte, SJCK *ck)
{
    if (rbf == 0) {
        sjrbf_error(GET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (rbf->bsize == 0) {
        sjrbf_error(GET_CHUNK_ZERO_SIZE_CODE_TEXT, ZERO_SIZE_TEXT);
        return;
    }
    if (id == SJ_LIN_FREE) {
        ck->len = MIN(rbf->nfree, rbf->bsize + rbf->xsize - rbf->free_pos);
        ck->len = MIN(ck->len, nbyte);
        ck->data = rbf->buf + rbf->free_pos;
        rbf->free_pos = (rbf->free_pos + ck->len) % rbf->bsize;
        rbf->nfree -= ck->len;
        rbf->flow[SJ_LIN_FREE][SJRBF_FLOW_GET] += ck->len;
    } else if (id == SJ_LIN_DATA) {
        ck->len = MIN(rbf->ndata, rbf->bsize + rbf->xsize - rbf->data_pos);
        ck->len = MIN(ck->len, nbyte);
        ck->data = rbf->buf + rbf->data_pos;
        rbf->data_pos = (rbf->data_pos + ck->len) % rbf->bsize;
        rbf->ndata -= ck->len;
        rbf->flow[SJ_LIN_DATA][SJRBF_FLOW_GET] += ck->len;
    } else {
        ck->len = 0;
        ck->data = 0;
        if (rbf->err_func != 0) {
            rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
        }
    }
}

static void rbf_put_chunk(SJRBF_OBJ *rbf, int id, SJCK *ck)
{
    int start;
    int end;
    int len;
    if (rbf == 0) {
        sjrbf_error(PUT_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (rbf->used == 0) {
        sjrbf_error(PUT_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (ck->len <= 0 || ck->data == 0) {
        return;
    }
    if (id == SJ_LIN_DATA) {
        // data at the ring's start is copied past its end, and data past its
        // end to its start
        start = ck->data - rbf->buf;
        if (start < rbf->xsize) {
            len = MIN(ck->len, rbf->xsize - start);
            memcpy(rbf->buf + rbf->bsize + start, ck->data, len);
        }
        end = ck->data + ck->len - rbf->buf;
        if (end > rbf->bsize) {
            len = MIN(ck->len, end - rbf->bsize);
            // @bug logic: a chunk starting past the end of the ring lands at
            // offset 0, losing its offset within the wrapped region
            memcpy(rbf->buf, rbf->buf + end - len, len);
        }
        rbf->ndata += ck->len;
        rbf->flow[SJ_LIN_DATA][SJRBF_FLOW_PUT] += ck->len;
    } else if (id == SJ_LIN_FREE) {
        rbf->nfree += ck->len;
        rbf->flow[SJ_LIN_FREE][SJRBF_FLOW_PUT] += ck->len;
    } else {
        ck->len = 0;
        ck->data = 0;
        if (rbf->err_func != 0) {
            rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
        }
    }
}

static void rbf_unget_chunk(SJRBF_OBJ *rbf, int id, SJCK *ck)
{
    int front;
    int start;
    if (rbf == 0) {
        sjrbf_error(UNGET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (rbf->used == 0) {
        sjrbf_error(UNGET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (rbf->bsize == 0) {
        sjrbf_error(UNGET_CHUNK_ZERO_SIZE_CODE_TEXT, ZERO_SIZE_TEXT);
        return;
    }
    if (ck->len <= 0 || ck->data == 0) {
        return;
    }
    if (id == SJ_LIN_FREE) {
        front = (rbf->free_pos - ck->len + rbf->bsize) % rbf->bsize;
        start = (ck->data - rbf->buf) % rbf->bsize;
        if (front == start) {
            rbf->free_pos = front;
            rbf->nfree += ck->len;
        } else if (rbf->err_func != 0) {
            rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
        }
        // @bug logic: even a rejected chunk decreases the outstanding byte
        // count. the data line has the same accounting error
        rbf->flow[SJ_LIN_FREE][SJRBF_FLOW_GET] -= ck->len;
    } else if (id == SJ_LIN_DATA) {
        front = (rbf->data_pos - ck->len + rbf->bsize) % rbf->bsize;
        start = (ck->data - rbf->buf) % rbf->bsize;
        if (front == start) {
            rbf->data_pos = front;
            rbf->ndata += ck->len;
        } else if (rbf->err_func != 0) {
            rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
        }
        rbf->flow[SJ_LIN_DATA][SJRBF_FLOW_GET] -= ck->len;
    } else {
        ck->len = 0;
        ck->data = 0;
        if (rbf->err_func != 0) {
            rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
        }
    }
}

static int rbf_is_get_chunk(SJRBF_OBJ *rbf, int id, int nbyte, int *rbyte)
{
    int len;
    if (rbf == 0) {
        sjrbf_error(IS_GET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(IS_GET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    if (id == SJ_LIN_FREE) {
        len = MIN(rbf->nfree, rbf->bsize + rbf->xsize - rbf->free_pos);
        len = MIN(len, nbyte);
    } else if (id == SJ_LIN_DATA) {
        len = MIN(rbf->ndata, rbf->bsize + rbf->xsize - rbf->data_pos);
        len = MIN(len, nbyte);
    } else {
        len = 0;
        if (rbf->err_func != 0) {
            rbf->err_func(rbf->err_obj, SJ_ERR_PRM);
        }
    }
    *rbyte = len;
    return len == nbyte;
}

void SJRBF_Init(void)
{
    sj_init();
    sj_lock();
    if (sjrbf_init_cnt == 0) {
        memset(sjrbf_obj, 0, sizeof(sjrbf_obj));
    }
    sjrbf_init_cnt++;
    sj_unlock();
}

void SJRBF_Finish(void)
{
    sj_lock();
    sjrbf_init_cnt--;
    if (sjrbf_init_cnt == 0) {
        memset(sjrbf_obj, 0, sizeof(sjrbf_obj));
    }
    sj_unlock();
    sj_finish();
}

static SJRBF_OBJ *rbf_create(unsigned char *buf, int bsize, int xsize)
{
    SJRBF_OBJ *rbf;
    int i;
    for (i = 0; i < SJRBF_OBJ_MAX; i++) {
        if (sjrbf_obj[i].used == 0) {
            break;
        }
    }
    if (i == SJRBF_OBJ_MAX) {
        return 0;
    }
    rbf = &sjrbf_obj[i];
    rbf->used = 1;
    rbf->sj.vtbl = &sjrbf_vtbl;
    rbf->buf = buf;
    rbf->bsize = bsize;
    rbf->xsize = xsize;
    rbf->uuid = sjrbf_uuid;
    rbf->err_func = sjrbf_error_default;
    rbf->err_obj = rbf;
    rbf_reset(rbf);
    return rbf;
}

static unsigned char *rbf_get_buf_ptr(SJRBF_OBJ *rbf)
{
    if (rbf == 0) {
        sjrbf_error(GET_BUF_PTR_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_BUF_PTR_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return rbf->buf;
}

static int rbf_get_buf_size(SJRBF_OBJ *rbf)
{
    if (rbf == 0) {
        sjrbf_error(GET_BUF_SIZE_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_BUF_SIZE_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return rbf->bsize;
}

static int rbf_get_xtr_size(SJRBF_OBJ *rbf)
{
    if (rbf == 0) {
        sjrbf_error(GET_XTR_SIZE_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_XTR_SIZE_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return rbf->xsize;
}

static int rbf_get_flow_cnt(SJRBF_OBJ *rbf, int id, int type)
{
    if (rbf == 0) {
        sjrbf_error(GET_FLOW_CNT_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (rbf->used == 0) {
        sjrbf_error(GET_FLOW_CNT_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return rbf->flow[id][type];
}

void SJRBF_Destroy(SJ_OBJ *sj)
{
    sj_lock();
    rbf_destroy((SJRBF_OBJ *)sj);
    sj_unlock();
}

const void *SJRBF_GetUuid(SJ_OBJ *sj)
{
    const void *uuid;
    sj_lock();
    uuid = rbf_get_uuid((SJRBF_OBJ *)sj);
    sj_unlock();
    return uuid;
}

void SJRBF_EntryErrFunc(SJ_OBJ *sj, SjErrorFunc func, void *obj)
{
    sj_lock();
    rbf_entry_err_func((SJRBF_OBJ *)sj, func, obj);
    sj_unlock();
}

void SJRBF_Reset(SJ_OBJ *sj)
{
    sj_lock();
    rbf_reset((SJRBF_OBJ *)sj);
    sj_unlock();
}

int SJRBF_GetNumData(SJ_OBJ *sj, int id)
{
    int nbyte;
    sj_lock();
    nbyte = rbf_get_num_data((SJRBF_OBJ *)sj, id);
    sj_unlock();
    return nbyte;
}

void SJRBF_GetChunk(SJ_OBJ *sj, int id, int nbyte, SJCK *ck)
{
    sj_lock();
    rbf_get_chunk((SJRBF_OBJ *)sj, id, nbyte, ck);
    sj_unlock();
}

void SJRBF_PutChunk(SJ_OBJ *sj, int id, SJCK *ck)
{
    sj_lock();
    rbf_put_chunk((SJRBF_OBJ *)sj, id, ck);
    sj_unlock();
}

void SJRBF_UngetChunk(SJ_OBJ *sj, int id, SJCK *ck)
{
    sj_lock();
    rbf_unget_chunk((SJRBF_OBJ *)sj, id, ck);
    sj_unlock();
}

int SJRBF_IsGetChunk(SJ_OBJ *sj, int id, int nbyte, int *rbyte)
{
    int whole;
    sj_lock();
    whole = rbf_is_get_chunk((SJRBF_OBJ *)sj, id, nbyte, rbyte);
    sj_unlock();
    return whole;
}

unsigned char *SJRBF_GetBufPtr(SJ_OBJ *sj)
{
    unsigned char *buf;
    sj_lock();
    buf = rbf_get_buf_ptr((SJRBF_OBJ *)sj);
    sj_unlock();
    return buf;
}

int SJRBF_GetBufSize(SJ_OBJ *sj)
{
    int bsize;
    sj_lock();
    bsize = rbf_get_buf_size((SJRBF_OBJ *)sj);
    sj_unlock();
    return bsize;
}

int SJRBF_GetXtrSize(SJ_OBJ *sj)
{
    int xsize;
    sj_lock();
    xsize = rbf_get_xtr_size((SJRBF_OBJ *)sj);
    sj_unlock();
    return xsize;
}

int SJRBF_GetFlowCnt(SJ_OBJ *sj, int id, int type)
{
    int count;
    sj_lock();
    count = rbf_get_flow_cnt((SJRBF_OBJ *)sj, id, type);
    sj_unlock();
    return count;
}

SJ_OBJ *SJRBF_Create(unsigned char *buf, int bsize, int xsize)
{
    SJRBF_OBJ *rbf;
    sj_lock();
    rbf = rbf_create(buf, bsize, xsize);
    sj_unlock();
    return (SJ_OBJ *)rbf;
}
