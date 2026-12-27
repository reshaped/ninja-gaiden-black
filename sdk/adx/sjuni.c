// SJUNI stores each line as a list of chunks. the game initializes and shuts
// down SJUNI without creating any joints

#include <sj.h>
#include <string.h>
#include "adx/sj.h"
#include "adx/sjuni/text.inc"

// calls in sjuni_vtbl. two behaviors differ from <sj.h>. when the joint runs
// out of nodes, PutChunk and UngetChunk drop the chunk and report SJ_ERR_PRM.
// IsGetChunk sets *rbyte to the full length of the first chunk in the line,
// which can exceed what GetChunk gives
void SJUNI_Destroy(SJ_OBJ *sj);
const void *SJUNI_GetUuid(SJ_OBJ *sj);
void SJUNI_EntryErrFunc(SJ_OBJ *sj, SjErrorFunc func, void *obj);
void SJUNI_Reset(SJ_OBJ *sj);
int SJUNI_GetNumData(SJ_OBJ *sj, int id);
void SJUNI_GetChunk(SJ_OBJ *sj, int id, int nbyte, SJCK *ck);
void SJUNI_PutChunk(SJ_OBJ *sj, int id, SJCK *ck);
void SJUNI_UngetChunk(SJ_OBJ *sj, int id, SJCK *ck);
int SJUNI_IsGetChunk(SJ_OBJ *sj, int id, int nbyte, int *rbyte);

static void sjuni_error(const char *code, const char *message);

