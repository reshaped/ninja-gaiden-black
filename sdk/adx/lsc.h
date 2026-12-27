// internal LSC declarations. the game uses <cri_lsc.h>
#ifndef ADX_LSC_H
#define ADX_LSC_H

#include <cri_lsc.h>

#define LSC_ERR_MSG_LEN 256 // an error's text, with its terminator

// told that a controller has read its last file
typedef void (*LSC_STATFN)(void *obj1, void *obj2);

#ifdef __cplusplus
extern "C" {
#endif

// the controllers. a free one holds zeros
extern LSC_OBJ lsc_obj[LSC_OBJ_MAX];

// call the LSC_STATFN, if there is one. nothing sets one
void LSC_CallStatFunc(void);
// tell the error function of an error, formatted as printf does. the text must
// fit in LSC_ERR_MSG_LEN bytes, which nothing tests
void LSC_CallErrFunc(const char *format, ...);
// step a controller: take the queue's first file off once it is read, and start
// the stream on the next. the controller must have a stream. a file whose name
// has changed since it was queued is reported at each step, and holds up the
// queue
void lsc_ExecHndl(LSC_OBJ *lsc);

#ifdef __cplusplus
}
#endif

#endif
