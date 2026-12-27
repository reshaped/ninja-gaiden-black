// HTTP requests as tasks: their starts, the states a GET and a POST run
// through, and their results

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xonline/client.h"
#include "xonline/http.h"
#include "xonline/io_task.h"
#include "xonline/section.h"
#include "xonline/task.h"

#define MEMORY_POST_TAG 0x2022

// a secure address is 0.x.y.z, whose first part is the low byte. unlike
// XNet's test of one, this takes 0.0.0.0 too
#define SERVER_IS_SECURE(http) (((http)->service.serviceIP & 0xff) == 0)

// a request's states are indices into xo_http_get_states or
// xo_http_post_states. the done state is past the table. BEFORE, DURING and
// AFTER each run the request's task of the same name
#define HTTP_BEFORE 0
#define HTTP_THROTTLE_WAIT 1
#define HTTP_CONNECTING 2
// a GET's
#define GET_SENDING 3
#define GET_RECEIVING 4
#define GET_DURING 5
#define GET_AFTER 6
#define GET_CLEANUP 7
#define GET_DONE 8
// a POST's
#define POST_DURING 3
#define POST_SENDING 4
#define POST_RECEIVING 5
#define POST_RECEIVING_PAUSING 6 // with XO_HTTP_PAUSE_WHEN_FULL
#define POST_PAUSED 7
#define POST_AFTER 8
#define POST_CLEANUP 9
#define POST_DONE 10

extern const XoHttpState xo_http_get_states[GET_DONE] = {
    &CXo::http_get_before, &CXo::http_throttle_wait, &CXo::http_get_connect,
    &CXo::http_get_send,   &CXo::http_get_receive,   &CXo::http_get_during,
    &CXo::http_get_after,  &CXo::http_get_cleanup,
};

extern const XoHttpState xo_http_post_states[POST_DONE] = {
    &CXo::http_post_before,
    &CXo::http_throttle_wait,
    &CXo::http_post_connect,
    &CXo::http_post_during,
    &CXo::http_post_send,
    &CXo::http_post_receive,
    &CXo::http_post_receive_pausing,
    &CXo::http_post_receive_resume,
    &CXo::http_post_after,
    &CXo::http_post_cleanup,
};

HRESULT CXo::http_get_before(XoHttpTask *http)
{
    HRESULT hr = task_continue(http->get.before);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    if (hr == XO_S_REQUEST_SKIP) {
        if (http->get.after == 0) {
            goto done;
        }
        if (http->get.on_task != 0) {
            hr = (this->*http->get.on_task)(XO_HTTP_TASK_AFTER, http,
                                            http->get.after);
            if (hr < 0) {
                goto failed;
            }
        }
        http->state = GET_AFTER;
        return S_OK;
    }
    if (http->throttle_delay != 0) {
        xnet_event_timer_set(&http->timer, http->context.event,
                             http->throttle_delay);
        http->state = HTTP_THROTTLE_WAIT;
        return S_OK;
    }
    hr = http_connect(http);
    if (hr < 0) {
        goto failed;
    }
    http->state = HTTP_CONNECTING;
    return S_OK;
failed:
    http->result = hr;
done:
    http->state = GET_CLEANUP;
    return S_OK;
}

HRESULT CXo::http_get_after(XoHttpTask *http)
{
    HRESULT hr = task_continue(http->get.after);
    if (hr != XONLINETASK_S_RUNNING) {
        http->state = GET_CLEANUP;
        if (hr < 0) {
            http->result = hr;
        }
    }
    return S_OK;
}

HRESULT CXo::http_get_cleanup(XoHttpTask *http)
{
    http_cleanup(http);
    http->state = GET_DONE;
    return S_OK;
}

HRESULT CXo::http_get_continue(XONLINETASK_HANDLE task)
{
    return http_states_run((XoHttpTask *)task, xo_http_get_states, GET_DONE);
}

