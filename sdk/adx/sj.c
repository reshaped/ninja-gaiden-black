// common stream joint operations. LSC, MWRNA and ADXENC share a lock

#include "adx/sj.h"
#include "adx/svm.h"

// cleared by the first sj_init and the last sj_finish
int unread_45ecc0 = 0;

// @hack type: volatile int, not plain int
volatile int sj_init_count = 0;

void sj_error(const char *msg)
{
    SVM_CallErr1(msg);
}

void sj_init(void)
{
    sj_init_count++;
    if (sj_init_count == 1) {
        unread_45ecc0 = 0;
    }
}

void sj_finish(void)
{
    if (--sj_init_count == 0) {
        unread_45ecc0 = 0;
    }
}

// the linker folds identical functions into one. Sofdec's SFLIB_LockCs and
// SFLIB_UnlockCs share these too
void sj_lock(void)
{
    SVM_Lock();
}

void lsc_lock(int *state)
{
    SVM_Lock();
}

void mwrna_lock(int *state)
{
    SVM_Lock();
}

void adxenc_lock(void)
{
    SVM_Lock();
}

void sj_unlock(void)
{
    SVM_Unlock();
}

void lsc_unlock(int *state)
{
    SVM_Unlock();
}

void mwrna_unlock(int *state)
{
    SVM_Unlock();
}

void adxenc_unlock(void)
{
    SVM_Unlock();
}
