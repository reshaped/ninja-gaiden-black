// ADXF startup and shutdown

#include <cri_adxf.h>
#include <string.h>
#include "adx/adxf.h"

// two strings separated by a null byte. the ADXF version and build time
// come first, followed by the compiler and SDK
const char adxf_build_text[73] = {
#include "adx/adxf_init/adxf_build_text.inc"
};

// adxf_build_text once ADXF_Init has run, and null before. nothing reads it
const char *adxf_build = 0;

// the ADXF_Init calls that no ADXF_Finish has answered
int adxf_init_cnt = 0;

void ADXF_Ocbi(void *buf, int bsize)
{
}

void ADXF_Init(void)
{
    adxf_build = adxf_build_text;
    if (adxf_init_cnt == 0) {
        memset(adxf_obj, 0, sizeof(adxf_obj));
        memset(adxf_ptinfo, 0, sizeof(adxf_ptinfo));
        memset(adxf_cmd_hstry, ADXF_CMD_HSTRY_FILL, sizeof(adxf_cmd_hstry));
        memset(adxf_cmd_ncall, 0, sizeof(adxf_cmd_ncall));
        adxf_hstry_no = 0;
        adxf_ocbi_fg = 0;
        adxf_flno = 0;
        adxf_ldptnw_hn = 0;
        adxf_ldptnw_ptid = ADXF_LDPTNW_NONE;
        adxf_ldptnw_stat = ADXF_STAT_STOP;
    }
    adxf_init_cnt++;
}

void ADXF_Finish(void)
{
    if (--adxf_init_cnt == 0) {
        ADXF_CloseAll();
        adxf_ldptnw_hn = 0;
        adxf_flno = 0;
        adxf_ocbi_fg = 0;
        adxf_hstry_no = 0;
        memset(adxf_cmd_ncall, 0, sizeof(adxf_cmd_ncall));
        memset(adxf_cmd_hstry, ADXF_CMD_HSTRY_FILL, sizeof(adxf_cmd_hstry));
        memset(adxf_ptinfo, 0, sizeof(adxf_ptinfo));
        memset(adxf_obj, 0, sizeof(adxf_obj));
        adxf_ldptnw_stat = ADXF_STAT_STOP;
        adxf_ldptnw_ptid = ADXF_LDPTNW_NONE;
    }
}