// use the GET state machine for path. if data is supplied, send POST headers
// followed by data while retaining the GET states
HRESULT CXo::http_get_start(const char *path, const void *headers,
                            DWORD headers_size, const void *data,
                            DWORD data_size, const FILETIME *if_range,
                            ULONGLONG range_start, XoHttpTask *http)
{
    XoHttpGetCallbacks *callbacks = &http->get;
    http->context.continue_task = &CXo::http_get_continue;
    http->context.close_task = &CXo::http_close;
    memset(&http->timer, 0, sizeof(http->timer));
    HRESULT hr = http_event_get(http, 0);
    if (hr < 0) {
        goto failed;
    }
    SetEvent(http->context.event);
    http->flags |= XO_HTTP_GET;
    if (callbacks->before != 0) {
        if (callbacks->on_task != 0) {
            hr = (this->*callbacks->on_task)(XO_HTTP_TASK_BEFORE, http,
                                             callbacks->before);
            if (hr < 0) {
                goto failed;
            }
        }
        http->state = HTTP_BEFORE;
    } else if (http->throttle_delay != 0) {
        xnet_event_timer_set(&http->timer, http->context.event,
                             http->throttle_delay);
        http->state = HTTP_THROTTLE_WAIT;
    } else {
        hr = http_connect(http);
        if (hr < 0) {
            goto failed;
        }
        http->state = HTTP_CONNECTING;
    }
    http->io.len = http->buffer_size;
    http->io.buf = http->buffer;
    LARGE_INTEGER content_length;
    content_length.u.LowPart = data_size;
    content_length.u.HighPart = 0;
    if (http->service.dwServiceID != 0) {
        if (data != 0) {
            hr = http_post_format(http->service.dwServiceID, path,
                                  http->service.serviceIP, http->buffer,
                                  &http->io.len, headers, headers_size,
                                  content_length.QuadPart, http->flags);
        } else {
            hr = http_get_format(http->service.dwServiceID, path,
                                 http->service.serviceIP, http->buffer,
                                 &http->io.len, headers, headers_size, if_range,
                                 range_start, http->flags);
        }
    } else if (callbacks->before == 0) {
        hr = E_INVALIDARG;
    }
    if (hr < 0) {
        goto failed;
    }
    if (data != 0 && data_size != 0) {
        DWORD head_length = http->io.len;
        http->io.len = head_length + data_size;
        if (http->io.len > http->buffer_size) {
            hr = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
            goto failed;
        }
        memmove(http->buffer + head_length, data, data_size);
    }
    http->start_time = GetTickCount();
    return hr;
failed:
    http_cleanup(http);
    return hr;
}

HRESULT CXo::http_get_check_header(XoHttpTask *http)
{
    if (http->status >= XO_HTTP_STATUS_FIRST_ERROR) {
        return HRESULT_FROM_WIN32(ERROR_BAD_NET_RESP);
    }
    if (http->content_length > http->buffer_size) {
        http->buffer_size = (DWORD)http->content_length;
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    return S_OK;
}

HRESULT CXo::http_get_is_incomplete(XoHttpTask *http)
{
    if (http->received >= http->content_length) {
        return FALSE;
    }
    return TRUE;
}

HRESULT CXo::http_get_connect(XoHttpTask *http)
{
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        if (http->get.on_error == 0 ||
            (this->*http->get.on_error)(hr, http) != XO_S_REQUEST_RETRY) {
            goto failed;
        }
        // @bug memory: http_connect overwrites the failed socket handle without
        // closing the socket. no GET in the game supplies on_error
        hr = http_connect(http);
        if (hr < 0) {
            goto failed;
        }
        http->state = HTTP_CONNECTING;
        http->start_time = GetTickCount();
        return S_OK;
    }
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, TRUE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    http->state = GET_SENDING;
    return S_OK;
failed:
    http->result = hr;
    http->state = GET_CLEANUP;
    return S_OK;
}

