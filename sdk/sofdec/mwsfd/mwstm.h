// MWSTM uses ADXSTM to read a file range into a stream joint
#ifndef SOFDEC_MWSFD_MWSTM_H
#define SOFDEC_MWSFD_MWSTM_H
#include <sj.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ADXSTM_OBJ;

// make a stopped stream with no file, which reads into sj. it returns null when
// every stream of ADXSTM_POOL_RT is in use
struct ADXSTM_OBJ *MWSTM_Create(SJ_OBJ *sj);
void MWSTM_Destroy(struct ADXSTM_OBJ *stm);
// stop the stream and select a range in the named file. offset is the first
// sector and sectors is the count, or ADXSTM_SCT_ALL for the rest of the file.
// directory is the CVFS directory record or null. keep name valid until the
// next MWSTM_SetFileRange or MWSTM_Destroy
void MWSTM_SetFileRange(struct ADXSTM_OBJ *stm, const char *name,
                        void *directory, int offset, int sectors);
// have the stream start a read whenever its SJ holds fewer than buffer_min
// bytes, for up to read_max bytes. a null stm is ignored
void MWSTM_SetBufSize(struct ADXSTM_OBJ *stm, int buffer_min, int read_max);
// start reading and return 1. wait until MWSTM_GetStat no longer returns
// ADXSTM_STAT_READING before calling. starting sooner drops the pending read
// without returning its space to the SJ
int MWSTM_ReqStart(struct ADXSTM_OBJ *stm);
// stop reading, and have the file closed
void MWSTM_ReqStop(struct ADXSTM_OBJ *stm);
int MWSTM_GetStat(struct ADXSTM_OBJ *stm); // an ADXSTM_STAT_
int MWSTM_IsFsStatErr(struct ADXSTM_OBJ *stm); // 1 for ADXSTM_STAT_ERROR

#ifdef __cplusplus
}
#endif

#endif