static void uni_destroy(SJUNI_OBJ *uni)
{
    if (uni == 0) {
        sjuni_error(DESTROY_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (uni->used == 0) {
        sjuni_error(DESTROY_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    memset(uni, 0, sizeof(*uni));
    // @hack redundant: the store to used, which the memset has cleared
    uni->used = 0;
}

static const void *uni_get_uuid(SJUNI_OBJ *uni)
{
    if (uni == 0) {
        sjuni_error(GET_UUID_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (uni->used == 0) {
        sjuni_error(GET_UUID_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    return uni->uuid;
}

static void uni_entry_err_func(SJUNI_OBJ *uni, SjErrorFunc func, void *obj)
{
    if (uni == 0) {
        sjuni_error(ENTRY_ERR_FUNC_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (uni->used == 0) {
        sjuni_error(ENTRY_ERR_FUNC_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    uni->err_func = func;
    uni->err_obj = obj;
}

SJ_IF sjuni_vtbl = {
#include "adx/sjuni/sjuni_vtbl.inc"
};

int sjuni_init_cnt = 0;

SJUNI_OBJ sjuni_obj[SJUNI_OBJ_MAX];

// @hack link: each joint type has its own copy, here sjuni_error. one shared
// copy in adx/sj.h would change adxsjd_decode_prep
static void sjuni_error(const char *code, const char *message)
{
    char text[64];
    strcpy(text, code);
    strcat(text, message);
    sj_error(text);
}

static void uni_reset(SJUNI_OBJ *uni)
{
    SjuniNode *work;
    int i;
    if (uni == 0) {
        sjuni_error(RESET_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (uni->used == 0) {
        sjuni_error(RESET_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    work = uni->work;
    uni->pool = work;
    for (i = 0; i < uni->nnode - 1; i++) {
        work[i].next = &work[i + 1];
        work[i].ck.data = 0;
        work[i].ck.len = 0;
    }
    work[i].next = 0;
    work[i].ck.data = 0;
    work[i].ck.len = 0;
    for (i = 0; i < SJUNI_LIN_MAX; i++) {
        uni->line[i] = 0;
    }
}

static int uni_get_num_data(SJUNI_OBJ *uni, int id)
{
    SjuniNode *node;
    int nbyte;
    if (uni == 0) {
        sjuni_error(GET_NUM_DATA_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (uni->used == 0) {
        sjuni_error(GET_NUM_DATA_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    if (id < 0 || id >= SJUNI_LIN_MAX) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        return 0;
    }
    nbyte = 0;
    for (node = uni->line[id]; node != 0; node = node->next) {
        nbyte += node->ck.len;
    }
    return nbyte;
}

static void uni_get_chunk(SJUNI_OBJ *uni, int id, int nbyte, SJCK *ck)
{
    SjuniNode *node;
    SJCK front;
    SJCK rest;
    if (uni == 0) {
        sjuni_error(GET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (uni->used == 0) {
        sjuni_error(GET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (id < 0 || id >= SJUNI_LIN_MAX) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        ck->data = 0;
        ck->len = 0;
        return;
    }
    node = uni->line[id];
    if (node == 0) {
        ck->data = 0;
        ck->len = 0;
        return;
    }
    front = node->ck;
    if (front.len <= nbyte) {
        *ck = front;
        uni->line[id] = node->next;
        node->next = uni->pool;
        uni->pool = node;
        return;
    }
    if (uni->mode == SJUNI_MODE_JOIN) {
        SJ_SplitChunk(&front, nbyte, &front, &rest);
        *ck = front;
        node->ck = rest;
        return;
    }
    ck->data = 0;
    ck->len = 0;
}

static void uni_put_chunk(SJUNI_OBJ *uni, int id, SJCK *ck)
{
    SjuniNode **link;
    SjuniNode *last;
    SjuniNode *node;
    if (uni == 0) {
        sjuni_error(PUT_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (uni->used == 0) {
        sjuni_error(PUT_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (id < 0 || id >= SJUNI_LIN_MAX) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        return;
    }
    if (ck->len <= 0 || ck->data == 0) {
        return;
    }
    last = 0;
    for (link = &uni->line[id]; *link != 0; link = &(*link)->next) {
        last = *link;
    }
    if (uni->mode == SJUNI_MODE_JOIN && last != 0 &&
        last->ck.data + last->ck.len == ck->data) {
        last->ck.len += ck->len;
        return;
    }
    node = uni->pool;
    if (node == 0) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        return;
    }
    uni->pool = node->next;
    node->next = 0;
    node->ck = *ck;
    *link = node;
}

static void uni_unget_chunk(SJUNI_OBJ *uni, int id, SJCK *ck)
{
    SjuniNode *first;
    SjuniNode *node;
    if (uni == 0) {
        sjuni_error(UNGET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return;
    }
    if (uni->used == 0) {
        sjuni_error(UNGET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return;
    }
    if (id < 0 || id >= SJUNI_LIN_MAX) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        return;
    }
    if (ck->len <= 0 || ck->data == 0) {
        return;
    }
    first = uni->line[id];
    if (uni->mode == SJUNI_MODE_JOIN && first != 0 &&
        ck->data + ck->len == first->ck.data) {
        first->ck.data = ck->data;
        first->ck.len += ck->len;
        return;
    }
    node = uni->pool;
    if (node == 0) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        return;
    }
    uni->pool = node->next;
    // @hack redundant: the null in node->next, which is set again below
    node->next = 0;
    node->ck = *ck;
    node->next = uni->line[id];
    uni->line[id] = node;
}

static int uni_is_get_chunk(SJUNI_OBJ *uni, int id, int nbyte, int *rbyte)
{
    SjuniNode *node;
    SJCK front;
    if (uni == 0) {
        sjuni_error(IS_GET_CHUNK_NULL_CODE_TEXT, NULL_JOINT_TEXT);
        return 0;
    }
    if (uni->used == 0) {
        sjuni_error(IS_GET_CHUNK_UNUSED_CODE_TEXT, UNUSED_JOINT_TEXT);
        return 0;
    }
    *rbyte = 0;
    if (id < 0 || id >= SJUNI_LIN_MAX) {
        if (uni->err_func != 0) {
            uni->err_func(uni->err_obj, SJ_ERR_PRM);
        }
        return 0;
    }
    node = uni->line[id];
    if (node == 0) {
        return 0;
    }
    front = node->ck;
    *rbyte = front.len;
    if (uni->mode == SJUNI_MODE_JOIN) {
        return front.len >= nbyte;
    }
    return front.len == nbyte;
}

void SJUNI_Init(void)
{
    sj_init();
    sj_lock();
    if (sjuni_init_cnt == 0) {
        memset(sjuni_obj, 0, sizeof(sjuni_obj));
    }
    sjuni_init_cnt++;
    sj_unlock();
}

void SJUNI_Finish(void)
{
    sj_lock();
    if (--sjuni_init_cnt == 0) {
        memset(sjuni_obj, 0, sizeof(sjuni_obj));
    }
    sj_unlock();
    sj_finish();
}

void SJUNI_Destroy(SJ_OBJ *sj)
{
    sj_lock();
    uni_destroy((SJUNI_OBJ *)sj);
    sj_unlock();
}

const void *SJUNI_GetUuid(SJ_OBJ *sj)
{
    const void *uuid;
    sj_lock();
    uuid = uni_get_uuid((SJUNI_OBJ *)sj);
    sj_unlock();
    return uuid;
}

void SJUNI_EntryErrFunc(SJ_OBJ *sj, SjErrorFunc func, void *obj)
{
    sj_lock();
    uni_entry_err_func((SJUNI_OBJ *)sj, func, obj);
    sj_unlock();
}

void SJUNI_Reset(SJ_OBJ *sj)
{
    sj_lock();
    uni_reset((SJUNI_OBJ *)sj);
    sj_unlock();
}

int SJUNI_GetNumData(SJ_OBJ *sj, int id)
{
    int nbyte;
    sj_lock();
    nbyte = uni_get_num_data((SJUNI_OBJ *)sj, id);
    sj_unlock();
    return nbyte;
}

void SJUNI_GetChunk(SJ_OBJ *sj, int id, int nbyte, SJCK *ck)
{
    sj_lock();
    uni_get_chunk((SJUNI_OBJ *)sj, id, nbyte, ck);
    sj_unlock();
}

void SJUNI_PutChunk(SJ_OBJ *sj, int id, SJCK *ck)
{
    sj_lock();
    uni_put_chunk((SJUNI_OBJ *)sj, id, ck);
    sj_unlock();
}

void SJUNI_UngetChunk(SJ_OBJ *sj, int id, SJCK *ck)
{
    sj_lock();
    uni_unget_chunk((SJUNI_OBJ *)sj, id, ck);
    sj_unlock();
}

int SJUNI_IsGetChunk(SJ_OBJ *sj, int id, int nbyte, int *rbyte)
{
    int whole;
    sj_lock();
    whole = uni_is_get_chunk((SJUNI_OBJ *)sj, id, nbyte, rbyte);
    sj_unlock();
    return whole;
}
