// the HTTP requests every service is reached by, each a GET or a POST run as
// a task. CXo's http_ members start, run and end them
#ifndef XONLINE_HTTP_H
#define XONLINE_HTTP_H

#include <winbase.h>
#include <winsockx.h>
#include "xnet/timer.h"
#include "xonline/io_task.h"

struct XoHttpTask;

// XoHttpTask.flags
#define XO_HTTP_OWN_EVENT 0x1 // the request made its event, and closes it
// a POST's first send, which carries its head, hasn't ended
#define XO_HTTP_SENDING_HEAD 0x2
#define XO_HTTP_KEEP_FILE 0x4 // the cleanup leaves file open
// the cleanup releases the request from the throttle
#define XO_HTTP_THROTTLED 0x10000
// a later request of the same kind has taken this one's place. unless this one
// has ended, its continue only returns XONLINE_E_TASK_ABORTED_BY_DUPLICATE
#define XO_HTTP_PREEMPTED 0x20000
// store the first receive_body_size response bytes in receive_body and the rest
// in buffer. the prefix is correct only if it arrives in full with the end of
// the headers
#define XO_HTTP_RECEIVE_BODY 0x80000
// the socket stops sending after the request. a secure server's always does
#define XO_HTTP_SHUTDOWN_SEND 0x100000
#define XO_HTTP_BUFFER_FULL 0x200000 // a paused POST waits for its caller
// pause a POST when the response body is complete or fills buffer. the first
// pause returns XO_S_REQUEST_BUFFER_FULL. later calls return
// XONLINETASK_S_RUNNING until CXo::http_results resumes the task. after the
// first pause, every receive pauses again
#define XO_HTTP_PAUSE_WHEN_FULL 0x400000
// without a Content-Length, the response ends once it fills buffer or the
// socket closes
#define XO_HTTP_NO_LENGTH 0x800000
#define XO_HTTP_GET_NO_HOST 0x1000000
#define XO_HTTP_GET_NO_CONTENT_TYPE 0x2000000
#define XO_HTTP_GET_HTTP10 0x4000000 // a GET says HTTP/1.0, not 1.1
#define XO_HTTP_POST_HTTP11 0x8000000 // a POST says HTTP/1.1, not 1.0
#define XO_HTTP_POST_NO_CONTENT_TYPE 0x10000000
// a state has started a send or a receive, whose end sets the request's
// event. without this bit, CXo::http_states_run sets the event itself
#define XO_HTTP_IO_STARTED 0x20000000
#define XO_HTTP_INSECURE 0x40000000 // the socket takes SO_XNET_INSECURE
#define XO_HTTP_GET 0x80000000 // else a POST

// XoHttpTask.receive_flags while the request receives
#define XO_HTTP_READING_HEAD 0x1
#define XO_HTTP_READING_BODY 0x2 // the body's start goes to receive_body
// while either bit is set, the body that goes to buffer hasn't begun
#define XO_HTTP_READING (XO_HTTP_READING_HEAD | XO_HTTP_READING_BODY)

// a before task returns this to send nothing. the after task still runs
#define XO_S_REQUEST_SKIP ((HRESULT)0x0015ffffL)
// a GET's on_error returns this to connect and send again. by a shipped bug,
// the failed connect's socket then stays open. an on_header must not return it:
// the GET would send the response, which has overwritten the request
#define XO_S_REQUEST_RETRY ((HRESULT)0x0015fffeL)
#define XO_S_REQUEST_BUFFER_FULL ((HRESULT)0x0015fffdL) // a POST paused

#define XO_HTTP_STATUS_OK 200
#define XO_HTTP_STATUS_FIRST_ERROR 400 // the lowest status of a failure

// the service id for a server outside the services, such as UPnP's gateway.
// its requests are never throttled
#define XO_HTTP_SERVICE_NONE 0xffffffff

// kind tells on_task which task to ready for the request
#define XO_HTTP_TASK_BEFORE 0
#define XO_HTTP_TASK_DURING 1
#define XO_HTTP_TASK_AFTER 2

// a function that runs one state of a request, or one of its callbacks
typedef HRESULT (CXo::*XoHttpState)(XoHttpTask *http);

