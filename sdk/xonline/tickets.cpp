// the logon's two ticket tasks. one gets the account ticket, by a chain of AS
// requests, and the other a ticket for the services asked for, by a TGS
// request. each looks in its cache first

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xboxkrnl/types.h"
#include "xnet/xnet.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/io_task.h"
#include "xonline/kerberos.h"
#include "xonline/logon.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/users.h"

#define TICKET_STALE_PERCENT 50 // of a ticket's life, once used up

// reuse a stale ticket only if renewal fails
template <class Ticket>
__forceinline BOOL ticket_is_stale(const Ticket *ticket,
                                   const LARGE_INTEGER &now)
{
    return now.QuadPart > ticket->start_time.QuadPart &&
           (ticket->end_time.QuadPart - ticket->start_time.QuadPart) *
                   TICKET_STALE_PERCENT <
               (now.QuadPart - ticket->start_time.QuadPart) * 100;
}

// take or refuse the cached ticket in task->ticket. read is set when the ticket
// came from the cache read rather than the cache lookup. again is set when the
// task can continue at once
// @hack spelling: __forceinline stands where inline can serve, and again is set
// through a reference where a result can serve
static __forceinline void account_ticket_cache_hit(CXo *xo,
                                                   XoAccountTicketTask *task,
                                                   LARGE_INTEGER &now,
                                                   BOOL read, BOOL &again)
{
    if (xo->ticket_key_unseal(task->ticket->session_key,
                              task->ticket->signature)) {
        if (read) {
            GetSystemTimeAsFileTime((FILETIME *)&now);
        }
        if (ticket_is_stale(task->ticket, now)) {
            again = TRUE;
            if (task->cached_only) {
                task->state = XO_KERB_CACHE_MISS;
            } else {
                task->stale = task->ticket;
                task->ticket = 0;
                xo->active_logon->account_cache = XO_STAGE_NONE;
                task->state = XO_KERB_REQUEST;
            }
        } else if (task->cached_only) {
            xo->active_logon->account_cache = XO_STAGE_DONE;
            task->cached = TRUE;
            task->result = XONLINETASK_S_SUCCESS;
            if (read) {
                // the read added to the cache's journal, in memory
                xo->account_ticket_cache_changed = TRUE;
            }
        } else {
            xo->active_logon->account_cache = XO_STAGE_NONE;
            task->state = XO_KERB_REQUEST;
            again = TRUE;
        }
    } else {
        xo->cache_remove(xo->account_ticket_cache.cache, &task->cache_item);
        task->state = XO_KERB_CACHE_MISS;
        again = TRUE;
    }
}

