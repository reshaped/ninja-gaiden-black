// internal ADXF declarations. the game uses <cri_adxf.h>
#ifndef ADX_ADXF_H
#define ADX_ADXF_H

#include <cri_adxf.h>

// each byte of a command history entry not yet written
#define ADXF_CMD_HSTRY_FILL 0xff
// adxf_ldptnw_ptid before any load, and after one refused for its arguments
#define ADXF_LDPTNW_NONE (-1)

#ifdef __cplusplus
extern "C" {
#endif

extern ADX_FS adxf_obj[ADXF_OBJ_MAX]; // a free handle holds zeros
extern ADXF_PTINFO *adxf_ptinfo[ADXF_PART_MAX]; // by partition, or null

// the command history, a ring. the next entry goes at adxf_hstry_no modulo
// ADXF_CMD_HSTRY_MAX
extern ADXF_CMD_HSTRY adxf_cmd_hstry[ADXF_CMD_HSTRY_MAX];
extern int adxf_hstry_no;
extern short adxf_cmd_ncall[ADXF_CMD_NUM_MAX]; // by ADXF_CMD_ number

// while it is 1, ADXF_ReadNw calls ADXF_Ocbi. nothing sets it
extern int adxf_ocbi_fg;

// the handle a partition's load reads, null once the load is done. a failed
// load may leave it set, even to a handle already closed
extern ADX_FS *adxf_ldptnw_hn;
// the partition being loaded, or last loaded, or ADXF_LDPTNW_NONE
extern int adxf_ldptnw_ptid;
extern int adxf_ldptnw_stat; // the load's ADXF_STAT_ state
extern int adxf_flno; // how many files' sizes the load has read

// called with a read's buffer as the read starts and as it ends, while
// adxf_ocbi_fg is 1. it does nothing
void ADXF_Ocbi(void *buf, int bsize);

#ifdef __cplusplus
}
#endif

#endif