HRESULT CXo::http_get_send(XoHttpTask *http)
{
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    if ((http->flags & XO_HTTP_SHUTDOWN_SEND) || SERVER_IS_SECURE(http)) {
        shutdown(http->socket_task.socket, SD_SEND);
    }
    http->io.len = http->buffer_size;
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, FALSE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    if (http->flags & XO_HTTP_NO_LENGTH) {
        http->content_length = http->buffer_size;
    }
    http->buffered = 0;
    http->state = GET_RECEIVING;
    http->receive_flags = XO_HTTP_READING_HEAD;
    return S_OK;
failed:
    http->result = hr;
    http->state = GET_CLEANUP;
    return S_OK;
}

HRESULT CXo::http_get_receive(XoHttpTask *http)
{
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    DWORD count;
    hr = socket_task_results(&http->socket_task, &count, 0, 0);
    if (hr < 0) {
        goto failed;
    }
    if (count != 0) {
        BOOL done;
        hr = http_receive(http, count, &done);
        if (hr < 0) {
            goto failed;
        }
        if (done) {
            hr = (this->*http->get.on_header)(http);
            if (hr < 0) {
                goto failed;
            }
            // @bug memory: the response has overwritten the request in buffer.
            // io still points where the last receive began writing. if the head
            // took more than one receive, io points past the start of buffer
            // and a receive on retry can write past the end. no on_header in
            // the game returns XO_S_REQUEST_RETRY
            if (hr == XO_S_REQUEST_RETRY) {
                closesocket(http->socket_task.socket);
                http->socket_task.socket = INVALID_SOCKET;
                hr = http_connect(http);
                if (hr < 0) {
                    goto failed;
                }
                http->state = HTTP_CONNECTING;
                // @hack redundant: http_states_run already updates start_time
                // on a state change
                http->start_time = GetTickCount();
                return S_OK;
            }
            http->received += http->buffered;
        } else if ((http->receive_flags & XO_HTTP_READING) == 0) {
            http->received += count;
            http->buffered += count;
        }
    } else if (http->flags & XO_HTTP_NO_LENGTH) {
        http->content_length = http->received;
    } else {
        hr = HRESULT_FROM_WIN32(WSAECONNRESET);
    }
    if (hr < 0) {
        goto failed;
    }
    // @bug logic: GET calls is_incomplete before all headers arrive. until
    // Content-Length arrives, content_length retains its initial value. zero
    // can finish the GET before on_header runs. the game uses
    // XO_HTTP_NO_LENGTH, which initializes content_length to buffer_size
    hr = (this->*http->get.is_incomplete)(http);
    if (hr < 0) {
        goto failed;
    }
    if (hr == FALSE) {
        if (http->get.after != 0) {
            if (http->get.on_task != 0) {
                hr = (this->*http->get.on_task)(XO_HTTP_TASK_AFTER, http,
                                                http->get.after);
                if (hr < 0) {
                    goto failed;
                }
            }
            http->state = GET_AFTER;
        } else {
            http->state = GET_CLEANUP;
        }
        return S_OK;
    }
    if ((this->*http->get.wants_during)(http)) {
        if (http->get.on_task != 0) {
            hr = (this->*http->get.on_task)(XO_HTTP_TASK_DURING, http,
                                            http->get.during);
            if (hr < 0) {
                goto failed;
            }
        }
        http->state = GET_DURING;
        return S_OK;
    }
    http->io.buf = http->buffer + http->buffered;
    http->io.len = http->buffer_size - http->buffered;
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, FALSE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    return S_OK;
failed:
    http->result = hr;
    // @bug logic: a failed receive skips the cleanup that a failed connect or
    // send goes to. the socket and the throttle's slot are held until the
    // caller cleans up
    http->state = GET_DONE;
    return S_OK;
}

HRESULT CXo::http_get_during(XoHttpTask *http)
{
    HRESULT hr = task_continue(http->get.during);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    hr = (this->*http->get.is_incomplete)(http);
    if (hr < 0) {
        goto failed;
    }
    if (hr == FALSE) {
        shutdown(http->socket_task.socket, SD_BOTH);
        if (http->get.after == 0) {
            goto done;
        }
        if (http->get.on_task != 0) {
            hr = (this->*http->get.on_task)(XO_HTTP_TASK_AFTER, http,
                                            http->get.after);
            if (hr < 0) {
                goto failed;
            }
        }
        http->state = GET_AFTER;
        return S_OK;
    }
    http->io.buf = http->buffer + http->buffered;
    http->io.len = http->buffer_size - http->buffered;
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, FALSE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    http->state = GET_RECEIVING;
    return S_OK;
failed:
    http->result = hr;
done:
    http->state = GET_CLEANUP;
    return S_OK;
}

