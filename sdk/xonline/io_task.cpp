// asynchronous file and socket I/O tasks

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/io_task.h"
#include "xonline/section.h"
#include "xonline/task.h"

HRESULT CXo::file_task_continue(XONLINETASK_HANDLE handle)
{
    XoFileTask *task = (XoFileTask *)handle;
    if (!GetOverlappedResult(task->file, &task->overlapped, &task->transferred,
                             FALSE)) {
        DWORD error = GetLastError();
        if (error == ERROR_IO_PENDING || error == ERROR_IO_INCOMPLETE) {
            task->result = XONLINETASK_S_RUNNING;
        } else {
            task->result = HRESULT_FROM_WIN32(error);
        }
    } else {
        task->result = XONLINETASK_S_SUCCESS;
    }
    return task->result;
}

#define FILE_TASK_TAG 0x8002

void CXo::file_task_close(XONLINETASK_HANDLE task)
{
    mem_free(task, FILE_TASK_TAG);
}

HRESULT CXo::file_task_start(XoFileTask *task, BOOL read)
{
    HRESULT hr = S_OK;
    BOOL done;
    if (read) {
        done = ReadFile(task->file, task->buffer, task->length, 0,
                        &task->overlapped);
    } else {
        done = WriteFile(task->file, task->buffer, task->length, 0,
                         &task->overlapped);
    }
    if (task->context.event != 0) {
        SetEvent(task->context.event);
    }
    if (!done) {
        DWORD error = GetLastError();
        if (error != ERROR_IO_PENDING) {
            hr = HRESULT_FROM_WIN32(error);
        }
    }
    return hr;
}

void CXo::file_task_init(void *file, void *buffer, DWORD length,
                         LARGE_INTEGER offset, void *event, XoFileTask *task)
{
    memset(task, 0, sizeof(*task));
    task->result = XONLINETASK_S_RUNNING;
    task->file = file;
    task->buffer = buffer;
    task->length = length;
    task->overlapped.Offset = offset.u.LowPart;
    task->overlapped.OffsetHigh = offset.u.HighPart;
    task->overlapped.hEvent = event;
    task_context_init(&task->context);
    task->context.event = event;
    task->context.continue_task = &CXo::file_task_continue;
    task->context.close_task = &CXo::file_task_close;
}

HRESULT CXo::file_task_results(XoFileTask *task, DWORD *transferred,
                               void **buffer)
{
    if (transferred != 0) {
        *transferred = task->transferred;
    }
    if (buffer != 0) {
        *buffer = task->buffer;
    }
    return task->result;
}

#define SOCKET_TASK_TAG 0x8003

void CXo::socket_task_close(XONLINETASK_HANDLE task)
{
    mem_free(task, SOCKET_TASK_TAG);
}

HRESULT CXo::socket_task_results(XoSocketTask *task, DWORD *transferred,
                                 DWORD *flags, WSABUF **buffers)
{
    if (transferred != 0) {
        *transferred = task->transferred;
    }
    if (flags != 0) {
        *flags = task->flags;
    }
    if (buffers != 0) {
        *buffers = task->buffers;
    }
    return task->result;
}

HRESULT CXo::socket_task_connect_continue(XONLINETASK_HANDLE handle)
{
    XoSocketTask *task = (XoSocketTask *)handle;
    timeval timeout = {0, 0};
    // connection completion never signals the task event. each poll signals it
    // to schedule another poll
    if (task->context.event != 0) {
        SetEvent(task->context.event);
    }
    fd_set write_set;
    fd_set except_set;
    write_set.fd_count = 1;
    write_set.fd_array[0] = task->socket;
    except_set.fd_count = 1;
    except_set.fd_array[0] = task->socket;
    task->result = XONLINETASK_S_RUNNING;
    int count = select(1, 0, &write_set, &except_set, &timeout);
    if (count == SOCKET_ERROR) {
        task->result = HRESULT_FROM_WIN32(WSAGetLastError());
    } else if (count != 0) {
        // successful connections appear in write_set alone. failed connections
        // also appear in except_set and always report WSAEADDRNOTAVAIL
        // regardless of the underlying error
        task->result = XONLINETASK_S_SUCCESS;
        if (except_set.fd_count != 0) {
            task->result = HRESULT_FROM_WIN32(WSAEADDRNOTAVAIL);
        }
    }
    return task->result;
}

