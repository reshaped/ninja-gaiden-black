#include <winbase.h>
#include "file/install.h"
#include "system/task.h"

// signal the thread to stop. close its handle on exit. return whether the
// caller should keep waiting
static inline bool install_copy_stop_step(void)
{
    if (!install_copy_thread_handle) {
        return false;
    }
    if (install_copy_command != INSTALL_COPY_STOP) {
        install_copy_command = INSTALL_COPY_STOP;
        return true;
    }
    if (WaitForSingleObject(install_copy_thread_handle, 0) != WAIT_OBJECT_0) {
        return true;
    }
    // @bug logic: a thread that ended by itself leaves install_copy_command at
    // INSTALL_COPY_STOP. the next copy then stops at its first chunk, unless a
    // command is written before that. the steps delete its file and start over
    CloseHandle(install_copy_thread_handle);
    install_copy_thread_handle = 0;
    return false;
}

void install_copy_stop(void)
{
    while (install_copy_stop_step()) {
        task_leave(1);
    }
    install_copy_status = INSTALL_COPY_IDLE;
}