HRESULT CXo::http_get(const char *path, const void *headers, DWORD headers_size,
                      const FILETIME *if_range, ULONGLONG range_start,
                      XoHttpTask *http)
{
    return http_get_start(path, headers, headers_size, 0, 0, if_range,
                          range_start, http);
}

HRESULT CXo::http_post_before(XoHttpTask *http)
{
    HRESULT hr = task_continue(http->post.before);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    if (hr == XO_S_REQUEST_SKIP) {
        hr = S_OK;
        if (http->post.after == 0) {
            goto done;
        }
        if (http->post.on_task != 0) {
            hr = (this->*http->post.on_task)(XO_HTTP_TASK_AFTER, http,
                                             http->post.after);
            if (hr < 0) {
                goto failed;
            }
            hr = S_OK;
        }
        http->state = POST_AFTER;
        goto exit;
    }
    if (http->throttle_delay != 0) {
        xnet_event_timer_set(&http->timer, http->context.event,
                             http->throttle_delay);
        http->state = HTTP_THROTTLE_WAIT;
        hr = S_OK;
        goto exit;
    }
    hr = http_connect(http);
    if (hr < 0) {
        goto failed;
    }
    http->state = HTTP_CONNECTING;
    hr = S_OK;
    goto exit;
failed:
    http->result = hr;
done:
    http->state = POST_CLEANUP;
exit:
    return hr;
}

HRESULT CXo::http_throttle_wait(XoHttpTask *http)
{
    if (GetTickCount() - http->start_time >= http->throttle_delay) {
        http->throttle_delay = 0;
        HRESULT hr = http_connect(http);
        // @bug logic: if http_connect fails immediately, the state still
        // advances without saving the error. after socket creation fails, the
        // next continuation runs an uninitialized socket task
        http->state = HTTP_CONNECTING;
        return hr;
    }
    return S_OK;
}

HRESULT CXo::http_post_connect(XoHttpTask *http)
{
    XoHttpPostCallbacks *callbacks = &http->post;
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_SENDING_HEAD;
    http->received = 0;
    http->sent = 0;
    http->buffered = 0;
    http->head_length = http->io.len;
    if (callbacks->on_task != 0) {
        hr = (this->*callbacks->on_task)(XO_HTTP_TASK_DURING, http,
                                         callbacks->during);
        if (hr < 0) {
            goto failed;
        }
    }
    http->state = POST_DURING;
    return S_OK;
failed:
    http->result = hr;
    http->state = POST_CLEANUP;
    return hr;
}

HRESULT CXo::http_post_after(XoHttpTask *http)
{
    HRESULT hr = task_continue(http->post.after);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    http->state = POST_CLEANUP;
    if (hr < 0) {
        http->result = hr;
        return hr;
    }
    return S_OK;
}

HRESULT CXo::http_post_cleanup(XoHttpTask *http)
{
    http_cleanup(http);
    http->state = POST_DONE;
    return http->result;
}

HRESULT CXo::http_post_continue(XONLINETASK_HANDLE task)
{
    return http_states_run((XoHttpTask *)task, xo_http_post_states, POST_DONE);
}

void CXo::http_throttle_end(XoHttpTask *http)
{
    http_throttle_release(http->service.dwServiceID, http->throttle_kind,
                          http->throttle_number, http,
                          http->state > HTTP_THROTTLE_WAIT);
}