inline int xo_ioctlsocket(SOCKET socket, long command, unsigned long *argument)
{
    return ioctlsocket(socket, command, argument);
}
inline int xo_connect(SOCKET socket, const sockaddr *address, int length)
{
    return connect(socket, address, length);
}

HRESULT CXo::socket_task_connect(const sockaddr_in *address, XoSocketTask *task)
{
    HRESULT hr = S_OK;
    unsigned long nonblocking = 1;
    if (xo_ioctlsocket(task->socket, FIONBIO, &nonblocking) == SOCKET_ERROR) {
        return HRESULT_FROM_WIN32(WSAGetLastError());
    }
    if (xo_connect(task->socket, (const sockaddr *)address, sizeof(*address)) ==
        SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error != WSAEWOULDBLOCK) {
            hr = HRESULT_FROM_WIN32(error);
        }
    }
    if (task->context.event != 0) {
        SetEvent(task->context.event);
    }
    return hr;
}

void CXo::socket_task_connect_init(SOCKET socket, void *event,
                                   XoSocketTask *task)
{
    memset(task, 0, sizeof(*task));
    task->result = XONLINETASK_S_RUNNING;
    task->socket = socket;
    task->overlapped.hEvent = event;
    task_context_init(&task->context);
    task->context.event = event;
    task->context.continue_task = &CXo::socket_task_connect_continue;
    task->context.close_task = &CXo::socket_task_close;
}

inline BOOL xo_get_overlapped_result(SOCKET socket, WSAOVERLAPPED *overlapped,
                                     DWORD *transferred, BOOL wait,
                                     DWORD *flags)
{
    return WSAGetOverlappedResult(socket, overlapped, transferred, wait, flags);
}
inline int xo_send(SOCKET socket, WSABUF *buffers, DWORD count, DWORD *sent,
                   DWORD flags, WSAOVERLAPPED *overlapped, void *routine)
{
    return WSASend(socket, buffers, count, sent, flags, overlapped, routine);
}
inline int xo_recv(SOCKET socket, WSABUF *buffers, DWORD count, DWORD *received,
                   DWORD *flags, WSAOVERLAPPED *overlapped, void *routine)
{
    return WSARecv(socket, buffers, count, received, flags, overlapped,
                   routine);
}

HRESULT CXo::socket_task_transfer_continue(XONLINETASK_HANDLE handle)
{
    XoSocketTask *task = (XoSocketTask *)handle;
    if (!xo_get_overlapped_result(task->socket, &task->overlapped,
                                  &task->transferred, FALSE, &task->flags)) {
        int error = WSAGetLastError();
        if (error == WSA_IO_PENDING || error == WSA_IO_INCOMPLETE) {
            task->result = XONLINETASK_S_RUNNING;
        } else {
            task->result = HRESULT_FROM_WIN32(error);
        }
    } else {
        task->result = XONLINETASK_S_SUCCESS;
    }
    return task->result;
}

HRESULT CXo::socket_task_transfer(XoSocketTask *task, BOOL send)
{
    HRESULT hr = S_OK;
    int status;
    if (send) {
        status = xo_send(task->socket, task->buffers, task->count,
                         &task->transferred, task->flags, &task->overlapped, 0);
    } else {
        status =
            xo_recv(task->socket, task->buffers, task->count,
                    &task->transferred, &task->flags, &task->overlapped, 0);
    }
    if (status == SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error != WSA_IO_PENDING) {
            hr = HRESULT_FROM_WIN32(error);
        }
    }
    return hr;
}

void CXo::socket_task_transfer_init(SOCKET socket, WSABUF *buffers, DWORD count,
                                    DWORD flags, void *event,
                                    XoSocketTask *task)
{
    memset(task, 0, sizeof(*task));
    task->result = XONLINETASK_S_RUNNING;
    task->socket = socket;
    task->buffers = buffers;
    task->count = count;
    task->flags = flags;
    task->overlapped.hEvent = event;
    task_context_init(&task->context);
    task->context.event = event;
    task->context.continue_task = &CXo::socket_task_transfer_continue;
    task->context.close_task = &CXo::socket_task_close;
}
