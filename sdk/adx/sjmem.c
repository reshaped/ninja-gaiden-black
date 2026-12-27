// SJMEM exposes the entire memory range as data on creation. returning chunks
// does not reclaim space

#include <sj.h>
#include <stdlib.h>
#include <string.h>
#include "adx/sj.h"
#include "adx/sjmem/text.inc"

// the calls in sjmem_vtbl
void SJMEM_Destroy(SJ_OBJ *sj);
const void *SJMEM_GetUuid(SJ_OBJ *sj);
void SJMEM_EntryErrFunc(SJ_OBJ *sj, SjErrorFunc func, void *obj);
void SJMEM_Reset(SJ_OBJ *sj);
int SJMEM_GetNumData(SJ_OBJ *sj, int id);
void SJMEM_GetChunk(SJ_OBJ *sj, int id, int nbyte, SJCK *ck);
void SJMEM_PutChunk(SJ_OBJ *sj, int id, SJCK *ck);
void SJMEM_UngetChunk(SJ_OBJ *sj, int id, SJCK *ck);
int SJMEM_IsGetChunk(SJ_OBJ *sj, int id, int nbyte, int *rbyte);

const char sjmem_uuid[16] = {
#include "adx/sjmem/sjmem_uuid.inc"
};

SJ_IF sjmem_vtbl = {
#include "adx/sjmem/sjmem_vtbl.inc"
};

int sjmem_init_cnt = 0;

SJMEM_OBJ sjmem_obj[SJMEM_OBJ_MAX];

static void sjmem_error(const char *code, const char *message);