// start http as a POST to path. the body starts with data, which goes out with
// the head. the remaining body_size bytes come from buffer. before each send,
// the during task puts the next bytes in buffer or on_task does so as it
// readies the during task
HRESULT CXo::http_post_start(const char *path, const void *headers,
                             DWORD headers_size, const void *data,
                             DWORD data_size, XoHttpTask *http)
{
    XoHttpPostCallbacks *callbacks = &http->post;
    http->context.continue_task = &CXo::http_post_continue;
    http->context.close_task = &CXo::http_close;
    memset(&http->timer, 0, sizeof(http->timer));
    HRESULT hr = http_event_get(http, 0);
    if (hr < 0) {
        goto failed;
    }
    SetEvent(http->context.event);
    http->flags &= ~XO_HTTP_GET;
    if (callbacks->before != 0) {
        if (callbacks->on_task != 0) {
            hr = (this->*callbacks->on_task)(XO_HTTP_TASK_BEFORE, http,
                                             callbacks->before);
            if (hr < 0) {
                goto failed;
            }
        }
        http->state = HTTP_BEFORE;
    } else if (http->throttle_delay != 0) {
        xnet_event_timer_set(&http->timer, http->context.event,
                             http->throttle_delay);
        http->state = HTTP_THROTTLE_WAIT;
    } else {
        hr = http_connect(http);
        if (hr < 0) {
            goto failed;
        }
        http->state = HTTP_CONNECTING;
    }
    http->io.len = http->buffer_size;
    http->io.buf = http->buffer;
    ULONGLONG content_length = http->body_size;
    if (data != 0) {
        content_length += data_size;
    }
    if (http->service.dwServiceID != 0) {
        hr = http_post_format(http->service.dwServiceID, path,
                              http->service.serviceIP, http->buffer,
                              &http->io.len, headers, headers_size,
                              content_length, http->flags);
    } else if (callbacks->before == 0) {
        hr = E_INVALIDARG;
    }
    if (hr < 0) {
        goto failed;
    }
    if (data != 0 && data_size != 0) {
        DWORD head_length = http->io.len;
        http->io.len = head_length + data_size;
        if (http->io.len > http->buffer_size) {
            hr = HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
            goto failed;
        }
        memmove(http->buffer + head_length, data, data_size);
    }
    http->start_time = GetTickCount();
    return hr;
failed:
    http_cleanup(http);
    return hr;
}

HRESULT CXo::http_memory_post_is_incomplete(XoHttpTask *http)
{
    if (http->sent >= http->body_size) {
        return FALSE;
    }
    return TRUE;
}

HRESULT CXo::http_header_ignore(XoHttpTask *http)
{
    return S_OK;
}

HRESULT CXo::http_memory_post_fill(DWORD kind, XoHttpTask *http,
                                   XONLINETASK_HANDLE task)
{
    if (kind == XO_HTTP_TASK_DURING) {
        DWORD room = http->buffer_size - http->io.len;
        char *to = http->io.buf + http->io.len;
        DWORD left = http->data_size - http->buffered;
        const BYTE *from = http->data + http->buffered;
        if (left < room) {
            room = left;
        }
        memcpy(to, from, room);
        http->buffered += room;
        http->io.len += room;
        CONTAINING_RECORD(http, XoHttpMemoryPost, request)->during.result =
            S_OK;
    }
    return S_OK;
}

HRESULT CXo::http_memory_post_during_continue(XONLINETASK_HANDLE task)
{
    return XONLINETASK_S_SUCCESS;
}

HRESULT CXo::http_results(XONLINETASK_HANDLE task, BYTE **buffer, DWORD *length,
                          ULONGLONG *received, ULONGLONG *content_length,
                          DWORD *status, FILETIME *time)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    XoHttpTask *http = (XoHttpTask *)task;
    // @hack redundant: a call of task_noop, which does nothing
    task_noop(task);
    if (buffer != 0) {
        *buffer = (BYTE *)http->buffer;
    }
    if (length != 0) {
        *length = http->buffered;
    }
    if (received != 0) {
        *received = http->received;
    }
    if (content_length != 0) {
        *content_length = http->content_length;
    }
    if (status != 0) {
        *status = http->status;
    }
    if (time != 0) {
        *time = http->date;
    }
    http->flags &= ~XO_HTTP_BUFFER_FULL;
    return http->result;
}

