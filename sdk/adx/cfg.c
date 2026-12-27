// CFG generates ADX headers by encoding silence with ADXENC

#include <cri_adxt.h>
#include <sj.h>
#include <string.h>
#include "adx/adxenc.h"
#include "adx/cfg.h"

typedef struct CfgValue {
    char name[CFG_NAME_LEN];
    int value;
} CfgValue;

int cfg_init_cnt = 0;

int cfg_nvalue = 0; // the values at cfg_values. nothing sets either
CfgValue *cfg_values = 0;

// the silence, 16 samples for each channel
unsigned char cfg_slnt_left[32];
unsigned char cfg_slnt_right[32];
// ring buffer for the ADXENC header
unsigned char cfg_hdr_buf[0x400];

void CFG_Init(void)
{
    cfg_init_cnt++;
}

void CFG_Finish(void)
{
    cfg_init_cnt--;
}

void CFG_PutAdxHeader(ADX_TALK *adxt, int nch, int sfreq, int total)
{
    SJ_OBJ *sjo;
    SJ_OBJ *sji[ADXENC_MAX_NCH];
    SJ_OBJ *sj;
    Adxenc *enc;
    SJCK hdr;
    SJCK room;
    ADXENC_Init();
    sjo = SJRBF_Create(cfg_hdr_buf, sizeof(cfg_hdr_buf), 0);
    sji[0] = SJMEM_Create(cfg_slnt_left, sizeof(cfg_slnt_left));
    sji[1] = SJMEM_Create(cfg_slnt_right, sizeof(cfg_slnt_right));
    sj = adxt->sji;
    enc = ADXENC_Create(ADXENC_MAX_NCH, sji, sjo);
    ADXENC_SetFormat(enc, nch, sfreq, total);
    ADXENC_Start(enc);
    // one step writes the whole header, or nothing
    ADXENC_ExecServer();
    sjo->vtbl->GetChunk(sjo, SJ_LIN_DATA, sizeof(cfg_hdr_buf), &hdr);
    if (hdr.len == 0) {
        for (;;)
            ;
    }
    sj->vtbl->GetChunk(sj, SJ_LIN_FREE, hdr.len, &room);
    if (room.len < hdr.len) {
        for (;;)
            ;
    }
    memcpy(room.data, hdr.data, hdr.len);
    sjo->vtbl->PutChunk(sjo, SJ_LIN_FREE, &hdr);
    sj->vtbl->PutChunk(sj, SJ_LIN_DATA, &room);
    ADXENC_TermSupply(enc);
    ADXENC_Destroy(enc);
    sjo->vtbl->Destroy(sjo);
    sji[1]->vtbl->Destroy(sji[1]);
    sji[0]->vtbl->Destroy(sji[0]);
    ADXENC_Finish();
}

// the entry of name, or null when there is none
static CfgValue *cfg_find(const char *name)
{
    CfgValue *value;
    int i;
    if (*name == '\0') {
        return 0;
    }
    value = cfg_values;
    for (i = 0; i < cfg_nvalue; i++, value++) {
        if (strncmp(value->name, name, CFG_NAME_LEN) == 0) {
            return value;
        }
    }
    return 0;
}

int CFG_GetValue(const char *name, int *value)
{
    CfgValue *found;
    if (cfg_values == 0) {
        return CFG_ERR_NO_TABLE;
    }
    found = cfg_find(name);
    if (found == 0) {
        return CFG_ERR_NOT_FOUND;
    }
    *value = found->value;
    return 0;
}
