// the logon task gets each service's address for the title. for XNet it gets
// each service's key and AP exchanges

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/types.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/config.h"
#include "xnet/ip/dh.h"
#include "xnet/ip/sec.h"
#include "xnet/sock/socket.h"
#include "xnet/xnet.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/kerberos.h"
#include "xonline/logon.h"
#include "xonline/messaging.h"
#include "xonline/notify.h"
#include "xonline/presence.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/upnp.h"
#include "xonline/users.h"
#include "xonline/logon/text.inc"

#define LOGON_TASK_TAG 0x801a // an XoLogonTask's allocation tag
#define UPNP_TASK_TAG 0x8043 // an XoUpnpTask's

// report why XNet dropped the connection
static __forceinline void logon_on_drop(CXo *xo, XoLogonTask *task,
                                        DWORD reason)
{
    if (reason == XO_DROP_KICKED && task == xo->logon) {
        xo->service_ticket_cache_delete();
        task->status = XONLINE_E_LOGON_KICKED_BY_DUPLICATE_LOGON;
    } else {
        task->status = XONLINE_E_LOGON_CONNECTION_LOST;
    }
}

HRESULT CXo::service_ticket_cache_delete()
{
    service_ticket_cache_close();
    return cache_delete(XO_CACHE_SERVICE_TICKETS);
}

void CXo::logon_close(XONLINETASK_HANDLE handle)
{
    XoLogonTask *task = (XoLogonTask *)handle;
    xnet_logon_poll(0, 0);
    xnet_event_timer_set(&task->timer, 0, INFINITE);
    unk_1b9c = 0;
    if (task->socket != INVALID_SOCKET) {
        closesocket(task->socket);
        task->socket = INVALID_SOCKET;
    }
    if (task->upnp_task != 0) {
        task_close(task->upnp_task);
    }
    if (task->upnp != 0) {
        mem_free(task->upnp, UPNP_TASK_TAG);
    }
    if (task->machine_account_task != 0) {
        task_close(task->machine_account_task);
    }
    if (task->account_ticket_task != 0) {
        task_close(task->account_ticket_task);
    }
    if (task->service_ticket_task != 0) {
        task_close(task->service_ticket_task);
    }
    if (task->presence_task != 0) {
        task_close(&task->presence_task->context);
    }
    if (task->account_ticket != 0) {
        heap_free(task->account_ticket);
    }
    if (task->service_ticket != 0) {
        heap_free(task->service_ticket);
    }
    if (task->signature_key_task != 0) {
        task_close(task->signature_key_task);
    }
    logon_tickets_free(task);
    if (logon == task) {
        account_ticket_cache_close();
        service_ticket_cache_close();
        presence_cleanup();
        xnet_logon_end();
        users = 0;
        user_result_flags_all = 0;
        for (DWORD i = 0; i < ticket_count; i++) {
            heap_free(tickets[i]);
            tickets[i] = 0;
        }
        ticket_count = 0;
        memset(services, 0, sizeof(services));
        if (logon_event != 0) {
            CloseHandle(logon_event);
            logon_event = 0;
        }
        mem_free(logon, LOGON_TASK_TAG);
        logon = 0;
    } else if (change_logon == task) {
        mem_free(change_logon, LOGON_TASK_TAG);
        change_logon = 0;
    }
    active_logon = 0;
}

BOOL CXo::user_is_logged_on(ULONGLONG id)
{
    return logon_user_find(id) != -1;
}

HRESULT CXo::service_info_get(DWORD service, XONLINE_SERVICE_INFO *info)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    if (logon == 0) {
        return XONLINE_E_NO_SESSION;
    }
    int i = service_find(service);
    if (i == -1) {
        return XONLINE_E_LOGON_SERVICE_NOT_REQUESTED;
    }
    if (info != 0) {
        *info = services[i].info;
    }
    return services[i].result;
}

XoGatewayKeyExchange *CXo::service_key_exchange(DWORD service)
{
    int i = service_find(service);
    XoServiceTicket *ticket = i == -1 ? 0 : services[i].ticket;
    return ticket != 0 ? &ticket->exchange : 0;
}

NTSTATUS CXo::service_ap_request_build(DWORD service, XnApRequestTime *time,
                                       const BYTE *checksum,
                                       unsigned int checksum_length,
                                       BYTE *buffer, unsigned int *length)
{
    int i = service_find(service);
    if (i != -1) {
        XoServiceTicket *ticket = services[i].ticket;
        if (ticket != 0) {
            return kerb_ap_request_build(ticket, (LARGE_INTEGER *)time,
                                         (BYTE *)checksum, checksum_length,
                                         buffer, (DWORD *)length);
        }
    }
    return STATUS_UNSUCCESSFUL;
}

NTSTATUS CXo::service_ap_reply_verify(DWORD service, const BYTE *times,
                                      unsigned int count, BYTE *subkey,
                                      unsigned int subkey_length,
                                      const BYTE *reply,
                                      unsigned int reply_length)
{
    int i = service_find(service);
    if (i != -1) {
        XoServiceTicket *ticket = services[i].ticket;
        if (ticket != 0) {
            return kerb_ap_reply_verify(ticket, (const LARGE_INTEGER *)times,
                                        count, subkey, subkey_length, reply,
                                        reply_length);
        }
    }
    return STATUS_UNSUCCESSFUL;
}

XoGatewayKeyExchange *CXo::service_key_exchange_for_xnet(DWORD service)
{
    return service_key_exchange(service);
}

BOOL CXo::service_ap_request_for_xnet(DWORD service, XnApRequestTime *time,
                                      const BYTE *checksum,
                                      unsigned int checksum_length,
                                      BYTE *buffer, unsigned int *length)
{
    return service_ap_request_build(service, time, checksum, checksum_length,
                                    buffer, length) >= 0;
}

BOOL CXo::service_ap_reply_for_xnet(DWORD service, const BYTE *times,
                                    unsigned int count, BYTE *subkey,
                                    unsigned int subkey_length,
                                    const BYTE *reply,
                                    unsigned int reply_length)
{
    return service_ap_reply_verify(service, times, count, subkey, subkey_length,
                                   reply, reply_length) >= 0;
}

// the ms between the logon's looks at whether XNet has its address
#define ADDRESS_POLL_INTERVAL 200

// the most bytes an AP request adds to its ticket
#define AP_REQUEST_OVERHEAD 0x118

