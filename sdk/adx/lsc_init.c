// LSC initialization and shutdown

#include <cri_lsc.h>
#include <string.h>
#include "adx/lsc.h"
#include "adx/sj.h"
#include "adx/lsc_init/text.inc"

const char *const volatile lsc_build = LSC_BUILD_TEXT;

char lsc_obj_mark[] = LSC_OBJ_MARK_TEXT; // nothing reads it

int lsc_init_cnt = 0;

void LSC_Init(void)
{
    int state;
    // @hack redundant: a read of lsc_build, which nothing uses, and the
    // volatile that keeps it
    lsc_build;
    lsc_lock(&state);
    if (lsc_init_cnt == 0) {
        memset(lsc_obj, 0, sizeof(lsc_obj));
        LSC_EntryErrFunc(0, 0);
    }
    lsc_init_cnt++;
    lsc_unlock(&state);
}

void LSC_Finish(void)
{
    int i;
    if (--lsc_init_cnt == 0) {
        for (i = 0; i < LSC_OBJ_MAX; i++) {
            if (lsc_obj[i].used == 1) {
                LSC_Destroy(&lsc_obj[i]);
            }
        }
        memset(lsc_obj, 0, sizeof(lsc_obj));
        LSC_EntryErrFunc(0, 0);
    }
}