HRESULT CXo::http_post_during(XoHttpTask *http)
{
    HRESULT hr = task_continue(http->post.during);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, TRUE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    http->state = POST_SENDING;
    return S_OK;
failed:
    http->result = hr;
    http->state = POST_CLEANUP;
    return hr;
}

HRESULT CXo::http_post_send(XoHttpTask *http)
{
    XoHttpPostCallbacks *callbacks = &http->post;
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    DWORD transferred;
    hr = socket_task_results(&http->socket_task, &transferred, 0, 0);
    if (hr < 0) {
        goto failed;
    }
    DWORD body_sent = transferred;
    if (http->flags & XO_HTTP_SENDING_HEAD) {
        // @bug arithmetic: a first send shorter than the headers underflows
        // body_sent. is_incomplete then reports completion and the remaining
        // bytes never go out
        body_sent -= http->head_length;
        http->head_length = 0;
        http->flags &= ~XO_HTTP_SENDING_HEAD;
    }
    http->sent += body_sent;
    hr = (this->*callbacks->is_incomplete)(http);
    if (hr < 0) {
        goto failed;
    }
    if (hr == FALSE) {
        if ((http->flags & XO_HTTP_SHUTDOWN_SEND) || SERVER_IS_SECURE(http)) {
            shutdown(http->socket_task.socket, SD_SEND);
        }
        http->io.buf = http->buffer;
        http->io.len = http->buffer_size;
        socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                                  http->context.event, &http->socket_task);
        hr = socket_task_transfer(&http->socket_task, FALSE);
        if (hr < 0) {
            goto failed;
        }
        http->flags |= XO_HTTP_IO_STARTED;
        http->received = 0;
        if (http->flags & XO_HTTP_NO_LENGTH) {
            http->content_length = http->buffer_size;
        } else {
            http->content_length = 0;
        }
        http->buffered = 0;
        http->receive_flags = XO_HTTP_READING_HEAD;
        http->state = (http->flags & XO_HTTP_PAUSE_WHEN_FULL)
                          ? POST_RECEIVING_PAUSING
                          : POST_RECEIVING;
        return S_OK;
    }
    if (transferred < http->io.len) {
        http->io.buf += transferred;
        http->io.len -= transferred;
        socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                                  http->context.event, &http->socket_task);
        hr = socket_task_transfer(&http->socket_task, TRUE);
        if (hr < 0) {
            goto failed;
        }
        http->flags |= XO_HTTP_IO_STARTED;
        return S_OK;
    }
    http->io.buf = http->buffer;
    http->io.len = 0;
    if (callbacks->on_task != 0) {
        hr = (this->*callbacks->on_task)(XO_HTTP_TASK_DURING, http,
                                         callbacks->during);
        if (hr < 0) {
            goto failed;
        }
    }
    http->state = POST_DURING;
    return S_OK;
failed:
    http->result = hr;
    http->state = POST_CLEANUP;
    return hr;
}

HRESULT CXo::http_post_receive(XoHttpTask *http)
{
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    DWORD count;
    hr = socket_task_results(&http->socket_task, &count, 0, 0);
    if (hr < 0) {
        goto failed;
    }
    if (count != 0) {
        BOOL done;
        hr = http_receive(http, count, &done);
        if (hr < 0) {
            goto failed;
        }
        if (done) {
            hr = (this->*http->post.on_header)(http);
            if (hr < 0) {
                goto failed;
            }
            http->received += http->buffered;
        } else if ((http->receive_flags & XO_HTTP_READING) == 0) {
            http->received += count;
            http->buffered += count;
        }
    } else if (http->flags & XO_HTTP_NO_LENGTH) {
        http->content_length = http->received;
    } else {
        hr = HRESULT_FROM_WIN32(WSAECONNRESET);
    }
    if (hr < 0) {
        goto failed;
    }
    // @hack type: the buffer_size test casts received to a DWORD instead of
    // comparing the whole count
    if ((http->receive_flags & XO_HTTP_READING) == 0 &&
        (http->received >= http->content_length ||
         (DWORD)http->received >= http->buffer_size)) {
        shutdown(http->socket_task.socket, SD_BOTH);
        if (http->post.after != 0) {
            if (http->post.on_task != 0) {
                hr = (this->*http->post.on_task)(XO_HTTP_TASK_AFTER, http,
                                                 http->post.after);
                if (hr < 0) {
                    goto failed;
                }
            }
            http->state = POST_AFTER;
        } else {
            http->state = POST_CLEANUP;
        }
        return S_OK;
    }
    http->io.buf = http->buffer + http->buffered;
    http->io.len = http->buffer_size - http->buffered;
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, FALSE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    return S_OK;
failed:
    http->result = hr;
    http->state = POST_CLEANUP;
    return hr;
}