#define SIGNATURE_KEY_RESPONSE_SIZE 0x400
#define SIGNATURE_KEY_TIMEOUT 10000 // ms, for each state of its POST
#define SIGNATURE_KEY_THROTTLE_KIND 0

HRESULT CXo::logon_continue(XONLINETASK_HANDLE handle)
{
    XoLogonTask *task = (XoLogonTask *)handle;
    HRESULT hr;
    DWORD i, j;
    BOOL again;
    XoUserCacheEntry record;

    // the ticket caches' requests and the UPnP task belong to the object's
    // own logon, not to one for a change of users
    if (logon == task) {
        hr = S_OK;
        if (service_ticket_cache.state == XO_CACHE_SLOT_OPENING ||
            service_ticket_cache.state == XO_CACHE_SLOT_UPDATING ||
            service_ticket_cache.state == XO_CACHE_SLOT_SAVING) {
            hr = task_continue(service_ticket_cache.task);
            if (hr == XONLINETASK_S_SUCCESS) {
                if (service_ticket_cache.state == XO_CACHE_SLOT_OPENING) {
                    service_ticket_cache.state = XO_CACHE_SLOT_OPEN;
                } else if (service_ticket_cache.state ==
                           XO_CACHE_SLOT_UPDATING) {
                    service_ticket_cache.state = XO_CACHE_SLOT_UPDATED;
                } else if (service_ticket_cache.state == XO_CACHE_SLOT_SAVING) {
                    service_ticket_cache.state = XO_CACHE_SLOT_SAVED;
                }
            }
        }
        if (service_ticket_cache_changed && task->state >= XO_LOGON_APPLY &&
            (service_ticket_cache.state == XO_CACHE_SLOT_OPEN ||
             service_ticket_cache.state == XO_CACHE_SLOT_UPDATED)) {
            hr = cache_save(service_ticket_cache.cache,
                            (CXoCacheRequest *)service_ticket_cache.task);
            if (hr >= 0) {
                service_ticket_cache.state = XO_CACHE_SLOT_SAVING;
            }
            service_ticket_cache_changed = FALSE;
        }
        if (hr < 0) {
            service_ticket_cache_close();
        }
        hr = S_OK;
        if (account_ticket_cache.state == XO_CACHE_SLOT_OPENING ||
            account_ticket_cache.state == XO_CACHE_SLOT_UPDATING ||
            account_ticket_cache.state == XO_CACHE_SLOT_SAVING) {
            hr = task_continue(account_ticket_cache.task);
            if (hr == XONLINETASK_S_SUCCESS) {
                if (account_ticket_cache.state == XO_CACHE_SLOT_OPENING) {
                    account_ticket_cache.state = XO_CACHE_SLOT_OPEN;
                } else if (account_ticket_cache.state ==
                           XO_CACHE_SLOT_UPDATING) {
                    account_ticket_cache.state = XO_CACHE_SLOT_UPDATED;
                } else if (account_ticket_cache.state == XO_CACHE_SLOT_SAVING) {
                    account_ticket_cache.state = XO_CACHE_SLOT_SAVED;
                }
            }
        }
        if (account_ticket_cache_changed && task->state >= XO_LOGON_APPLY &&
            (account_ticket_cache.state == XO_CACHE_SLOT_OPEN ||
             account_ticket_cache.state == XO_CACHE_SLOT_UPDATED)) {
            hr = cache_save(account_ticket_cache.cache,
                            (CXoCacheRequest *)account_ticket_cache.task);
            if (hr >= 0) {
                account_ticket_cache.state = XO_CACHE_SLOT_SAVING;
            }
            account_ticket_cache_changed = FALSE;
        }
        if (hr < 0) {
            account_ticket_cache_close();
        }
        if (task->upnp_task && upnp_task_continue(task->upnp_task)) {
            WORD port;
            hr = upnp_task_results(task->upnp_task, &port);
            upnp_task_close(task->upnp_task);
            task->upnp_task = 0;
            mem_free(task->upnp, UPNP_TASK_TAG);
            task->upnp = 0;
            if (hr == XONLINETASK_S_SUCCESS || hr == XO_E_UPNP_NO_ROUTER) {
                xnet_settings_set_secure_port(port);
            }
        }
    }
    // once open, the users cache gets each user's logon time but a guest's
    if (users_cache.state != XO_CACHE_SLOT_CLOSED) {
        hr = S_OK;
        if (users_cache.state == XO_CACHE_SLOT_OPENING ||
            users_cache.state == XO_CACHE_SLOT_SAVING) {
            hr = task_continue(users_cache.task);
            if (hr == XONLINETASK_S_SUCCESS) {
                if (users_cache.state == XO_CACHE_SLOT_OPENING) {
                    users_cache.state = XO_CACHE_SLOT_OPEN;
                } else if (users_cache.state == XO_CACHE_SLOT_SAVING) {
                    users_cache.state = XO_CACHE_SLOT_SAVED;
                }
            }
        }
        if (!task->users_cached && (users_cache.state == XO_CACHE_SLOT_OPEN ||
                                    users_cache.state == XO_CACHE_SLOT_SAVED)) {
            memset(&record, 0, sizeof(record));
            GetSystemTimeAsFileTime((FILETIME *)&record.time);
            for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                if (task->users[i].xuid.qwUserID &&
                    !(task->users[i].xuid.dwUserFlags &
                      XONLINE_USER_GUEST_MASK)) {
                    record.id = task->users[i].xuid.qwUserID;
                    hr = cache_update(users_cache.cache,
                                      (CXoCacheRequest *)users_cache.task,
                                      &record, 0, FALSE);
                    if (hr >= 0) {
                        do {
                            hr = task_continue(users_cache.task);
                        } while (hr == XONLINETASK_S_RUNNING);
                    }
                }
            }
            hr = cache_save(users_cache.cache,
                            (CXoCacheRequest *)users_cache.task);
            if (hr >= 0) {
                users_cache.state = XO_CACHE_SLOT_SAVING;
            }
            task->users_cached = TRUE;
        }
        if (hr < 0) {
            users_cache_close();
        }
    }
    // @bug arithmetic: a deadline set within XO_LOGON_TIMEOUT of
    // GetTickCount's wrap, every 49.7 days, wraps too. the logon then times
    // out at its next continue
    if (task->state > XO_LOGON_ADDRESS && task->state < XO_LOGON_DONE &&
        GetTickCount() >= task->deadline) {
        task->status = XO_E_LOGON_TIMED_OUT;
        goto finished;
    }
    do {
        DWORD reason;
        XONLINE_SERVICE_INFO info;
        again = FALSE;
        switch (task->state) {
        case XO_LOGON_ADDRESS: {
            XNADDR address;
            DWORD status = XNetGetTitleXnAddr(&address);
            if (status == XNET_GET_XNADDR_PENDING) {
                xnet_event_timer_set(&task->timer, task->context.event,
                                     ADDRESS_POLL_INTERVAL);
                break;
            }
            if ((status & (XNET_GET_XNADDR_GATEWAY | XNET_GET_XNADDR_DNS)) !=
                    (XNET_GET_XNADDR_GATEWAY | XNET_GET_XNADDR_DNS) ||
                (status & XNET_GET_XNADDR_TROUBLESHOOT)) {
                task->no_address = 1;
                task->error = status;
                task->status = XO_E_LOGON_NO_ADDRESS;
                goto finished;
            }
            if (logon == task) {
                XnNetworkStatus network;
                xnet_get_network_status(&network);
                if (network.nat_port_unconfirmed) {
                    hr = upnp_task_start(network.gateways[0], network.nat_port,
                                         task->context.event, task->upnp);
                    if (hr < 0) {
                        task->status = XO_E_UPNP_NETWORK;
                        mem_free(task->upnp, UPNP_TASK_TAG);
                        task->upnp = 0;
                        goto finished;
                    }
                    task->upnp_task = &task->upnp->context;
                }
            }
            task->deadline = GetTickCount() + XO_LOGON_TIMEOUT;
            xnet_event_timer_set(&task->timer, task->context.event,
                                 XO_LOGON_TIMEOUT);
            task->state = XO_LOGON_MACHINE_ACCOUNT_START;
            again = TRUE;
            break;
        }
        case XO_LOGON_MACHINE_ACCOUNT_START:
            hr = machine_account_start(task->reuse_machine_account,
                                       task->context.event,
                                       &task->machine_account_task);
            if (hr < 0) {
                task->status = XO_E_MACHINE_ACCOUNT_FAILED;
                goto finished;
            }
            task->state = XO_LOGON_MACHINE_ACCOUNT;
            // fall through
        case XO_LOGON_MACHINE_ACCOUNT:
            hr = machine_account_continue(task->machine_account_task);
            if (hr == XONLINETASK_S_SUCCESS) {
                task_close(task->machine_account_task);
                task->machine_account_task = 0;
                if (task->reuse_machine_account) {
                    task->state = XO_LOGON_SERVICE_TICKETS_START;
                } else {
                    task->account_ticket_cached_only = FALSE;
                    task->service_tickets_cached_only = FALSE;
                    task->state = XO_LOGON_ACCOUNT_TICKET_START;
                }
                again = TRUE;
            } else if (hr < 0) {
                goto logon_failed;
            }
            break;
        case XO_LOGON_ACCOUNT_TICKET_START:
            hr = account_ticket_start(
                (XoStoredUser *)&machine, task->account_ticket_cached_only,
                task->context.event, &task->account_ticket_task);
            if (hr < 0) {
                task->status = hr;
                goto finished;
            }
            task->state = XO_LOGON_ACCOUNT_TICKET;
            // fall through
        case XO_LOGON_ACCOUNT_TICKET: {
            DWORD cached;
            hr = account_ticket_continue(task->account_ticket_task);
            if (hr == XONLINETASK_S_SUCCESS) {
                if (task->account_ticket) {
                    heap_free(task->account_ticket);
                }
                account_ticket_take(task->account_ticket_task,
                                    &task->account_ticket, &cached);
                task_close(task->account_ticket_task);
                task->account_ticket_task = 0;
                task->service_tickets_cached_only = FALSE;
                task->state = XO_LOGON_SERVICE_TICKETS_START;
                again = TRUE;
            } else if (hr < 0) {
                if (hr == XO_E_MACHINE_AS_REFUSED) {
                    task_close(task->account_ticket_task);
                    task->account_ticket_task = 0;
                    if (!task->reuse_machine_account) {
                        task->status = XO_E_AS_FAILED;
                        goto finished;
                    }
                    task->reuse_machine_account = FALSE;
                    task->account_ticket_cached_only = FALSE;
                    task->service_tickets_cached_only = FALSE;
                    task->state = XO_LOGON_MACHINE_ACCOUNT_START;
                    again = TRUE;
                } else if (hr == XO_E_CACHE_MISS) {
                    task_close(task->account_ticket_task);
                    task->account_ticket_task = 0;
                    task->account_ticket_cached_only = FALSE;
                    task->service_tickets_cached_only = FALSE;
                    task->state = XO_LOGON_MACHINE_ACCOUNT_START;
                    again = TRUE;
                } else {
                    task->status = hr;
                }
            }
            break;
        case XO_LOGON_SERVICE_TICKETS_START:
            if (!task->service_tickets_cached_only && !task->account_ticket) {
                task->state = XO_LOGON_ACCOUNT_TICKET_START;
                again = TRUE;
                break;
            }
            task->service_count = 0;
            for (i = 0; i < XO_SERVICES; i++) {
                if (task->services[i].info.dwServiceID) {
                    task->service_ids[task->service_count++] =
                        task->services[i].info.dwServiceID;
                }
            }
            hr = service_tickets_start(
                task->account_ticket, task->service_ids, task->service_count,
                task->service_tickets_cached_only, task->context.event,
                &task->service_ticket_task);
            if (hr < 0) {
                task->status = hr;
                goto finished;
            }
            task->state = XO_LOGON_SERVICE_TICKETS;
            // fall through
        case XO_LOGON_SERVICE_TICKETS:
            hr = service_tickets_continue(task->service_ticket_task);
            if (hr == XONLINETASK_S_SUCCESS) {
                service_tickets_take(task->service_ticket_task,
                                     &task->service_ticket, &cached);
                task_close(task->service_ticket_task);
                task->service_ticket_task = 0;
                // the next request asks for what the TGS has yet to answer
                task->service_count = 0;
                if (task->service_ticket->service_count <=
                    XO_KERB_NORMAL_SERVICES) {
                    for (i = 0; i < task->service_ticket->service_count; i++) {
                        int service = xo_find_service(
                            task->services,
                            task->service_ticket->service_ids.services[i]);
                        task->services[service].result =
                            task->service_ticket->service_results.normal
                                .results[i];
                        if (task->services[service].result == S_FALSE) {
                            task->service_ids[task->service_count++] =
                                task->services[service].info.dwServiceID;
                        } else if (task->services[service].result == S_OK) {
                            task->services[service].info.wServicePort =
                                task->service_ticket->service_results.normal
                                    .ports[i];
                            task->services[service].info.serviceIP =
                                task->service_ticket->service_ip;
                            task->services[service].ticket =
                                task->service_ticket;
                        }
                    }
                } else {
                    XoServiceTicket *ticket = task->service_ticket;
                    for (i = 0; i < XO_KERB_NORMAL_SERVICES; i++) {
                        if (!ticket->service_ids.extended.compact[i]) {
                            continue;
                        }
                        int service = xo_find_service(
                            task->services,
                            ticket->service_ids.extended.compact[i]);
                        task->services[service].result =
                            ticket->service_results.extended.compact[i];
                        if (task->services[service].result == S_FALSE) {
                            task->service_ids[task->service_count++] =
                                task->services[service].info.dwServiceID;
                        } else if (task->services[service].result == S_OK) {
                            task->services[service].info.wServicePort =
                                ticket->compact_ports[i];
                            task->services[service].info.serviceIP =
                                ticket->service_ip;
                            task->services[service].ticket = ticket;
                        }
                    }
                    for (i = 0; i < XO_KERB_EXTRA_SERVICES; i++) {
                        if (!ticket->service_ids.extended.extra[i]) {
                            continue;
                        }
                        int service = xo_find_service(
                            task->services,
                            ticket->service_ids.extended.extra[i]);
                        task->services[service].result =
                            ticket->service_results.extended.extra[i];
                        if (task->services[service].result == S_FALSE) {
                            task->service_ids[task->service_count++] =
                                task->services[service].info.dwServiceID;
                        } else if (task->services[service].result == S_OK) {
                            task->services[service].info.wServicePort =
                                ticket->extra_ports[i];
                            task->services[service].info.serviceIP =
                                ticket->service_ip;
                            task->services[service].ticket = ticket;
                        }
                    }
                }
                XoGatewayKeyExchange *exchange =
                    &task->service_ticket->exchange;
                memcpy(exchange->session_key, task->service_ticket->session_key,
                       sizeof(exchange->session_key));
                exchange->ticket_index = task->ticket_count;
                exchange->ap_request_size_max =
                    task->service_ticket->ticket_length + AP_REQUEST_OVERHEAD;
                if (task == change_logon) {
                    for (i = 0; i < XO_SERVICES; i++) {
                        if (services[i].ticket &&
                            services[i].ticket->exchange.ticket_index ==
                                exchange->ticket_index) {
                            memcpy(exchange->private_key,
                                   services[i].ticket->exchange.private_key,
                                   sizeof(exchange->private_key));
                            memcpy(exchange->public_key,
                                   services[i].ticket->exchange.public_key,
                                   sizeof(exchange->public_key));
                            break;
                        }
                    }
                }
                if (task == logon || i == XO_SERVICES) {
                    XNetRandom(exchange->private_key_bytes,
                               sizeof(exchange->private_key_bytes));
                    if (!XcModExp(exchange->public_key,
                                  (const DWORD *)xnet_dh_generator,
                                  exchange->private_key,
                                  (const DWORD *)xnet_dh_prime,
                                  DH_VALUE_SIZE / sizeof(DWORD))) {
                        task->status = XONLINE_E_INTERNAL_ERROR;
                        goto finished;
                    }
                }
                DWORD flags = 0;
                for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                    if (task->users[i].xuid.qwUserID) {
                        for (j = 0; j < XONLINE_MAX_LOGON_USERS; j++) {
                            if (task->users[i].xuid.qwUserID ==
                                task->service_ticket->user_ids[j]) {
                                ((BYTE *)&flags)[i] =
                                    (BYTE)((task->users[i].xuid.dwUserFlags &
                                            XO_GATEWAY_USER_FLAGS) |
                                           (j << XO_GATEWAY_USER_INDEX_SHIFT) |
                                           XO_GATEWAY_USER_NAMED);
                                break;
                            }
                        }
                    }
                }
                exchange->user_flags_word = flags;
                // @bug memory: nothing bounds the requests. one after
                // XO_SERVICES of them writes past tickets
                task->tickets[task->ticket_count++] = task->service_ticket;
                task->service_ticket = 0;
                if (task->service_count > 0) {
                    hr = service_tickets_start(
                        task->account_ticket, task->service_ids,
                        task->service_count, task->service_tickets_cached_only,
                        task->context.event, &task->service_ticket_task);
                    if (hr < 0) {
                        task->status = hr;
                        goto finished;
                    }
                } else {
                    task->state = XO_LOGON_APPLY;
                }
                again = TRUE;
            } else if (hr < 0) {
                if (hr == XO_E_TGS_REFUSED) {
                    task_close(task->service_ticket_task);
                    task->service_ticket_task = 0;
                    if (!task->account_ticket_cached_only &&
                        !task->reuse_machine_account) {
                        task->account_refused = 1;
                        task->status = XO_E_TGS_REFUSED;
                        goto finished;
                    }
                    logon_tickets_free(task);
                    task->reuse_machine_account = FALSE;
                    task->account_ticket_cached_only = FALSE;
                    task->service_tickets_cached_only = FALSE;
                    task->state = XO_LOGON_MACHINE_ACCOUNT_START;
                    again = TRUE;
                } else if (hr == XO_E_CACHE_MISS) {
                    task_close(task->service_ticket_task);
                    task->service_ticket_task = 0;
                    logon_tickets_free(task);
                    task->service_tickets_cached_only = FALSE;
                    task->state = XO_LOGON_ACCOUNT_TICKET_START;
                    again = TRUE;
                } else if (hr == XO_E_ACCOUNT_TICKET_REFUSED) {
                    task_close(task->service_ticket_task);
                    task->service_ticket_task = 0;
                    if (!task->account_ticket_cached_only) {
                        task->status = XO_E_TGS_FAILED;
                        goto finished;
                    }
                    logon_tickets_free(task);
                    task->account_ticket_cached_only = FALSE;
                    task->service_tickets_cached_only = FALSE;
                    task->state = XO_LOGON_ACCOUNT_TICKET_START;
                    again = TRUE;
                } else {
                    task->status = hr;
                }
            }
            break;
        }
        case XO_LOGON_APPLY: {
            // the UPnP task may still give XNet another secure port
            if (task->upnp_task) {
                break;
            }
            for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                for (j = 0; j < XONLINE_MAX_LOGON_USERS; j++) {
                    if (task->users[i].xuid.qwUserID ==
                        task->tickets[0]->user_ids[j]) {
                        task->users[i].xuid.dwUserFlags |=
                            task->tickets[0]->user_flags[j];
                        task->users[i].hr = task->tickets[0]->user_results[j];
                        if (task == change_logon) {
                            task->user_results[i] = task->users[i].hr;
                        }
                        if (task->users[i].hr < 0) {
                            user_result_flags[i] |= XO_USER_FAILED_LOGON;
                        }
                        break;
                    }
                }
            }
            // if no user shares the machine account's region, the account takes
            // the last user's region unless that region is 0
            BOOL region_shared = FALSE;
            BYTE other_region = 0;
            for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                if (task->users[i].xuid.qwUserID) {
                    // @hack type: the region is read as byte 1 of
                    // dwUserFlags through a pointer cast instead of
                    // (BYTE)(dwUserFlags >> 8)
                    BYTE user_region =
                        ((BYTE *)&task->users[i].xuid.dwUserFlags)[1];
                    if ((BYTE)machine.hr == user_region) {
                        region_shared = TRUE;
                    } else {
                        other_region = user_region;
                    }
                }
            }
            if (!region_shared && other_region) {
                ((BYTE *)&machine.hr)[0] = other_region;
                machine_account_save();
            }
            xnet_rate_limit_set(
                task->tickets[0]->rate_limit & ~XO_RATE_LIMIT_SECONDS,
                task->tickets[0]->rate_limit & XO_RATE_LIMIT_SECONDS);
            if (task == change_logon) {
                ULONGLONG ids[XONLINE_MAX_LOGON_USERS];
                for (i = 0; i < XO_SERVICES; i++) {
                    if (services[i].result >= 0 &&
                        task->services[i].result < 0) {
                        task->status = XO_E_CHANGE_FAILED;
                        goto finished;
                    }
                }
                xnet_dpc_level_set(TRUE);
                for (i = 0; i < XO_SERVICES; i++) {
                    if (services[i].result == S_OK) {
                        services[i].ticket = task->services[i].ticket;
                    }
                }
                xnet_dpc_level_set(FALSE);
                for (i = 0; i < ticket_count; i++) {
                    heap_free(tickets[i]);
                }
                ticket_count = task->ticket_count;
                memcpy(tickets, task->tickets,
                       ticket_count * sizeof(tickets[0]));
                task->ticket_count = 0;
                for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                    ids[i] = task->users[i].xuid.dwUserFlags &
                                     XONLINE_USER_GUEST_MASK
                                 ? 0
                                 : task->users[i].xuid.qwUserID;
                }
                for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                    user_record_clear(i);
                }
                if (!xnet_logon_users_set(ids)) {
                    task->status = XO_E_CHANGE_FAILED;
                    goto finished;
                }
                task->result = XO_S_CHANGE_APPLIED;
                if (logon->context.event) {
                    for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                        if (presence[i].messages) {
                            presence[i].messages->xnet_event_slot =
                                xnet_user_event_add(i, logon->context.event);
                        }
                    }
                }
                notify.users_match(changed_users, task->users);
                task->xnet_logon = XO_STAGE_STARTED;
                task->state = XO_LOGON_XNET;
                logon->change_done = 1;
            } else {
                ULONGLONG ids[XONLINE_MAX_LOGON_USERS];
                memcpy(services, task->services, sizeof(services));
                for (i = 0; i < ticket_count; i++) {
                    heap_free(tickets[i]);
                }
                ticket_count = task->ticket_count;
                memcpy(tickets, task->tickets,
                       ticket_count * sizeof(tickets[0]));
                task->ticket_count = 0;
                // the title reaches a service at the secure address that XNet
                // gives its server
                for (i = 0; i < XO_SERVICES; i++) {
                    DWORD service = services[i].info.dwServiceID;
                    if (!service) {
                        continue;
                    }
                    IN_ADDR server;
                    server.s_addr = services[i].info.serviceIP;
                    if (server.s_addr && services[i].result == S_OK) {
                        IN_ADDR address;
                        if (XNetServerToInAddr(server, service, &address)) {
                            task->status = XO_E_XNET_LOGON_FAILED;
                            goto finished;
                        }
                        services[i].info.serviceIP = address.s_addr;
                    }
                }
                for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                    ids[i] = task->users[i].xuid.dwUserFlags &
                                     XONLINE_USER_GUEST_MASK
                                 ? 0
                                 : task->users[i].xuid.qwUserID;
                }
                XnIpAddr address =
                    service_info_get(XO_SERVICE_PRESENCE, &info) >= 0
                        ? info.serviceIP
                        : 0;
                if (!address) {
                    address = service_info_get(XO_SERVICE_SIGNATURE, &info) >= 0
                                  ? info.serviceIP
                                  : 0;
                }
                xnet_logon_start(address, ids, task->context.event);
                if (!address) {
                    task->state = XO_LOGON_SIGNATURE_KEY_START;
                    again = TRUE;
                } else {
                    if (task->context.event) {
                        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                            if (presence[i].messages) {
                                presence[i].messages->xnet_event_slot =
                                    xnet_user_event_add(i, task->context.event);
                            }
                        }
                    }
                    task->xnet_logon = XO_STAGE_STARTED;
                    task->state = XO_LOGON_XNET;
                }
            }
            if (service_info_get(XO_SERVICE_PRESENCE, &info) ==
                XONLINE_E_LOGON_SERVICE_NOT_AUTHORIZED) {
                for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                    if (presence[i].messages) {
                        presence[i].flags |= XO_PRESENCE_USER_MESSAGES_STALE;
                    }
                }
            }
            break;
        }
        case XO_LOGON_XNET: {
            DWORD state = xnet_logon_poll(0, 0);
            if (state == LOGON_FAILED) {
                task->xnet_logon = XO_STAGE_FAILED;
                if (task->xnet_retried) {
                    hr = task == logon ? XO_E_XNET_LOGON_FAILED
                                       : XO_E_CHANGE_FAILED;
                    goto logon_failed;
                }
                task->xnet_retried = TRUE;
                xnet_logon_end();
                for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                    if (presence[i].messages) {
                        presence[i].messages->xnet_event_slot = 0;
                    }
                }
                task->service_tickets_cached_only = FALSE;
                task->state = XO_LOGON_SERVICE_TICKETS_START;
                again = TRUE;
            } else if (state == LOGON_DONE) {
                task->xnet_logon = XO_STAGE_DONE;
                if (service_info_get(XO_SERVICE_PRESENCE, &info) >= 0) {
                    task->presence_logon = XO_STAGE_STARTED;
                    task->state = XO_LOGON_PRESENCE;
                } else {
                    task->state = XO_LOGON_SIGNATURE_KEY_START;
                }
                again = TRUE;
            }
            break;
        }
        case XO_LOGON_PRESENCE: {
            reason = 0;
            switch (xnet_logon_poll(0, &reason)) {
            case LOGON_FAILED:
                logon_on_drop(this, task, reason);
                goto finished;
            }
            if (!task->presence_task) {
                break;
            }
            hr = task_continue(&task->presence_task->context);
            if (hr == XONLINETASK_S_RUNNING) {
                break;
            }
            task_close(&task->presence_task->context);
            task->presence_task = 0;
            if (hr < 0) {
                if (hr == XO_E_PRESENCE_DROPPED) {
                    xnet_logon_end();
                    service_ticket_cache_delete();
                    if (task == logon) {
                        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                            if (presence[i].messages) {
                                presence[i].messages->xnet_event_slot = 0;
                            }
                        }
                        task->presence_logon = XO_STAGE_FAILED;
                        task->error = XO_E_PRESENCE_DROPPED;
                        task->status = XONLINE_E_LOGON_CONNECTION_LOST;
                    } else {
                        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                            task->user_results[i] = task->users[i].hr;
                            if (presence[i].messages) {
                                presence[i].messages->xnet_event_slot = 0;
                            }
                        }
                        task->presence_logon = XO_STAGE_FAILED;
                        task->error = XO_E_PRESENCE_DROPPED;
                        task->status = XO_E_CHANGE_FAILED;
                    }
                } else {
                    task->presence_logon = XO_STAGE_FAILED;
                    task->error = hr;
                    if (task == change_logon) {
                        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                            task->user_results[i] = task->users[i].hr;
                        }
                        task->status = XO_E_CHANGE_FAILED;
                        xnet_logon_end();
                        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
                            if (presence[i].messages) {
                                presence[i].messages->xnet_event_slot = 0;
                            }
                        }
                    } else {
                        hr = hr == XO_E_PRESENCE_BUSY
                                 ? XONLINE_E_LOGON_SERVERS_TOO_BUSY
                                 : XO_E_PRESENCE_LOGON_FAILED;
                        goto logon_failed;
                    }
                }
                goto finished;
            }
            task->presence_logon = XO_STAGE_DONE;
            task->state = XO_LOGON_SIGNATURE_KEY_START;
            again = TRUE;
            break;
        }
        case XO_LOGON_SIGNATURE_KEY_START: {
            // @hack redundant: signature_key_task set to 0, here and where
            // the POST fails, though it holds 0 at both
            task->signature_key_task = 0;
            int service = xo_find_service(task->services, XO_SERVICE_SIGNATURE);
            if (task != change_logon && service != -1) {
                i = SIGNATURE_KEY_RESPONSE_SIZE;
                hr = http_memory_post(
                    XO_SERVICE_SIGNATURE, SIGNATURE_KEY_THROTTLE_KIND,
                    SIGNATURE_KEY_PATH_TEXT, 0, &i, 0, 0, &i, 0,
                    SIGNATURE_KEY_TIMEOUT, task->context.event, TRUE,
                    &task->signature_key_task);
                if (hr < 0) {
                    services[service].result =
                        XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE;
                    task->signature_key_task = 0;
                    again = TRUE;
                }
            } else {
                again = TRUE;
            }
            task->state = XO_LOGON_SIGNATURE_KEY;
            break;
        }
        case XO_LOGON_SIGNATURE_KEY:
            if (task->signature_key_task) {
                hr = task_continue(task->signature_key_task);
                if (hr == XONLINETASK_S_RUNNING) {
                    break;
                }
                HRESULT result;
                if (hr == XONLINETASK_S_SUCCESS) {
                    BYTE *response;
                    http_results(task->signature_key_task, &response, &i, 0, 0,
                                 0, 0);
                    // @bug logic: nothing tests the response's length, which
                    // http_results puts in i. one shorter than signature_key
                    // is taken as valid, with old bytes of the POST's buffer
                    // for the rest
                    memcpy(&signature_key, response, sizeof(signature_key));
                    signature_key_valid = TRUE;
                    result = S_OK;
                } else {
                    result = XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE;
                }
                int service =
                    xo_find_service(task->services, XO_SERVICE_SIGNATURE);
                services[service].result = result;
                task_close(task->signature_key_task);
                task->signature_key_task = 0;
            } else {
                task->state = XO_LOGON_NAT_PROBE;
            }
            again = TRUE;
            break;
        case XO_LOGON_NAT_PROBE: {
            IN_ADDR address = {0};
            BOOL reset = FALSE, other_service = FALSE;
            // @hack type: the service loop declares a separate int n even
            // though i is available
            for (int n = 0; n < XO_SERVICES; n++) {
                if (services[n].info.dwServiceID == XO_SERVICE_NAT_PROBE) {
                    if (services[n].result < 0) {
                        break;
                    }
                    address.s_addr = services[n].info.serviceIP;
                    // @bug memory: a TGS result that is a success other than
                    // S_OK gives the service no ticket. the read is then
                    // through null, or through a ticket already freed
                    reset = services[n].ticket->service_count == 1;
                } else if (services[n].result >= 0) {
                    // @bug logic: an empty slot's result is S_FALSE, which
                    // counts here as another service. a logon that got only the
                    // probe's service then still makes the probe
                    other_service = TRUE;
                }
            }
            // @hack spelling: the address is kept in an IN_ADDR and copied into
            // XnIpAddr probe_address for the call instead of using one XnIpAddr
            XnIpAddr probe_address = address.s_addr;
            // XNet resets the probe's association after the probe where the
            // ticket serves nothing else
            if (address.s_addr && other_service &&
                xnet_nat_probe(probe_address, reset) == NAT_PROBE_PENDING) {
                SetEvent(task->context.event);
                break;
            }
            if (task == logon) {
                task->status = XONLINE_S_LOGON_CONNECTION_ESTABLISHED;
            } else {
                SetEvent(logon->context.event);
                task->status = XO_S_CHANGE_DONE;
            }
            memcpy(saved_users, task->users, sizeof(saved_users));
            users = saved_users;
            task->state = XO_LOGON_DONE;
            break;
        }
        case XO_LOGON_DONE:
            if (task == logon && task->status >= 0) {
                reason = 0;
                DWORD state = xnet_logon_poll(0, &reason);
                switch (state) {
                case LOGON_FAILED:
                    logon_on_drop(this, task, reason);
                    goto finished;
                case LOGON_DONE:
                    if (task->change_done == 1) {
                        task->change_done = 0;
                        if (change_logon && change_logon->context.event !=
                                                task->context.event) {
                            SetEvent(change_logon->context.event);
                        }
                    }
                    if (!change_logon || change_logon->state == XO_LOGON_DONE) {
                        messaging_poll(&task->context);
                    }
                    break;
                }
            }
            break;
        }
    } while (again);
    goto finished;