HRESULT CXo::account_ticket_continue(XONLINETASK_HANDLE handle)
{
    XoAccountTicketTask *task = (XoAccountTicketTask *)handle;
    LARGE_INTEGER now;
    BOOL again;
    HRESULT hr;
    do {
        again = FALSE;
        switch (task->state) {
        case XO_KERB_AS_CHAIN:
            if (task->as_request) {
                hr = as_request_continue(task->as_request);
                if (hr == XONLINETASK_S_SUCCESS) {
                    as_request_take(task->as_request, &task->ticket);
                    task_close(task->as_request);
                    task->as_request = 0;
                    task->account++;
                    if (task->account < logon_user_count) {
                        hr = as_request_start(FALSE, task->ticket,
                                              logon_stored_users[task->account],
                                              task->context.event,
                                              &task->as_request);
                        if (hr < 0) {
                            task->result = hr;
                            goto done;
                        }
                        task->ticket = 0;
                    }
                } else if (hr < 0) {
                    if (task->account > logon_user_count &&
                        hr == XO_E_AS_FAILED) {
                        hr = XO_E_MACHINE_AS_REFUSED;
                    }
                    task->result = hr;
                    goto done;
                }
            }
            if (!task->as_request) {
                if (task->account == logon_user_count) {
                    hr = as_request_start(TRUE, task->ticket, &task->machine,
                                          task->context.event,
                                          &task->as_request);
                    if (hr < 0) {
                        task->result = hr;
                        goto done;
                    }
                    task->ticket = 0;
                    task->account++;
                } else {
                    task->state = XO_KERB_DONE;
                    task->result = XONLINETASK_S_SUCCESS;
                    again = TRUE;
                }
            }
            break;
        case XO_KERB_CACHE_MISS:
            if (task->cached_only) {
                active_logon->account_cache = XO_STAGE_FAILED;
            } else {
                active_logon->account_cache = XO_STAGE_NONE;
            }
            // fall through
        case XO_KERB_REQUEST:
            if (task->cached_only) {
                task->result = XO_E_CACHE_MISS;
                goto done;
            }
            if (task->ticket) {
                heap_free(task->ticket);
                task->ticket = 0;
            }
            if (logon_user_count > 0) {
                hr = as_request_start(FALSE, 0,
                                      logon_stored_users[task->account],
                                      task->context.event, &task->as_request);
                if (hr < 0) {
                    task->result = hr;
                    goto done;
                }
            } else {
                again = TRUE;
            }
            task->state = XO_KERB_AS_CHAIN;
            break;
        case XO_KERB_CACHE_READ:
            hr = task_continue(account_ticket_cache.task);
            if (hr == XONLINETASK_S_SUCCESS) {
                account_ticket_cache_hit(this, task, now, TRUE, again);
            } else if (hr < 0) {
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
            }
            break;
        case XO_KERB_CACHE_LOOKUP:
            // the logon's own continue runs the open
            if (account_ticket_cache.state == XO_CACHE_SLOT_OPENING) {
                break;
            }
            if (account_ticket_cache.state != XO_CACHE_SLOT_OPEN &&
                account_ticket_cache.state != XO_CACHE_SLOT_UPDATED) {
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
                break;
            }
            active_logon->account_cache = XO_STAGE_STARTED;
            task->ticket = (XoAccountTicket *)heap_alloc_zero(
                sizeof(XoAccountTicket), XO_ACCOUNT_TICKET_TAG);
            if (!task->ticket) {
                active_logon->out_of_memory = 1;
                task->result = XONLINE_E_OUT_OF_MEMORY;
                goto done;
            }
            task->ticket->machine_id = task->machine.xuid.qwUserID;
            for (DWORD i = 0; i < logon_user_count; i++) {
                task->ticket->users[i] = logon_stored_users[i]->xuid.qwUserID;
            }
            memset(&task->cache_item, 0, sizeof(task->cache_item));
            task->cache_item.data_size =
                sizeof(XoAccountTicket) - offsetof(XoAccountTicket, name);
            task->cache_item.data = (BYTE *)task->ticket->name;
            task->cache_item.key = (BYTE *)task->ticket;
            hr = cache_lookup(account_ticket_cache.cache, &task->cache_item);
            if (hr < 0 || !task->cache_item.found) {
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
                break;
            }
            GetSystemTimeAsFileTime((FILETIME *)&now);
            if (task->ticket->end_time.QuadPart < now.QuadPart) {
                cache_remove(account_ticket_cache.cache, &task->cache_item);
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
                break;
            }
            if (task->cache_item.data_pending) {
                hr =
                    cache_retrieve(account_ticket_cache.cache,
                                   (CXoCacheRequest *)account_ticket_cache.task,
                                   &task->cache_item);
                task->state = hr < 0 ? XO_KERB_CACHE_MISS : XO_KERB_CACHE_READ;
                again = TRUE;
                break;
            }
            account_ticket_cache_hit(this, task, now, FALSE, again);
            break;
        case XO_KERB_DONE:
            if (task->result == XONLINETASK_S_SUCCESS && !task->cached &&
                !task->saved &&
                (account_ticket_cache.state == XO_CACHE_SLOT_OPEN ||
                 account_ticket_cache.state == XO_CACHE_SLOT_UPDATED ||
                 account_ticket_cache.state == XO_CACHE_SLOT_SAVED)) {
                // a copy, since the seal changes the key
                memcpy(&account_ticket_record, task->ticket,
                       sizeof(account_ticket_record));
                ticket_key_seal(account_ticket_record.session_key,
                                account_ticket_record.signature);
                hr = cache_update(account_ticket_cache.cache,
                                  (CXoCacheRequest *)account_ticket_cache.task,
                                  &account_ticket_record,
                                  account_ticket_record.name, TRUE);
                if (hr >= 0) {
                    account_ticket_cache.state = XO_CACHE_SLOT_UPDATING;
                    account_ticket_cache_changed = TRUE;
                }
                task->saved = TRUE;
            }
            break;
        }
    } while (again);
done:
    if (task->result != XONLINETASK_S_RUNNING) {
        task->state = XO_KERB_DONE;
        if (task->result < 0 && !active_logon->no_stale_tickets &&
            task->stale) {
            active_logon->account_cache = XO_STAGE_DONE;
            if (task->ticket) {
                heap_free(task->ticket);
                // @hack redundant: task->ticket = 0 after heap_free, although
                // the stale ticket overwrites it just below
                task->ticket = 0;
            }
            task->ticket = task->stale;
            task->stale = 0;
            task->cached = TRUE;
            task->result = XONLINETASK_S_SUCCESS;
        }
    }
    return task->result;
}

