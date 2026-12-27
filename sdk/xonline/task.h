// asynchronous calls return a pointer to the common header at the start of each
// task
#ifndef XONLINE_TASK_H
#define XONLINE_TASK_H

#include <xonline.h>

// __single_inheritance makes a pointer to a member of CXo one word. for a class
// declared without its body, it is larger by default
class __single_inheritance CXo;

// run the task as far as it can go now. it returns one of xonline.h's
// XONLINETASK_S_ codes, or another result that the task ended with
typedef HRESULT (CXo::*XoTaskContinue)(XONLINETASK_HANDLE task);
// free the resources the task holds. also free the task record if the start
// call created it
typedef void (CXo::*XoTaskClose)(XONLINETASK_HANDLE task);

// what an XONLINETASK_HANDLE points to
struct XONLINETASK_CONTEXT {
    XoTaskContinue continue_task;
    XoTaskClose close_task;
    void *event; // set whenever the task can go on, or null
};

// the first fields of a task that keeps its result, as the logon's does
struct XoResultTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
};

#endif