// the caller closes the tasks used by a GET. on_error, on_task, on_close,
// before and after are optional. failures from a task, on_header, is_incomplete
// or on_task fail the request
struct XoHttpGetCallbacks {
    // pass the connection error to on_error. only XO_S_REQUEST_RETRY keeps the
    // request alive
    HRESULT (CXo::*on_error)(HRESULT hr, XoHttpTask *http);
    XoHttpState on_header; // called once the headers are complete
    // called before each later receive. nonzero runs the during task first
    XoHttpState wants_during;
    // TRUE if the response needs another receive. a GET can call this before
    // reading all headers. without XO_HTTP_NO_LENGTH, a zero content_length can
    // end the request successfully before on_header runs
    XoHttpState is_incomplete;
    // prepare a task before it runs. kind is an XO_HTTP_TASK_ constant
    HRESULT (CXo::*on_task)(DWORD kind, XoHttpTask *http,
                            XONLINETASK_HANDLE task);
    // cleanup calls this at request completion and again on close
    void (CXo::*on_close)(XoHttpTask *http);
    XONLINETASK_HANDLE before; // runs before the request connects
    XONLINETASK_HANDLE during; // optional if wants_during always returns zero
    XONLINETASK_HANDLE after; // runs after the entire response arrives
};

// POST uses the same callback conventions as GET. on_task, on_close, before and
// after may be null
struct XoHttpPostCallbacks {
    XoHttpState is_incomplete; // TRUE while the body has more to send
    XoHttpState on_header;
    HRESULT (CXo::*on_task)(DWORD kind, XoHttpTask *http,
                            XONLINETASK_HANDLE task);
    void (CXo::*on_close)(XoHttpTask *http);
    XONLINETASK_HANDLE before;
    XONLINETASK_HANDLE during; // runs before each bufferful is sent
    XONLINETASK_HANDLE after;
};

// zero the task before startup, which initializes only some fields. closing the
// task frees the block starting at this record. use CXo::http_cleanup for a
// task embedded at a nonzero offset in a larger allocation
struct XoHttpTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    // response header error or HRESULT_FROM_WIN32(ERROR_SERVICE_SPECIFIC_ERROR)
    // for status codes at or above XO_HTTP_STATUS_FIRST_ERROR. this value
    // replaces an otherwise successful result
    HRESULT error;
    // index into the GET or POST state table. the state count marks completion
    DWORD state;
    DWORD flags; // XO_HTTP_ bits
    DWORD timeout; // state timeout in ms, zero for no limit
    DWORD start_time; // GetTickCount when the state began
    DWORD throttle_kind; // an index in its service's throttle limits
    DWORD throttle_delay; // the ms the throttle has it wait to connect
    DWORD throttle_number; // from CXo::http_throttle_acquire
    XONLINE_SERVICE_INFO service;
    BYTE unk_3c[0x10];
    const BYTE *data; // a memory POST's body, which the caller keeps
    DWORD data_size;
    BYTE unk_54[4];
    void *file;
    BYTE unk_5c[0x14];
    XoSocketTask socket_task;
    WSABUF io; // what the next send sends, or the next receive fills
    char *buffer; // holds the request as it goes out, then the response
    DWORD buffer_size;
    // from the response's head
    DWORD status;
    FILETIME last_modified;
    FILETIME date;
    DWORD pad_cc;
    ULONGLONG content_length; // response body bytes destined for buffer
    ULONGLONG received; // bytes received toward content_length
    ULONGLONG sent; // request body bytes sent
    // number of bytes in the request body after the data passed to
    // http_post_start
    ULONGLONG body_size;
    // the bytes of buffer a receive has filled. while a memory POST sends,
    // the bytes of data copied to buffer so far
    DWORD buffered;
    union {
        DWORD receive_flags; // XO_HTTP_READING_ bits
        DWORD head_length; // in bytes, while XO_HTTP_SENDING_HEAD is set
    };
    // where XO_HTTP_RECEIVE_BODY puts the start of the response's body
    BYTE *receive_body;
    DWORD receive_body_used;
    DWORD receive_body_size;
    // a request with XO_HTTP_GET has get, and any other has post
    union {
        XoHttpGetCallbacks get;
        XoHttpPostCallbacks post;
    };
    BOOL from_heap;
    XnEventTimer timer;
};

// a POST of a buffer in memory. its on_task copies the body into buffer, so
// its during task has nothing to do
struct XoHttpMemoryPost {
    XoHttpTask request;
    XoResultTask during;
};

// a server to reach in place of a service's own
struct XoServiceTarget {
    DWORD flags; // the XO_HTTP_ bits the request starts with
    // a dwServiceID of 0 keeps the service's own server
    XONLINE_SERVICE_INFO info;
};

// return buffer if supplied. otherwise use the space size bytes past block
inline BYTE *xo_reply_buffer(BYTE *buffer, void *block, DWORD size)
{
    return buffer != 0 ? buffer : (BYTE *)block + size;
}

extern "C" {
// format text into size bytes and return its length. if the text and null
// terminator do not fit, return -1 and leave buffer unterminated
int __cdecl xo_snprintf(char *buffer, DWORD size, const char *format, ...);
}

#endif