#define ACCOUNT_TICKET_TASK_TAG 0x2017 // its allocation

HRESULT CXo::account_ticket_start(const XoStoredUser *machine_account,
                                  DWORD cached_only, void *event,
                                  XONLINETASK_HANDLE *task)
{
    HRESULT hr;
    *task = 0;
    XoAccountTicketTask *ticket_task = (XoAccountTicketTask *)heap_alloc_zero(
        sizeof(XoAccountTicketTask), ACCOUNT_TICKET_TASK_TAG);
    if (ticket_task == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
    } else {
        task_context_init(&ticket_task->context);
        ticket_task->context.continue_task = &CXo::account_ticket_continue;
        ticket_task->context.close_task = &CXo::account_ticket_close;
        ticket_task->context.event = event;
        // @hack redundant: the result that a zeroed task has, and a state that
        // the store below replaces
        ticket_task->result = XONLINETASK_S_RUNNING;
        ticket_task->state = XO_KERB_AS_CHAIN;
        ticket_task->cached_only = cached_only;
        ticket_task->machine = *machine_account;
        ticket_task->state = XO_KERB_CACHE_LOOKUP;
        account_ticket_continue(&ticket_task->context);
        *task = &ticket_task->context;
        hr = S_OK;
    }
    if (hr < 0) {
        *task = 0;
    }
    return hr;
}

// each unanswered send moves the next one on to the TGS's next address
HRESULT CXo::service_tickets_send(XoServiceTicketTask *task)
{
    BYTE request[XO_KERB_MESSAGE_SIZE];
    DWORD length = sizeof(request);
    HRESULT hr = kerb_tgs_request_build(task->account_ticket, request, &length,
                                        task->ticket);
    if (hr < 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
    } else {
        sockaddr_in to;
        WSABUF buffer;
        to.sin_family = AF_INET;
        to.sin_addr.S_un.S_addr =
            task->dns->aina[task->unanswered_sends % task->dns->cina];
        to.sin_port = XO_KDC_PORT;
        buffer.len = length;
        buffer.buf = (char *)request;
        task->overlapped.hEvent = task->context.event;
        SOCKET socket = active_logon->socket;
        if (WSASendTo(socket, &buffer, 1, &length, 0, (const sockaddr *)&to,
                      sizeof(to), &task->overlapped, 0) == SOCKET_ERROR) {
            active_logon->service_tickets_exchange = XO_EXCHANGE_SEND_FAILED;
            active_logon->error = WSAGetLastError();
            hr = XO_E_TGS_FAILED;
        } else {
            active_logon->service_tickets_exchange = XO_EXCHANGE_SENT;
            task->deadline =
                GetTickCount() + xo_kerberos_timeouts[task->unanswered_sends];
            xnet_event_timer_set(&task->timer, task->context.event,
                                 xo_kerberos_timeouts[task->unanswered_sends]);
        }
    }
    return hr;
}