static const void *mem_get_uuid(SJMEM_OBJ *mem)
{
    if (mem == 0) {
        sjmem_error(GET_UUID_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (mem->used == 0) {
        sjmem_error(GET_UUID_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return mem->uuid;
}

static void mem_entry_err_func(SJMEM_OBJ *mem, SjErrorFunc func, void *obj)
{
    if (mem == 0) {
        sjmem_error(ENTRY_ERR_FUNC_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (mem->used == 0) {
        sjmem_error(ENTRY_ERR_FUNC_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    mem->err_func = func;
    mem->err_obj = obj;
}

static void mem_reset(SJMEM_OBJ *mem)
{
    if (mem == 0) {
        sjmem_error(RESET_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (mem->used == 0) {
        sjmem_error(RESET_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    mem->ndata = mem->bsize;
    mem->data_pos = 0;
}

static int mem_get_buf_size(SJMEM_OBJ *mem)
{
    if (mem == 0) {
        sjmem_error(GET_BUF_SIZE_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (mem->used == 0) {
        sjmem_error(GET_BUF_SIZE_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return mem->bsize;
}

static void sjmem_error_default(void *obj, int ecode)
{
    sj_error(DEFAULT_ERROR_TEXT);
}

// @hack link: each joint type has its own copy, here sjmem_error. one shared
// copy in adx/sj.h would change adxsjd_decode_prep
static void sjmem_error(const char *code, const char *message)
{
    char text[64];
    strcpy(text, code);
    strcat(text, message);
    sj_error(text);
}

static void mem_destroy(SJMEM_OBJ *mem)
{
    if (mem == 0) {
        sjmem_error(DESTROY_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (mem->used == 0) {
        sjmem_error(DESTROY_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    memset(mem, 0, sizeof(*mem));
    // @hack redundant: the store to used, which the memset has cleared
    mem->used = 0;
}

static int mem_get_num_data(SJMEM_OBJ *mem, int id)
{
    if (mem == 0) {
        sjmem_error(GET_NUM_DATA_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (mem->used == 0) {
        sjmem_error(GET_NUM_DATA_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    if (id == SJ_LIN_DATA) {
        return mem->ndata;
    }
    if (id == SJ_LIN_FREE) {
        return 0;
    }
    if (mem->err_func != 0) {
        mem->err_func(mem->err_obj, SJ_ERR_PRM);
    }
    return 0;
}

static void mem_get_chunk(SJMEM_OBJ *mem, int id, int nbyte, SJCK *ck)
{
    if (mem == 0) {
        sjmem_error(GET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (mem->used == 0) {
        sjmem_error(GET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (id == SJ_LIN_FREE) {
        ck->len = 0;
        ck->data = 0;
    } else if (id == SJ_LIN_DATA) {
        ck->len = min(mem->ndata, nbyte);
        ck->data = mem->buf + mem->data_pos;
        mem->data_pos += ck->len;
        mem->ndata -= ck->len;
    } else {
        ck->len = 0;
        ck->data = 0;
        if (mem->err_func != 0) {
            mem->err_func(mem->err_obj, SJ_ERR_PRM);
        }
    }
}

static void mem_put_chunk(SJMEM_OBJ *mem, int id, SJCK *ck)
{
    if (mem == 0) {
        sjmem_error(PUT_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (mem->used == 0) {
        sjmem_error(PUT_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (ck->len <= 0 || ck->data == 0) {
        return;
    }
    if (id != SJ_LIN_FREE && id != SJ_LIN_DATA) {
        ck->len = 0;
        ck->data = 0;
        if (mem->err_func != 0) {
            mem->err_func(mem->err_obj, SJ_ERR_PRM);
        }
    }
}

static void mem_unget_chunk(SJMEM_OBJ *mem, int id, SJCK *ck)
{
    int front;
    if (mem == 0) {
        sjmem_error(UNGET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (mem->used == 0) {
        sjmem_error(UNGET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (ck->len <= 0 || ck->data == 0) {
        return;
    }
    if (id == SJ_LIN_FREE) {
        if (mem->err_func != 0) {
            mem->err_func(mem->err_obj, SJ_ERR_PRM);
        }
    } else if (id == SJ_LIN_DATA) {
        front = mem->data_pos - ck->len;
        mem->data_pos = front > 0 ? front : 0;
        mem->ndata = min(mem->bsize, mem->ndata + ck->len);
        if (mem->data_pos != ck->data - mem->buf && mem->err_func != 0) {
            mem->err_func(mem->err_obj, SJ_ERR_PRM);
        }
    } else {
        ck->len = 0;
        ck->data = 0;
        if (mem->err_func != 0) {
            mem->err_func(mem->err_obj, SJ_ERR_PRM);
        }
    }
}

static int mem_is_get_chunk(SJMEM_OBJ *mem, int id, int nbyte, int *rbyte)
{
    int len;
    if (mem == 0) {
        sjmem_error(IS_GET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (mem->used == 0) {
        sjmem_error(IS_GET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    if (id == SJ_LIN_FREE) {
        len = 0;
    } else if (id == SJ_LIN_DATA) {
        len = min(mem->ndata, nbyte);
    } else {
        len = 0;
        if (mem->err_func != 0) {
            mem->err_func(mem->err_obj, SJ_ERR_PRM);
        }
    }
    *rbyte = len;
    return len == nbyte;
}

void SJMEM_Init(void)
{
    sj_init();
    sj_lock();
    if (sjmem_init_cnt == 0) {
        memset(sjmem_obj, 0, sizeof(sjmem_obj));
    }
    sjmem_init_cnt++;
    sj_unlock();
}

void SJMEM_Finish(void)
{
    sj_lock();
    if (--sjmem_init_cnt == 0) {
        memset(sjmem_obj, 0, sizeof(sjmem_obj));
    }
    sj_unlock();
    sj_finish();
}

static SJMEM_OBJ *mem_create(unsigned char *data, int bsize)
{
    SJMEM_OBJ *mem;
    int i;
    for (i = 0; i < SJMEM_OBJ_MAX; i++) {
        if (sjmem_obj[i].used == 0) {
            break;
        }
    }
    if (i == SJMEM_OBJ_MAX) {
        return 0;
    }
    mem = &sjmem_obj[i];
    mem->used = 1;
    mem->sj.vtbl = &sjmem_vtbl;
    mem->buf = data;
    mem->bsize = bsize;
    mem->uuid = sjmem_uuid;
    mem->err_func = sjmem_error_default;
    mem->err_obj = mem;
    mem_reset(mem);
    return mem;
}

void SJMEM_Destroy(SJ_OBJ *sj)
{
    sj_lock();
    mem_destroy((SJMEM_OBJ *)sj);
    sj_unlock();
}

const void *SJMEM_GetUuid(SJ_OBJ *sj)
{
    const void *uuid;
    sj_lock();
    uuid = mem_get_uuid((SJMEM_OBJ *)sj);
    sj_unlock();
    return uuid;
}

void SJMEM_EntryErrFunc(SJ_OBJ *sj, SjErrorFunc func, void *obj)
{
    sj_lock();
    mem_entry_err_func((SJMEM_OBJ *)sj, func, obj);
    sj_unlock();
}

void SJMEM_Reset(SJ_OBJ *sj)
{
    sj_lock();
    mem_reset((SJMEM_OBJ *)sj);
    sj_unlock();
}

int SJMEM_GetNumData(SJ_OBJ *sj, int id)
{
    int nbyte;
    sj_lock();
    nbyte = mem_get_num_data((SJMEM_OBJ *)sj, id);
    sj_unlock();
    return nbyte;
}

void SJMEM_GetChunk(SJ_OBJ *sj, int id, int nbyte, SJCK *ck)
{
    sj_lock();
    mem_get_chunk((SJMEM_OBJ *)sj, id, nbyte, ck);
    sj_unlock();
}

void SJMEM_PutChunk(SJ_OBJ *sj, int id, SJCK *ck)
{
    sj_lock();
    mem_put_chunk((SJMEM_OBJ *)sj, id, ck);
    sj_unlock();
}

void SJMEM_UngetChunk(SJ_OBJ *sj, int id, SJCK *ck)
{
    sj_lock();
    mem_unget_chunk((SJMEM_OBJ *)sj, id, ck);
    sj_unlock();
}

int SJMEM_IsGetChunk(SJ_OBJ *sj, int id, int nbyte, int *rbyte)
{
    int whole;
    sj_lock();
    whole = mem_is_get_chunk((SJMEM_OBJ *)sj, id, nbyte, rbyte);
    sj_unlock();
    return whole;
}

int SJMEM_GetBufSize(SJ_OBJ *sj)
{
    int bsize;
    sj_lock();
    bsize = mem_get_buf_size((SJMEM_OBJ *)sj);
    sj_unlock();
    return bsize;
}

SJ_OBJ *SJMEM_Create(unsigned char *data, int bsize)
{
    SJMEM_OBJ *mem;
    sj_lock();
    mem = mem_create(data, bsize);
    sj_unlock();
    return (SJ_OBJ *)mem;
}
