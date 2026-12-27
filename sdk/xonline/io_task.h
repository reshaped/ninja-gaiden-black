// closing a task frees it through CXo::mem_free and leaves the underlying file
// or socket open. tasks embedded in another record must never be closed
// separately
#ifndef XONLINE_IO_TASK_H
#define XONLINE_IO_TASK_H

#include <winbase.h>
#include <winsockx.h>
#include "xonline/task.h"

// asynchronous transfer of length bytes at the file offset in overlapped
struct XoFileTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    void *buffer;
    DWORD length;
    DWORD transferred; // bytes transferred on completion
    void *file;
    OVERLAPPED overlapped;
};

// each continuation polls the pending send, receive or connection
struct XoSocketTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    SOCKET socket;
    WSABUF *buffers;
    DWORD count; // number of buffers
    DWORD transferred; // bytes transferred on completion
    DWORD flags; // for WSASend or WSARecv, then what the transfer reports
    WSAOVERLAPPED overlapped;
};

#endif