// service ticket counterpart of account_ticket_cache_hit
// @hack spelling: __forceinline replaces inline, and the function sets again
// through a reference instead of returning it
static __forceinline void service_tickets_cache_hit(CXo *xo,
                                                    XoServiceTicketTask *task,
                                                    const LARGE_INTEGER &now,
                                                    BOOL read, BOOL &again)
{
    if (xo->ticket_key_unseal(task->ticket->session_key,
                              task->ticket->signature)) {
        if (ticket_is_stale(task->ticket, now)) {
            again = TRUE;
            if (task->cached_only) {
                task->state = XO_KERB_CACHE_MISS;
            } else {
                task->stale = task->ticket;
                task->ticket = task->request;
                task->request = 0;
                xo->active_logon->service_cache = XO_STAGE_NONE;
                task->state = XO_KERB_REQUEST;
            }
        } else if (task->cached_only) {
            xo->active_logon->service_cache = XO_STAGE_DONE;
            task->cached = TRUE;
            task->result = XONLINETASK_S_SUCCESS;
            if (read) {
                // the read added to the cache's journal, in memory
                xo->service_ticket_cache_changed = TRUE;
            }
        } else {
            xo->active_logon->service_cache = XO_STAGE_NONE;
            task->state = XO_KERB_REQUEST;
            again = TRUE;
        }
    } else {
        xo->cache_remove(xo->service_ticket_cache.cache, &task->cache_item);
        task->state = XO_KERB_CACHE_MISS;
        again = TRUE;
    }
}