HRESULT CXo::http_post_receive_pausing(XoHttpTask *http)
{
    HRESULT hr = task_continue(&http->socket_task.context);
    if (hr == XONLINETASK_S_RUNNING) {
        return S_OK;
    }
    if (hr < 0) {
        goto failed;
    }
    DWORD count;
    hr = socket_task_results(&http->socket_task, &count, 0, 0);
    if (hr < 0) {
        goto failed;
    }
    if (count != 0) {
        BOOL done;
        hr = http_receive(http, count, &done);
        if (hr < 0) {
            goto failed;
        }
        if (done) {
            hr = (this->*http->post.on_header)(http);
            if (hr < 0) {
                goto failed;
            }
            http->received += http->buffered;
        } else if ((http->receive_flags & XO_HTTP_READING) == 0) {
            http->received += count;
            http->buffered += count;
        }
    } else if (http->flags & XO_HTTP_NO_LENGTH) {
        http->content_length = http->received;
    } else {
        hr = HRESULT_FROM_WIN32(WSAECONNRESET);
    }
    if (hr < 0) {
        goto failed;
    }
    // @bug logic: received counts the whole body. only buffered resets after a
    // pause. once received reaches buffer_size, every receive pauses the
    // request, however few bytes it adds. nothing in the game sets
    // XO_HTTP_PAUSE_WHEN_FULL
    // @hack type: the buffer_size test casts received to a DWORD instead of
    // comparing the whole count
    if ((http->receive_flags & XO_HTTP_READING) == 0 &&
        (http->received >= http->content_length ||
         (DWORD)http->received >= http->buffer_size)) {
        if (http->received >= http->content_length) {
            shutdown(http->socket_task.socket, SD_BOTH);
        }
        http->flags |= XO_HTTP_BUFFER_FULL;
        http->state = POST_PAUSED;
        return XO_S_REQUEST_BUFFER_FULL;
    }
    http->io.buf = http->buffer + http->buffered;
    http->io.len = http->buffer_size - http->buffered;
    socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                              http->context.event, &http->socket_task);
    hr = socket_task_transfer(&http->socket_task, FALSE);
    if (hr < 0) {
        goto failed;
    }
    http->flags |= XO_HTTP_IO_STARTED;
    return S_OK;
failed:
    http->result = hr;
    http->state = POST_CLEANUP;
    return hr;
}

HRESULT CXo::http_post_receive_resume(XoHttpTask *http)
{
    HRESULT hr = S_OK;
    if ((http->flags & XO_HTTP_BUFFER_FULL) == 0) {
        http->buffered = 0;
        if (http->received < http->content_length) {
            http->io.buf = http->buffer;
            http->io.len = http->buffer_size;
            socket_task_transfer_init(http->socket_task.socket, &http->io, 1, 0,
                                      http->context.event, &http->socket_task);
            hr = socket_task_transfer(&http->socket_task, FALSE);
            if (hr < 0) {
                http->result = hr;
                http->state = POST_CLEANUP;
            } else {
                http->flags |= XO_HTTP_IO_STARTED;
                http->state = POST_RECEIVING_PAUSING;
            }
        } else {
            http->state = POST_CLEANUP;
        }
    }
    return hr;
}

