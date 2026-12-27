// WXCI uses the SVM lock but drops it around waits and file system calls

#include <winbase.h>
#include "adx/svm.h"
#include "adx/wxci.h"
#include "adx/wxci_lock/text.inc"

static int wxci_thread_is_time_critical(void)
{
    if (GetThreadPriority(GetCurrentThread()) ==
        THREAD_PRIORITY_TIME_CRITICAL) {
        return 1;
    }
    return 0;
}

int wxci_test_and_set(int *flag)
{
    return SVM_TestAndSet(flag);
}

int wxci_unlock_while_time_critical(void)
{
    int count = 0;
    // @bug logic: the loop never lowers thread priority. a time-critical
    // thread keeps unlocking and reporting errors after it runs out of locks
    while (wxci_thread_is_time_critical()) {
        SVM_Unlock();
        count++;
        wxci_error(0, FORCE_UNLOCKED_TEXT);
    }
    return count;
}

void wxci_lock_again(int count)
{
    int i;
    for (i = 0; i < count; i++) {
        SVM_Lock();
    }
}
