// at each vertical blank one thread runs the vertical-blank servers under the
// SVM lock while another runs the file servers. the first thread wakes the idle
// worker, which runs its servers until they have no more work. see adx/svm.h
// for server types and <cri_adxt.h> for the public interface
#ifndef ADX_ADXM_H
#define ADX_ADXM_H

#include <cri_adxt.h>
#include <winbase.h>

// makes a thread as CreateThread does, and returns it, or null
typedef void *(*AdxmCreateThreadFunc)(void *attributes,
                                      unsigned long stack_size,
                                      LPTHREAD_START_ROUTINE start,
                                      void *parameter, unsigned long flags,
                                      unsigned long *id);

#ifdef __cplusplus
extern "C" {
#endif

// what ADXM_SetupThrd makes its threads with. set it first, since the set-up
// fails while it is null
extern AdxmCreateThreadFunc adxm_create_thread;

// return 1 while ADXM's threads are set up, and 0 otherwise. a shut-down after
// a set-up that failed makes it return 1. the next set-up then makes no
// threads, and brings it back to 0
int adxm_is_setup(void);
// run SVM_SVTYPE_MAIN's servers, or every type's while ADXM's threads aren't
// set up. it returns 0
int adxm_run_servers(void);
// wait for the next vertical blank
void adxm_wait_vsync(void);

#ifdef __cplusplus
}
#endif

#endif
