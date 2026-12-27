// ADXT runs LSC on the main server. the file server visits CVFS, ADXSTM, ADXF,
// ADXSTM and CVFS in order. ADXSTM also runs it while waiting for a read

#include <cri_adxf.h>
#include <cri_lsc.h>
#include "adx/adx_crs.h"
#include "adx/adxstm.h"
#include "adx/adxt.h"
#include "adx/sj.h"

int adxt_fssvr_stat = ADXT_FSSVR_IDLE;

void adxt_exec_lsc_svr(void)
{
    ADXCRS_Lock();
    LSC_ExecServer();
    ADXCRS_Unlock();
}

void adxt_ExecFsSvr(void)
{
    sj_lock();
    if (adxt_fssvr_stat != ADXT_FSSVR_IDLE) {
        sj_unlock();
        return;
    }
    adxt_fssvr_stat = ADXT_FSSVR_CLAIMED;
    sj_unlock();
    adxt_fssvr_stat = ADXT_FSSVR_CVFS;
    adxstm_exec_cvfs_server();
    adxt_fssvr_stat = ADXT_FSSVR_ADXSTM;
    ADXSTM_ExecServer();
    adxt_fssvr_stat = ADXT_FSSVR_ADXF;
    ADXF_ExecServer();
    adxt_fssvr_stat = ADXT_FSSVR_ADXSTM_AGAIN;
    ADXSTM_ExecServer();
    adxt_fssvr_stat = ADXT_FSSVR_CVFS_AGAIN;
    adxstm_exec_cvfs_server();
    adxt_fssvr_stat = ADXT_FSSVR_IDLE;
}

void ADXT_ExecFsSvr(void)
{
    ADXCRS_Lock();
    adxt_ExecFsSvr();
    ADXCRS_Unlock();
}