HRESULT CXo::service_tickets_continue(XONLINETASK_HANDLE handle)
{
    XoServiceTicketTask *task = (XoServiceTicketTask *)handle;
    LARGE_INTEGER now;
    HRESULT hr;
    if (task->lookup.server) {
        task->lookup_result = lookup_task_continue(&task->lookup.context);
        if (task->lookup_result == XONLINETASK_S_SUCCESS) {
            lookup_task_results(&task->lookup.context, &task->dns);
            active_logon->service_lookup = XO_STAGE_DONE;
        }
    }
    BOOL again;
    do {
        again = FALSE;
        switch (task->state) {
        case XO_KERB_CACHE_LOOKUP:
            // the logon's own continue runs the open
            if (service_ticket_cache.state == XO_CACHE_SLOT_OPENING) {
                break;
            }
            if (service_ticket_cache.state != XO_CACHE_SLOT_OPEN &&
                service_ticket_cache.state != XO_CACHE_SLOT_UPDATED) {
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
                break;
            }
            active_logon->service_cache = XO_STAGE_STARTED;
            memset(&task->cache_item, 0, sizeof(task->cache_item));
            task->cache_item.data_size =
                sizeof(XoServiceTicket) - offsetof(XoServiceTicket, service_ip);
            task->cache_item.data = (BYTE *)&task->ticket->service_ip;
            task->cache_item.key = (BYTE *)task->ticket;
            hr = cache_lookup(service_ticket_cache.cache, &task->cache_item);
            if (hr < 0 || !task->cache_item.found) {
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
                break;
            }
            GetSystemTimeAsFileTime((FILETIME *)&now);
            if (task->ticket->end_time.QuadPart < now.QuadPart) {
                cache_remove(service_ticket_cache.cache, &task->cache_item);
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
                break;
            }
            if (task->cache_item.data_pending) {
                hr =
                    cache_retrieve(service_ticket_cache.cache,
                                   (CXoCacheRequest *)service_ticket_cache.task,
                                   &task->cache_item);
                task->state = hr < 0 ? XO_KERB_CACHE_MISS : XO_KERB_CACHE_READ;
                again = TRUE;
                break;
            }
            service_tickets_cache_hit(this, task, now, FALSE, again);
            break;
        case XO_KERB_CACHE_READ:
            hr = task_continue(service_ticket_cache.task);
            if (hr == XONLINETASK_S_SUCCESS) {
                // @bug uninitialized: where the read ends on a later continue
                // than the lookup, now is unset. a stale ticket can then be
                // taken, or a fresh one asked for again
                service_tickets_cache_hit(this, task, now, TRUE, again);
            } else if (hr < 0) {
                task->state = XO_KERB_CACHE_MISS;
                again = TRUE;
            }
            break;
        case XO_KERB_CACHE_MISS:
            if (task->cached_only) {
                active_logon->service_cache = XO_STAGE_FAILED;
            } else {
                active_logon->service_cache = XO_STAGE_NONE;
            }
            // fall through
        case XO_KERB_REQUEST:
            if (task->cached_only || !task->account_ticket) {
                task->result = XO_E_CACHE_MISS;
                goto done;
            }
            if (task->lookup_result < 0) {
                active_logon->service_lookup = XO_STAGE_FAILED;
                task->result = task->lookup_result;
                goto done;
            }
            if (task->lookup_result != XONLINETASK_S_SUCCESS) {
                break;
            }
            if (!task->reply_buffer.len) {
                task->reply_buffer.buf = (char *)task->reply;
                task->reply_buffer.len = sizeof(task->reply);
                socket_task_transfer_init(active_logon->socket,
                                          &task->reply_buffer, 1, 0,
                                          task->context.event, &task->receive);
            }
            hr = service_tickets_send(task);
            if (hr < 0) {
                task->result = hr;
                goto done;
            }
            hr = socket_task_transfer(&task->receive, FALSE);
            if (hr < 0) {
                active_logon->service_tickets_exchange =
                    XO_EXCHANGE_SEND_FAILED;
                active_logon->error = hr;
                task->result = XO_E_TGS_FAILED;
                goto done;
            }
            task->state = XO_KERB_RECEIVE;
            break;
        case XO_KERB_RECEIVE:
            hr = task_continue(&task->receive.context);
            if (hr == XONLINETASK_S_SUCCESS) {
                DWORD received = 0;
                socket_task_results(&task->receive, &received, 0, 0);
                NTSTATUS status = kerb_tgs_reply_read(
                    task->account_ticket, task->reply, received, task->ticket);
                if (HRESULT_CODE(status) == KRB_AP_ERR_SKEW) {
                    if (task->retries < XO_KERB_RETRIES) {
                        task->retries++;
                        task->state = XO_KERB_REQUEST;
                        again = TRUE;
                    } else {
                        active_logon->service_tickets_exchange =
                            XO_EXCHANGE_REFUSED;
                        active_logon->error = status;
                        task->result = XO_E_TGS_FAILED;
                        goto done;
                    }
                } else if (status == STATUS_LOGON_FAILURE) {
                    // the reply is damaged or another's. wait for the next
                    hr = socket_task_transfer(&task->receive, FALSE);
                    if (hr < 0) {
                        active_logon->service_tickets_exchange =
                            XO_EXCHANGE_SEND_FAILED;
                        active_logon->error = hr;
                        task->result = XO_E_TGS_FAILED;
                    }
                    goto done;
                } else if (status == STATUS_INSUFFICIENT_RESOURCES) {
                    active_logon->service_tickets_exchange =
                        XO_EXCHANGE_OUT_OF_MEMORY;
                    task->result = XONLINE_E_OUT_OF_MEMORY;
                    goto done;
                } else if (status < 0) {
                    active_logon->service_tickets_exchange =
                        XO_EXCHANGE_REFUSED;
                    active_logon->error = status;
                    if (HRESULT_CODE(status) == KDC_ERR_TGT_REVOKED ||
                        HRESULT_CODE(status) == KRB_AP_ERR_TKT_EXPIRED ||
                        HRESULT_CODE(status) == KRB_AP_ERR_BAD_INTEGRITY) {
                        task->result = XO_E_ACCOUNT_TICKET_REFUSED;
                    } else {
                        task->result = XO_E_TGS_FAILED;
                    }
                    goto done;
                } else if (task->ticket->result < 0) {
                    active_logon->service_tickets_exchange =
                        XO_EXCHANGE_REFUSED;
                    active_logon->error = task->ticket->result;
                    task->result = task->ticket->result;
                    goto done;
                } else {
                    active_logon->service_tickets_exchange = XO_EXCHANGE_DONE;
                    task->result = XONLINETASK_S_SUCCESS;
                    task->state = XO_KERB_DONE;
                    again = TRUE;
                }
            } else if (hr < 0) {
                active_logon->service_tickets_exchange =
                    XO_EXCHANGE_RECEIVE_FAILED;
                active_logon->error = hr;
                task->result = XO_E_TGS_FAILED;
                goto done;
                // @bug arithmetic: within seconds of GetTickCount's wrap,
                // every 49.7 days, deadline wraps and this test holds at once.
                // the task can then fail without waiting for a reply
            } else if (GetTickCount() >= task->deadline) {
                task->unanswered_sends++;
                if (task->unanswered_sends >= xo_kerberos_sends) {
                    active_logon->service_tickets_exchange =
                        XO_EXCHANGE_NO_REPLY;
                    task->result = XO_E_TGS_NO_REPLY;
                    goto done;
                }
                hr = service_tickets_send(task);
                if (hr < 0) {
                    task->result = hr;
                    goto done;
                }
            }
            break;
        case XO_KERB_DONE:
            if (task->result == XONLINETASK_S_SUCCESS && !task->cached &&
                !task->saved &&
                (service_ticket_cache.state == XO_CACHE_SLOT_OPEN ||
                 service_ticket_cache.state == XO_CACHE_SLOT_UPDATED ||
                 service_ticket_cache.state == XO_CACHE_SLOT_SAVED)) {
                // a ticket that any service refused isn't cached
                BOOL failed = FALSE;
                if (task->ticket->service_count <= XO_KERB_NORMAL_SERVICES) {
                    for (DWORD i = 0; i < task->ticket->service_count; i++) {
                        if (task->ticket->service_results.all[i] < 0) {
                            failed = TRUE;
                        }
                    }
                } else {
                    for (DWORD i = 0;
                         i < XO_KERB_NORMAL_SERVICES + XO_KERB_EXTRA_SERVICES;
                         i++) {
                        if (task->ticket->service_results.all[i] < 0) {
                            failed = TRUE;
                        }
                    }
                }
                if (!failed) {
                    // a copy, since the seal changes the key
                    memcpy(&service_ticket_record, task->ticket,
                           sizeof(service_ticket_record));
                    ticket_key_seal(service_ticket_record.session_key,
                                    service_ticket_record.signature);
                    hr = cache_update(
                        service_ticket_cache.cache,
                        (CXoCacheRequest *)service_ticket_cache.task,
                        &service_ticket_record,
                        &service_ticket_record.service_ip, TRUE);
                    if (hr >= 0) {
                        service_ticket_cache.state = XO_CACHE_SLOT_UPDATING;
                        service_ticket_cache_changed = TRUE;
                    }
                }
                task->saved = TRUE;
            }
            break;
        }
    } while (again);
done:
    if (task->result != XONLINETASK_S_RUNNING) {
        task->state = XO_KERB_DONE;
        if (task->result < 0 && !active_logon->no_stale_tickets &&
            task->stale) {
            active_logon->service_cache = XO_STAGE_DONE;
            if (task->ticket) {
                heap_free(task->ticket);
                // @hack redundant: the 0 stored in ticket after heap_free lasts
                // only until the stale ticket replaces it below
                task->ticket = 0;
            }
            task->ticket = task->stale;
            task->stale = 0;
            task->cached = TRUE;
            task->result = XONLINETASK_S_SUCCESS;
        }
    }
    return task->result;
}