logon_failed:
    task->status = hr;
finished:
    // a logon that has connected or failed has no more use for its socket or
    // its presence task
    if (task->status) {
        task->result = task->status;
        if ((task->status & XO_E_LOGON_FAILURE_MASK) == XO_E_LOGON_FAILURES) {
            task->result = XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE;
        }
        task->state = XO_LOGON_DONE;
        if (task->presence_task) {
            task_close(&task->presence_task->context);
            task->presence_task = 0;
        }
        if (task->socket != INVALID_SOCKET) {
            closesocket(task->socket);
            task->socket = INVALID_SOCKET;
        }
        if (task->status < 0 && task == change_logon &&
            users == changed_users) {
            users = saved_users;
        }
    }
    return task->result;
}

// 20:32:36.358 UTC on 10 January 2002, as a FILETIME. while the clock reads
// earlier, the logon asks the TGS for the services' tickets
#define CACHED_SERVICE_TICKETS_CLOCK_MIN 0x01c19a15f088ea60UI64

#define LOGON_PORT 0xe904 // 1257, in network byte order

HRESULT CXo::logon_start(const XONLINE_USER *requested_users,
                         const DWORD *requested_services, DWORD service_count,
                         void *event, XONLINETASK_HANDLE *task)
{
    if (!this) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    // the services that bring in others, or that others bring in
    BOOL has_2 = FALSE, has_6 = FALSE, has_f = FALSE;
    BOOL has_messaging = FALSE, has_13 = FALSE, has_nat_probe = FALSE;
    XoLogonTask *logon_task = 0;
    HRESULT hr;
    if (!(XNetGetEthernetLinkStatus() & XNET_ETHERNET_LINK_ACTIVE)) {
        hr = XONLINE_E_LOGON_NO_NETWORK_CONNECTION;
        goto finish;
    }
    xnet_settings_apply_saved();
    logon_task =
        (XoLogonTask *)mem_alloc_zero(sizeof(XoLogonTask), LOGON_TASK_TAG);
    if (!logon_task) {
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    if (InterlockedCompareExchange((LONG volatile *)&logon, (LONG)logon_task,
                                   0)) {
        hr = XONLINE_E_TASK_BUSY;
        goto finish;
    }
    active_logon = logon;
    logon_task->upnp =
        (XoUpnpTask *)mem_alloc_zero(sizeof(XoUpnpTask), UPNP_TASK_TAG);
    if (!logon_task->upnp) {
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    // @bug memory: nothing holds count, here or below, to XO_SERVICES. more
    // services than that are written past the task's services
    int count = 0;
    int i, j;
    for (i = 0; i < (int)service_count; i++) {
        for (j = 0; j < count; j++) {
            if (logon_task->services[j].info.dwServiceID ==
                requested_services[i]) {
                break;
            }
        }
        if (j == count) {
            logon_task->services[count++].info.dwServiceID =
                requested_services[i];
            switch (requested_services[i]) {
            case 2:
                has_2 = TRUE;
                break;
            case 6:
                has_6 = TRUE;
                break;
            case 0xf:
                has_f = TRUE;
                break;
            case XO_SERVICE_MESSAGING:
                has_messaging = TRUE;
                break;
            case 0x13:
                has_13 = TRUE;
                break;
            case XO_SERVICE_NAT_PROBE:
                has_nat_probe = TRUE;
                break;
            }
        }
    }
    if (requested_users) {
        for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
            if (!requested_users[i].xuid.qwUserID) {
                continue;
            }
            logon_task->services[count++].info.dwServiceID =
                XO_SERVICE_PRESENCE;
            if (!has_messaging) {
                logon_task->services[count++].info.dwServiceID =
                    XO_SERVICE_MESSAGING;
                has_messaging = TRUE;
            }
            break;
        }
    }
    if (has_6 && !has_nat_probe) {
        logon_task->services[count++].info.dwServiceID = XO_SERVICE_NAT_PROBE;
    }
    if (has_13 && !has_2) {
        logon_task->services[count++].info.dwServiceID = 2;
        has_2 = TRUE;
    }
    if (has_messaging) {
        if (!has_2) {
            logon_task->services[count++].info.dwServiceID = 2;
        }
        if (!has_f) {
            logon_task->services[count++].info.dwServiceID = 0xf;
            has_f = TRUE;
        }
    }
    if (has_f) {
        logon_task->services[count++].info.dwServiceID = 0xe;
    }
    for (i = 0; i < count - 1; i++) {
        for (j = i + 1; j < count; j++) {
            if (logon_task->services[i].info.dwServiceID >
                logon_task->services[j].info.dwServiceID) {
                DWORD swap = logon_task->services[i].info.dwServiceID;
                logon_task->services[i].info.dwServiceID =
                    logon_task->services[j].info.dwServiceID;
                logon_task->services[j].info.dwServiceID = swap;
            }
        }
    }
    XoService *service = logon_task->services;
    for (i = 0; i < XO_SERVICES; i++, service++) {
        service->result = S_FALSE;
    }
    if (requested_users) {
        memcpy(logon_task->users, requested_users, sizeof(logon_task->users));
    } else {
        memset(logon_task->users, 0, sizeof(logon_task->users));
    }
    // a guest shares the id of a user who is no guest and must log on too
    for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        XONLINE_USER *user = &logon_task->users[i];
        if (user->xuid.qwUserID &&
            (user->xuid.dwUserFlags & XONLINE_USER_GUEST_MASK)) {
            user->xuid.dwUserFlags |= XO_USER_GUEST_FLAGS;
            for (j = 0; j < XONLINE_MAX_LOGON_USERS; j++) {
                if (logon_task->users[j].xuid.qwUserID == user->xuid.qwUserID &&
                    !(logon_task->users[j].xuid.dwUserFlags &
                      XONLINE_USER_GUEST_MASK)) {
                    break;
                }
            }
            if (j == XONLINE_MAX_LOGON_USERS) {
                hr = XONLINE_E_NO_GUEST_ACCESS;
                goto finish;
            }
        }
    }
    // gather the users' accounts, each once, ordered by id
    logon_user_count = 0;
    for (i = 0; i < XONLINE_MAX_LOGON_USERS; i++) {
        XONLINE_USER *user = &logon_task->users[i];
        if (user->xuid.qwUserID) {
            for (j = 0; j < (int)logon_user_count; j++) {
                if (logon_stored_users[j]->xuid.qwUserID ==
                    user->xuid.qwUserID) {
                    break;
                }
            }
            if (j == (int)logon_user_count) {
                logon_stored_users[logon_user_count++] = (XoStoredUser *)user;
            }
        }
    }
    for (i = 0; i < (int)logon_user_count - 1; i++) {
        for (j = i + 1; j < (int)logon_user_count; j++) {
            if (logon_stored_users[i]->xuid.qwUserID >
                logon_stored_users[j]->xuid.qwUserID) {
                XoStoredUser *swap = logon_stored_users[i];
                logon_stored_users[i] = logon_stored_users[j];
                logon_stored_users[j] = swap;
            }
        }
    }
    task_context_init(&logon_task->context);
    // @hack redundant: the result and status set to the
    // XONLINETASK_S_RUNNING and 0 that mem_alloc_zero leaves
    logon_task->result = XONLINETASK_S_RUNNING;
    logon_task->status = 0;
    logon_task->socket = INVALID_SOCKET;
    logon_task->context.continue_task = &CXo::logon_continue;
    logon_task->context.close_task = &CXo::logon_close;
    logon_task->reuse_machine_account = TRUE;
    logon_task->account_ticket_cached_only = TRUE;
    logon_task->service_tickets_cached_only = TRUE;
    if (next_logon_uncached) {
        logon_task->account_ticket_cached_only = FALSE;
        logon_task->service_tickets_cached_only = FALSE;
        logon_task->no_stale_tickets = TRUE;
        next_logon_uncached = FALSE;
    }
    ULONGLONG now;
    GetSystemTimeAsFileTime((FILETIME *)&now);
    if (now < CACHED_SERVICE_TICKETS_CLOCK_MIN) {
        logon_task->service_tickets_cached_only = FALSE;
    }
    void *task_event = event;
    if (!task_event) {
        task_event = CreateEventA(0, FALSE, FALSE, 0);
        logon_event = task_event;
        if (!task_event) {
            logon_task->out_of_memory = 1;
            hr = XONLINE_E_OUT_OF_MEMORY;
            goto finish;
        }
    }
    logon_task->context.event = task_event;
    logon_task->state = XO_LOGON_ADDRESS;
    *task = &logon_task->context;
    if (account_ticket_cache.state == XO_CACHE_SLOT_NONE ||
        account_ticket_cache.state == XO_CACHE_SLOT_CLOSED) {
        hr =
            cache_open(XO_CACHE_ACCOUNT_TICKETS, 0, event, FALSE,
                       &account_ticket_cache.cache, &account_ticket_cache.task);
        if (hr < 0) {
            account_ticket_cache_close();
        } else {
            account_ticket_cache.state = XO_CACHE_SLOT_OPENING;
        }
    }
    if (service_ticket_cache.state == XO_CACHE_SLOT_NONE ||
        service_ticket_cache.state == XO_CACHE_SLOT_CLOSED) {
        hr =
            cache_open(XO_CACHE_SERVICE_TICKETS, 0, event, FALSE,
                       &service_ticket_cache.cache, &service_ticket_cache.task);
        if (hr < 0) {
            service_ticket_cache_close();
        } else {
            service_ticket_cache.state = XO_CACHE_SLOT_OPENING;
        }
    }
    logon_task->socket = socket(AF_INET, SOCK_DGRAM, 0);
    if (logon_task->socket == INVALID_SOCKET) {
        logon_task->machine_account_exchange = XO_EXCHANGE_SEND_FAILED;
        logon_task->account_ticket_exchange = XO_EXCHANGE_SEND_FAILED;
        logon_task->service_tickets_exchange = XO_EXCHANGE_SEND_FAILED;
        logon_task->error = WSAGetLastError();
        // @bug logic: the failure goes to result, but the finish tests hr.
        // that holds what the last cache open returned, and is unset where
        // neither ran. where it is a success, the start succeeds, and the
        // logon runs on with no presence task. the bind's failure below is
        // the same
        logon_task->result = XONLINE_E_INTERNAL_ERROR;
        goto finish;
    }
    sockaddr_in address;
    address.sin_family = AF_INET;
    address.sin_addr.S_un.S_addr = 0;
    address.sin_port = LOGON_PORT;
    SOCKET bound_socket = logon_task->socket;
    if (bind(bound_socket, (const sockaddr *)&address, sizeof(address)) != 0) {
        logon_task->machine_account_exchange = XO_EXCHANGE_SEND_FAILED;
        logon_task->account_ticket_exchange = XO_EXCHANGE_SEND_FAILED;
        logon_task->service_tickets_exchange = XO_EXCHANGE_SEND_FAILED;
        logon_task->error = WSAGetLastError();
        logon_task->result = XONLINE_E_INTERNAL_ERROR;
        goto finish;
    }
    // the option takes only the object as its value. it lets the socket reach
    // addresses that aren't secure, as the KDC's are
    setsockopt(logon_task->socket, SOL_SOCKET, SO_XNET_INSECURE,
               (const char *)this, sizeof(DWORD));
    if (presence_startup() < 0) {
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    if (presence_logon_start(logon_task->users, logon_task->context.event,
                             &logon_task->presence_task) < 0) {
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    logon_continue(&logon_task->context);
    hr = S_OK;
finish:
    if (hr < 0) {
        *task = 0;
        if (logon_task) {
            if (logon_task->upnp) {
                mem_free(logon_task->upnp, UPNP_TASK_TAG);
            }
            if (logon == logon_task) {
                logon = 0;
                active_logon = 0;
            }
            // @bug memory: neither the socket nor the event made above is
            // closed. the socket is lost at once, and the event when a later
            // start makes its own
            mem_free(logon_task, LOGON_TASK_TAG);
        }
    }
    return hr;
}