HRESULT CXo::http_post(const char *path, const void *headers,
                       DWORD headers_size, XoHttpTask *http)
{
    return http_post_start(path, headers, headers_size, 0, 0, http);
}

HRESULT CXo::http_memory_post_start(DWORD service, DWORD throttle_kind,
                                    const char *path, BYTE *buffer,
                                    DWORD buffer_size, const void *headers,
                                    DWORD headers_size, const void *data,
                                    DWORD data_size, DWORD timeout, void *event,
                                    XoHttpMemoryPost *post,
                                    const XoServiceTarget *target,
                                    XONLINETASK_HANDLE before)
{
    XoHttpTask *http = &post->request;
    HRESULT hr;
    task_context_init(&post->during.context);
    post->during.context.event = event;
    post->during.result = S_OK;
    post->during.context.continue_task = &CXo::http_memory_post_during_continue;
    XoHttpPostCallbacks *callbacks = &http->post;
    callbacks->is_incomplete = &CXo::http_memory_post_is_incomplete;
    callbacks->on_header = &CXo::http_header_ignore;
    callbacks->on_task = &CXo::http_memory_post_fill;
    callbacks->on_close = 0;
    callbacks->before = before;
    callbacks->during = &post->during.context;
    callbacks->after = 0;
    task_context_init(&http->context);
    http->context.event = event;
    http->result = S_OK;
    http->error = S_OK;
    if (target != 0 && target->info.dwServiceID != 0) {
        http->service = target->info;
    } else {
        hr = service_info_get(service, &http->service);
        if (hr < 0) {
            goto done;
        }
    }
    if (target != 0) {
        http->flags = target->flags;
    }
    http->buffer = (char *)buffer;
    http->buffer_size = buffer_size;
    http->timeout = timeout;
    http->sent = 0;
    http->buffered = 0;
    http->throttle_kind = throttle_kind;
    hr = http_throttle_acquire(service, throttle_kind, http,
                               headers_size + data_size, 0,
                               &http->throttle_delay, &http->throttle_number);
    if (hr < 0) {
        goto done;
    }
    http->flags |= XO_HTTP_THROTTLED;
    if (http->throttle_delay > timeout) {
        http->throttle_delay = timeout;
    }
    http->data = (const BYTE *)data;
    http->data_size = data_size;
    http->body_size = data_size;
    hr = http_post(path, headers, headers_size, http);
done:
    return hr;
}

HRESULT CXo::http_memory_post(DWORD service, DWORD throttle_kind,
                              const char *path, BYTE *buffer,
                              DWORD *buffer_size, const void *headers,
                              DWORD headers_size, const void *data,
                              DWORD data_size, DWORD timeout, void *event,
                              BOOL from_heap, XONLINETASK_HANDLE *task)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    HRESULT hr;
    XoHttpMemoryPost *post;
    DWORD size = *buffer_size;
    if (from_heap) {
        post = (XoHttpMemoryPost *)heap_alloc((buffer != 0 ? 0 : size) +
                                                  sizeof(XoHttpMemoryPost),
                                              MEMORY_POST_TAG);
    } else {
        post = (XoHttpMemoryPost *)mem_alloc((buffer != 0 ? 0 : size) +
                                                 sizeof(XoHttpMemoryPost),
                                             MEMORY_POST_TAG);
    }
    if (post == 0) {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    memset(post, 0, sizeof(XoHttpMemoryPost));
    post->request.from_heap = from_heap;
    hr = http_memory_post_start(
        service, throttle_kind, path,
        xo_reply_buffer(buffer, post, sizeof(XoHttpMemoryPost)), size, headers,
        headers_size, data, data_size, timeout, event, post, 0, 0);
    if (hr < 0) {
        if (hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)) {
            *buffer_size = post->request.io.len;
        }
        if (from_heap) {
            // @bug memory: heap_free is given null, not post, which stays
            // allocated in the object's heap
            heap_free(0);
        } else {
            mem_free_untagged(post);
        }
    } else {
        *task = &post->request.context;
    }
done:
    return hr;
}