void CXo::service_tickets_close(XONLINETASK_HANDLE handle)
{
    XoServiceTicketTask *task = (XoServiceTicketTask *)handle;
    if (task->lookup.server != 0) {
        task_close(&task->lookup.context);
    }
    if (active_logon->socket != INVALID_SOCKET) {
        WSACancelOverlappedIO(active_logon->socket);
    }
    if (task->request != 0) {
        heap_free(task->request);
    }
    if (task->stale != 0) {
        heap_free(task->stale);
    }
    if (task->ticket != 0) {
        heap_free(task->ticket);
    }
    xnet_event_timer_set(&task->timer, 0, INFINITE);
    heap_free(task);
}

// allocation tags
#define SERVICE_TICKETS_TASK_TAG 0x2019
#define SERVICE_TICKET_TAG 0x2018

HRESULT CXo::service_tickets_start(XoAccountTicket *account_ticket,
                                   const DWORD *services, DWORD count,
                                   DWORD cached_only, void *event,
                                   XONLINETASK_HANDLE *task)
{
    HRESULT hr;
    DWORD i;
    XoServiceTicketTask *ticket_task = (XoServiceTicketTask *)heap_alloc_zero(
        sizeof(XoServiceTicketTask), SERVICE_TICKETS_TASK_TAG);
    if (ticket_task == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    task_context_init(&ticket_task->context);
    ticket_task->context.continue_task = &CXo::service_tickets_continue;
    ticket_task->context.close_task = &CXo::service_tickets_close;
    ticket_task->context.event = event;
    // @hack redundant: the result that a zeroed task has
    ticket_task->result = XONLINETASK_S_RUNNING;
    ticket_task->cached_only = cached_only;
    ticket_task->account_ticket = account_ticket;
    // a cached ticket is read over ticket, so request keeps what to ask for
    ticket_task->ticket = (XoServiceTicket *)heap_alloc_zero(
        sizeof(XoServiceTicket), SERVICE_TICKET_TAG);
    if (ticket_task->ticket == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    ticket_task->request = (XoServiceTicket *)heap_alloc_zero(
        sizeof(XoServiceTicket), SERVICE_TICKET_TAG);
    if (ticket_task->request == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    for (i = 0; i < logon_user_count; i++) {
        ticket_task->ticket->user_ids[i] = logon_stored_users[i]->xuid.qwUserID;
        ticket_task->request->user_ids[i] =
            logon_stored_users[i]->xuid.qwUserID;
    }
    ticket_task->ticket->machine_id = machine.xuid.qwUserID;
    ticket_task->request->machine_id = machine.xuid.qwUserID;
    ticket_task->ticket->title_id = title_id;
    ticket_task->ticket->title_version = title_version;
    ticket_task->request->title_id = title_id;
    ticket_task->request->title_version = title_version;
    if (count <= XO_KERB_NORMAL_SERVICES) {
        for (i = 0; i < count; i++) {
            ticket_task->ticket->service_ids.services[i] = services[i];
            ticket_task->request->service_ids.services[i] = services[i];
        }
    } else {
        DWORD compact_count = 0;
        DWORD extra_count = 0;
        for (i = 0; i < count; i++) {
            if (services[i] < XO_KERB_COMPACT_ID_END &&
                compact_count < XO_KERB_NORMAL_SERVICES) {
                ticket_task->ticket->service_ids.extended
                    .compact[compact_count] = (BYTE)services[i];
                ticket_task->request->service_ids.extended
                    .compact[compact_count] = (BYTE)services[i];
                compact_count++;
            } else {
                ticket_task->ticket->service_ids.extended.extra[extra_count] =
                    services[i];
                ticket_task->request->service_ids.extended.extra[extra_count] =
                    services[i];
                extra_count++;
            }
        }
    }
    ticket_task->ticket->service_count = count;
    ticket_task->request->service_count = count;
    hr = S_OK;
    if (account_ticket != 0) {
        ticket_task->lookup_result =
            lookup_task_start(XO_SERVER_TGS, event, &ticket_task->lookup);
        active_logon->service_lookup = XO_STAGE_STARTED;
    }
    ticket_task->state = XO_KERB_CACHE_LOOKUP;
    service_tickets_continue(&ticket_task->context);
    *task = &ticket_task->context;
finish:
    if (hr < 0) {
        *task = 0;
        if (ticket_task != 0) {
            if (ticket_task->lookup.server != 0) {
                task_close(&ticket_task->lookup.context);
            }
            // @bug memory: the task's tickets aren't freed, so ticket leaks
            // where request can't be allocated
            heap_free(ticket_task);
        }
    }
    return hr;
}
