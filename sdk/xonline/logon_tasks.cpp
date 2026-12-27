// logon tasks that look up a server, make an AS request and ask for the console
// machine account. this file also holds what a ticket task hands over, the
// logon results and users, the code that closes the logon caches, and the seal
// on a ticket key

#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <winsockx.h>
#include <xonline.h>
#include "xapi/image.h"
#include "xboxkrnl/console.h"
#include "xboxkrnl/crypto.h"
#include "xboxkrnl/types.h"
#include "xnet/xnet.h"
#include "xonline/cache.h"
#include "xonline/client.h"
#include "xonline/io_task.h"
#include "xonline/kerberos.h"
#include "xonline/launch.h"
#include "xonline/logon.h"
#include "xonline/section.h"
#include "xonline/task.h"
#include "xonline/users.h"
#include "xonline/logon_tasks/text.inc"
#include "xonline/logon_tasks/values.inc"

DWORD xo_kerberos_sends = KERBEROS_SENDS_INITIAL;

// as xo_kerberos_sends and xo_kerberos_timeouts, for the machine account
DWORD xo_machine_account_sends = MACHINE_ACCOUNT_SENDS_INITIAL;

DWORD xo_kerberos_timeouts[6] = {
#include "xonline/logon_tasks/xo_kerberos_timeouts.inc"
};

DWORD xo_machine_account_timeouts[6] = {
#include "xonline/logon_tasks/xo_machine_account_timeouts.inc"
};

// its HMAC of the hard disk's key is the RC4 key of the online key in the
// factory's settings
extern const BYTE xo_online_key_seed[16] = {
#include "xonline/logon_tasks/xo_online_key_seed.inc"
};

// the online key of machine_account_send's development identity
extern const BYTE xo_development_online_key[16] = {
#include "xonline/logon_tasks/xo_development_online_key.inc"
};

// the realm of a request for a machine account, with its null
extern const BYTE xo_machine_account_realm[14] = {
#include "xonline/logon_tasks/xo_machine_account_realm.inc"
};

// the hard disk key of a console that has none
extern const BYTE xo_blank_hd_key[16] = {
#include "xonline/logon_tasks/xo_blank_hd_key.inc"
};

HRESULT CXo::lookup_task_results(XONLINETASK_HANDLE handle, XNDNS **dns)
{
    XoLookupTask *task = (XoLookupTask *)handle;
    if (task->result == XONLINETASK_S_SUCCESS) {
        *dns = &task->server->dns;
    } else {
        *dns = 0;
    }
    return task->result;
}

HRESULT CXo::as_request_take(XONLINETASK_HANDLE handle,
                             XoAccountTicket **ticket)
{
    XoAsRequestTask *task = (XoAsRequestTask *)handle;
    if (task->result == XONLINETASK_S_SUCCESS) {
        if (task->ticket->chained != 0) {
            heap_free(task->ticket->chained);
            task->ticket->chained = 0;
        }
        *ticket = task->ticket;
        task->ticket = 0;
    } else {
        *ticket = 0;
    }
    return task->result;
}

void CXo::account_ticket_close(XONLINETASK_HANDLE handle)
{
    XoAccountTicketTask *task = (XoAccountTicketTask *)handle;
    if (task->as_request != 0) {
        task_close(task->as_request);
    }
    if (task->stale != 0) {
        heap_free(task->stale);
    }
    if (task->ticket != 0) {
        heap_free(task->ticket);
    }
    heap_free(task);
}

HRESULT CXo::account_ticket_take(XONLINETASK_HANDLE handle,
                                 XoAccountTicket **ticket, DWORD *cached)
{
    XoAccountTicketTask *task = (XoAccountTicketTask *)handle;
    if (task->result == XONLINETASK_S_SUCCESS) {
        *cached = task->cached;
        *ticket = task->ticket;
        task->ticket = 0;
    } else {
        *ticket = 0;
    }
    return task->result;
}

HRESULT CXo::service_tickets_take(XONLINETASK_HANDLE handle,
                                  XoServiceTicket **ticket, DWORD *cached)
{
    XoServiceTicketTask *task = (XoServiceTicketTask *)handle;
    if (task->result == XONLINETASK_S_SUCCESS) {
        *cached = task->cached;
        *ticket = task->ticket;
        task->ticket = 0;
    } else {
        *ticket = 0;
    }
    return task->result;
}

void CXo::logon_tickets_free(XoLogonTask *logon)
{
    // @bug memory: each service keeps its pointer to its freed ticket. one
    // that the next TGS request fails still has it at XO_LOGON_APPLY, which
    // copies it into CXo::services. service_key_exchange_for_xnet then gives
    // XNet the freed ticket's keys
    for (DWORD i = 0; i < logon->ticket_count; i++) {
        heap_free(logon->tickets[i]);
    }
    logon->ticket_count = 0;
    for (int i = 0; i < XO_SERVICES; i++) {
        logon->services[i].result = S_FALSE;
    }
}

HRESULT CXo::logon_results(XONLINETASK_HANDLE task)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    return ((XoResultTask *)task)->result;
}

XONLINE_USER *CXo::logon_users()
{
    if (this == 0) {
        return 0;
    }
    return users;
}

int CXo::logon_user_find(ULONGLONG id)
{
    XONLINE_USER *user = users;
    for (unsigned int i = 0; i < XONLINE_MAX_LOGON_USERS; i++, user++) {
        if (user->xuid.qwUserID == id &&
            (user->xuid.dwUserFlags & XONLINE_USER_GUEST_MASK) == 0) {
            return i;
        }
    }
    return -1;
}

HRESULT CXo::dash_logon_info_fill(XoDashLogonInfo *info)
{
    if (this == 0) {
        return XONLINE_E_NOT_INITIALIZED;
    }
    HRESULT hr = S_OK;
    if (logon == 0) {
        hr = XONLINE_E_NO_SESSION;
    } else {
        memset(info, 0, sizeof(*info));
        info->type = XO_DASH_LOGON_INFO_TYPE;
        info->version = XO_DASH_LOGON_INFO_VERSION;
        info->size = sizeof(*info);
        // a logon that hasn't connected has only the users it was asked for
        if (users != 0) {
            memcpy(info->users, users, sizeof(info->users));
        } else {
            memcpy(info->users, logon->users, sizeof(info->users));
        }
        DWORD *services = info->services;
        DWORD count = 0;
        for (DWORD i = 0; i < XO_SERVICES; i++) {
            DWORD id = logon->services[i].info.dwServiceID;
            if (id != 0 && id != XO_SERVICE_PRESENCE && id != 0xe) {
                services[count++] = id;
            }
        }
    }
    return hr;
}

void CXo::users_cache_close()
{
    if (users_cache.task != 0) {
        task_close(users_cache.task);
        users_cache.task = 0;
    }
    if (users_cache.cache != 0) {
        cache_close(users_cache.cache);
        users_cache.cache = 0;
    }
    users_cache.state = XO_CACHE_SLOT_CLOSED;
}

void CXo::account_ticket_cache_close()
{
    if (account_ticket_cache.task != 0) {
        task_close(account_ticket_cache.task);
        account_ticket_cache.task = 0;
    }
    if (account_ticket_cache.cache != 0) {
        cache_close(account_ticket_cache.cache);
        account_ticket_cache.cache = 0;
    }
    account_ticket_cache.state = XO_CACHE_SLOT_CLOSED;
}

void CXo::service_ticket_cache_close()
{
    if (service_ticket_cache.task != 0) {
        task_close(service_ticket_cache.task);
        service_ticket_cache.task = 0;
    }
    if (service_ticket_cache.cache != 0) {
        cache_close(service_ticket_cache.cache);
        service_ticket_cache.cache = 0;
    }
    service_ticket_cache.state = XO_CACHE_SLOT_CLOSED;
}

void CXo::ticket_key_seal(BYTE *key, BYTE *signature)
{
    XcHMAC((const BYTE *)TICKET_SIGNATURE_KEY_TEXT, XO_KEY_SIZE, key,
           XO_KEY_SIZE, 0, 0, signature);
    for (DWORD i = 0; i < logon_user_count; i++) {
        xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT,
                     logon_stored_users[i]->key, USER_KEY_CHAIN_TEXT, key,
                     XC_SERVICE_ENCRYPT);
    }
    xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT, XboxHDKey,
                 HD_KEY_CHAIN_TEXT, key, XC_SERVICE_ENCRYPT);
}

BOOL CXo::ticket_key_unseal(BYTE *key, BYTE *signature)
{
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT, XboxHDKey,
                 HD_KEY_CHAIN_TEXT, key, XC_SERVICE_DECRYPT);
    for (int i = logon_user_count - 1; i >= 0; i--) {
        xo_key_crypt(CIPHER_SEED_0_TEXT, CIPHER_SEED_1_TEXT,
                     logon_stored_users[i]->key, USER_KEY_CHAIN_TEXT, key,
                     XC_SERVICE_DECRYPT);
    }
    XcHMAC((const BYTE *)TICKET_SIGNATURE_KEY_TEXT, XO_KEY_SIZE, key,
           XO_KEY_SIZE, 0, 0, digest);
    return memcmp(digest, signature, sizeof(digest)) == 0;
}

HRESULT CXo::lookup_task_continue(XONLINETASK_HANDLE handle)
{
    XoLookupTask *task = (XoLookupTask *)handle;
    XoServer *server = task->server;
    XNDNS *dns = task->dns;
    if (task->result == XONLINETASK_S_RUNNING) {
        if (dns == 0) {
            // another task runs the lookup
            DWORD state = server->state;
            if (state >= XO_LOOKUP_FOUND) {
                task->result = XONLINETASK_S_SUCCESS;
            } else if (state == XO_LOOKUP_TIMED_OUT) {
                task->result = XO_E_LOOKUP_TIMED_OUT;
            } else if (state == XO_LOOKUP_FAILED) {
                task->result = XO_E_LOOKUP_FAILED;
            }
        } else if (dns->iStatus != WSAEINPROGRESS) {
            if (dns->iStatus == 0) {
                memcpy(&server->dns, dns, sizeof(server->dns));
                server->state = XO_LOOKUP_FOUND;
                task->result = XONLINETASK_S_SUCCESS;
            } else if (dns->iStatus == WSAETIMEDOUT) {
                active_logon->error = WSAETIMEDOUT;
                server->state = XO_LOOKUP_TIMED_OUT;
                task->result = XO_E_LOOKUP_TIMED_OUT;
            } else {
                active_logon->error = dns->iStatus;
                server->state = XO_LOOKUP_FAILED;
                task->result = XO_E_LOOKUP_FAILED;
            }
            task->dns = 0;
            XNetDnsRelease(dns);
        }
    }
    return task->result;
}

void CXo::lookup_task_close(XONLINETASK_HANDLE handle)
{
    XoLookupTask *task = (XoLookupTask *)handle;
    XNDNS *dns = task->dns;
    if (task->result == XONLINETASK_S_RUNNING) {
        if (dns != 0) {
            XNetDnsRelease(dns);
            task->server->state = XO_LOOKUP_NONE;
        }
        task->result = XO_E_LOOKUP_TIMED_OUT;
    }
    task->dns = 0;
    task->server = 0;
}

HRESULT CXo::lookup_task_start(int index, void *event, XoLookupTask *task)
{
    HRESULT hr = S_OK;
    memset(task, 0, sizeof(*task));
    XoServer *server = &servers[index];
    task_context_init(&task->context);
    // @hack redundant: task->result gets XONLINETASK_S_RUNNING again after the
    // memset. the memset already leaves that value
    task->result = XONLINETASK_S_RUNNING;
    task->context.continue_task = &CXo::lookup_task_continue;
    task->context.close_task = &CXo::lookup_task_close;
    task->server = server;
    for (;;) {
        DWORD state = InterlockedCompareExchange(
            &server->state, XO_LOOKUP_RUNNING, XO_LOOKUP_NONE);
        switch (state) {
        case XO_LOOKUP_NONE: {
            task->context.event = event;
            HRESULT error = XNetDnsLookup(server->name, event, &task->dns);
            if (error != 0 || task->dns == 0) {
                server->state = XO_LOOKUP_FAILED;
                task->dns = 0;
                error = XO_E_LOOKUP_FAILED;
            }
            hr = error;
            task->result = error;
            break;
        }
        case XO_LOOKUP_RUNNING:
            // @hack redundant: the XO_LOOKUP_RUNNING case sets task->result and
            // hr to the values they already hold instead of only breaking
            task->result = XONLINETASK_S_RUNNING;
            hr = S_OK;
            break;
        case XO_LOOKUP_TIMED_OUT:
            InterlockedCompareExchange(&server->state, XO_LOOKUP_NONE,
                                       XO_LOOKUP_TIMED_OUT);
            continue;
        case XO_LOOKUP_FAILED:
            InterlockedCompareExchange(&server->state, XO_LOOKUP_NONE,
                                       XO_LOOKUP_FAILED);
            continue;
        case XO_LOOKUP_FOUND:
        case 5: // nothing sets it
            task->result = XONLINETASK_S_SUCCESS;
            // @hack redundant: hr set to the S_OK it holds already
            hr = S_OK;
            break;
        }
        break;
    }
    return hr;
}

// build the request, send it, and start the wait for its reply. each send
// that goes unanswered moves the next one on to the server's next address
HRESULT CXo::as_request_send(XoAsRequestTask *task)
{
    BYTE request[XO_KERB_MESSAGE_SIZE];
    DWORD length = sizeof(request);
    HRESULT hr = kerb_as_request_build(task->for_machine, task->account,
                                       request, &length, task->ticket);
    if (hr < 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
    } else {
        sockaddr_in to;
        WSABUF buffer;
        to.sin_family = AF_INET;
        to.sin_addr.S_un.S_addr =
            task->dns->aina[task->unanswered_sends % task->dns->cina];
        buffer.len = length;
        buffer.buf = (char *)request;
        task->overlapped.hEvent = task->context.event;
        to.sin_port = XO_KDC_PORT;
        SOCKET socket = active_logon->socket;
        if (WSASendTo(socket, &buffer, 1, &length, 0, (const sockaddr *)&to,
                      sizeof(to), &task->overlapped, 0) == SOCKET_ERROR) {
            active_logon->account_ticket_exchange = XO_EXCHANGE_SEND_FAILED;
            active_logon->error = WSAGetLastError();
            hr = XO_E_AS_FAILED;
        } else {
            active_logon->account_ticket_exchange = XO_EXCHANGE_SENT;
            task->deadline =
                GetTickCount() + xo_kerberos_timeouts[task->unanswered_sends];
            xnet_event_timer_set(&task->timer, task->context.event,
                                 xo_kerberos_timeouts[task->unanswered_sends]);
        }
    }
    return hr;
}

HRESULT CXo::as_request_continue(XONLINETASK_HANDLE handle)
{
    XoAsRequestTask *task = (XoAsRequestTask *)handle;
    HRESULT hr;
    switch (task->state) {
    case XO_KERB_SERVER_LOOKUP:
        hr = lookup_task_continue(&task->lookup.context);
        if (hr == XONLINETASK_S_SUCCESS) {
            lookup_task_results(&task->lookup.context, &task->dns);
            active_logon->account_lookup = XO_STAGE_DONE;
            task->reply_buffer.len = sizeof(task->reply);
            task->reply_buffer.buf = (char *)task->reply;
            socket_task_transfer_init(active_logon->socket, &task->reply_buffer,
                                      1, 0, task->context.event,
                                      &task->receive);
            hr = as_request_send(task);
            if (hr < 0) {
                task->result = hr;
            } else {
                hr = socket_task_transfer(&task->receive, FALSE);
                if (hr < 0) {
                    active_logon->account_ticket_exchange =
                        XO_EXCHANGE_SEND_FAILED;
                    active_logon->error = hr;
                    task->result = XO_E_AS_FAILED;
                } else {
                    task->state = XO_KERB_RECEIVE;
                }
            }
        } else if (hr < 0) {
            active_logon->account_lookup = XO_STAGE_FAILED;
            task->result = hr;
        }
        break;
    case XO_KERB_RECEIVE:
        hr = task_continue(&task->receive.context);
        if (hr == XONLINETASK_S_SUCCESS) {
            goto reply_received;
        }
        if (hr < 0) {
            active_logon->account_ticket_exchange = XO_EXCHANGE_RECEIVE_FAILED;
            active_logon->error = hr;
            task->result = XO_E_AS_FAILED;
            break;
        }
        // @bug arithmetic: within seconds of GetTickCount's wrap, every 49.7
        // days, deadline wraps and this test holds at once. the task can then
        // fail without waiting for a reply
        if (GetTickCount() >= task->deadline) {
            task->unanswered_sends++;
            if (task->unanswered_sends >= xo_kerberos_sends) {
                active_logon->account_ticket_exchange = XO_EXCHANGE_NO_REPLY;
                task->result = XO_E_AS_NO_REPLY;
            } else {
                hr = as_request_send(task);
                if (hr < 0) {
                    task->result = hr;
                }
            }
        }
        break;
    reply_received:
        DWORD received = 0;
        socket_task_results(&task->receive, &received, 0, 0);
        NTSTATUS status =
            kerb_as_reply_read(task->reply, received, task->ticket);
        DWORD code = HRESULT_CODE(status);
        if (code == KRB_AP_ERR_SKEW || code == KDC_ERR_PREAUTH_REQUIRED) {
            if (task->retries < XO_KERB_RETRIES) {
                task->retries++;
                hr = as_request_send(task);
                if (hr < 0) {
                    task->result = hr;
                    break;
                }
            } else {
                active_logon->account_ticket_exchange = XO_EXCHANGE_REFUSED;
                active_logon->error = status;
                task->result = XO_E_AS_FAILED;
                break;
            }
        } else if (status != STATUS_LOGON_FAILURE) {
            if (status == STATUS_INSUFFICIENT_RESOURCES) {
                active_logon->account_ticket_exchange =
                    XO_EXCHANGE_OUT_OF_MEMORY;
                task->result = XONLINE_E_OUT_OF_MEMORY;
            } else if (status < 0) {
                active_logon->account_ticket_exchange = XO_EXCHANGE_REFUSED;
                active_logon->error = status;
                if (task->for_machine == 0 &&
                    (code == KDC_ERR_C_PRINCIPAL_UNKNOWN ||
                     code == KDC_ERR_PREAUTH_FAILED)) {
                    active_logon->user_refused = 1;
                    task->result = XONLINE_E_LOGON_INVALID_USER;
                } else {
                    task->result = XO_E_AS_FAILED;
                }
            } else {
                active_logon->account_ticket_exchange = XO_EXCHANGE_DONE;
                // @hack redundant: this branch sets task->state to
                // XO_KERB_DONE, then the test after the switch sets it again.
                // the later store covers this path
                task->state = XO_KERB_DONE;
                task->result = XONLINETASK_S_SUCCESS;
                if (task->ticket->machine_account != 0) {
                    heap_free(task->ticket->machine_account);
                    task->ticket->machine_account = 0;
                }
            }
            break;
        }
        // receive again, after a request sent again or a reply that
        // kerb_as_reply_read couldn't use
        hr = socket_task_transfer(&task->receive, FALSE);
        if (hr < 0) {
            active_logon->account_ticket_exchange = XO_EXCHANGE_SEND_FAILED;
            active_logon->error = hr;
            task->result = XO_E_AS_FAILED;
        }
        break;
    }
    if (task->result != XONLINETASK_S_RUNNING) {
        task->state = XO_KERB_DONE;
    }
    return task->result;
}

void CXo::as_request_close(XONLINETASK_HANDLE handle)
{
    XoAsRequestTask *task = (XoAsRequestTask *)handle;
    if (task->lookup.server != 0) {
        task_close(&task->lookup.context);
    }
    if (active_logon->socket != INVALID_SOCKET) {
        WSACancelOverlappedIO(active_logon->socket);
    }
    if (task->ticket != 0) {
        if (task->ticket->machine_account != 0) {
            heap_free(task->ticket->machine_account);
        }
        if (task->ticket->chained != 0) {
            heap_free(task->ticket->chained);
        }
        heap_free(task->ticket);
    }
    xnet_event_timer_set(&task->timer, 0, INFINITE);
    heap_free(task);
}

#define AS_REQUEST_TAG 0x2015 // an XoAsRequestTask's heap tag

HRESULT CXo::as_request_start(BOOL for_machine, XoAccountTicket *chained,
                              XoStoredUser *account, void *event,
                              XONLINETASK_HANDLE *task)
{
    HRESULT hr;
    XoAsRequestTask *request = (XoAsRequestTask *)heap_alloc_zero(
        sizeof(XoAsRequestTask), AS_REQUEST_TAG);
    if (request == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    task_context_init(&request->context);
    request->context.continue_task = &CXo::as_request_continue;
    request->context.close_task = &CXo::as_request_close;
    request->context.event = event;
    // @hack redundant: request->result gets XONLINETASK_S_RUNNING after
    // heap_alloc_zero already leaves that value there
    request->result = XONLINETASK_S_RUNNING;
    request->account = (XONLINE_USER *)account;
    request->for_machine = for_machine;
    request->ticket = (XoAccountTicket *)heap_alloc_zero(
        sizeof(XoAccountTicket), XO_ACCOUNT_TICKET_TAG);
    if (request->ticket == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    request->ticket->machine_id = machine.xuid.qwUserID;
    request->ticket->chained = chained;
    hr = lookup_task_start(XO_SERVER_AS, event, &request->lookup);
    active_logon->account_lookup = XO_STAGE_STARTED;
    request->state = XO_KERB_SERVER_LOOKUP;
    as_request_continue(&request->context);
    *task = &request->context;
finish:
    if (hr < 0) {
        *task = 0;
        if (request != 0) {
            if (request->lookup.server != 0) {
                task_close(&request->lookup.context);
            }
            // @bug memory: a lookup that can't begin leaks request's ticket
            heap_free(request);
        }
    }
    return hr;
}

// make the console's identity, send the request for its machine account, and
// start the wait for its reply. the server's address moves on as
// as_request_send's does
HRESULT CXo::machine_account_send(XoMachineAccountTask *task)
{
    struct {
        BYTE checksum[4];
        char serial[sizeof(serial_number)];
        BYTE unk_10[8];
        BYTE online_key[XO_KEY_SIZE];
        BYTE unk_28[8];
    } factory;
    BYTE digest[XC_SERVICE_DIGEST_SIZE];
    BYTE request[XO_KERB_MESSAGE_SIZE];
    DWORD length = sizeof(request);
    DWORD type;
    DWORD returned;
    HRESULT hr = S_OK;

    // the console's identity is its serial number and its online key. the
    // factory's settings keep the key under RC4. a development kit, or a
    // console without a serial number, an online key or a hard disk key, gets a
    // development identity where the title's certificate names an online
    // service
    BOOL development = FALSE;
    if (serial_number_read(factory.serial) < 0) {
        development = TRUE;
    }
    if (XboxHardwareInfo.Flags & XBOX_HW_FLAG_DEVKIT_KERNEL) {
        development = TRUE;
    }
    if (!development &&
        memcmp(XboxHDKey, xo_blank_hd_key, sizeof(xo_blank_hd_key)) != 0 &&
        ExQueryNonVolatileSetting(XC_FACTORY_ONLINE_KEY, &type,
                                  factory.online_key,
                                  sizeof(factory.online_key), &returned) == 0) {
        XcHMAC(xo_online_key_seed, XO_KEY_SIZE, XboxHDKey, XO_KEY_SIZE, 0, 0,
               digest);
        BYTE cipher[XC_RC4_STATE_SIZE];
        XcRC4Key(cipher, sizeof(digest), digest);
        XcRC4Crypt(cipher, sizeof(factory.online_key), factory.online_key);
    } else if (XeImageHeader()->certificate->online_service != 0) {
        // a development identity's serial number is made of an HMAC of the
        // console's Ethernet address, with 9 for its ninth and tenth digits
        XNADDR address;
        XNetGetTitleXnAddr(&address);
        XcHMAC((const BYTE *)serial_number, sizeof(serial_number),
               address.abEnet, sizeof(address.abEnet), 0, 0, digest);
        for (DWORD i = 0; i < sizeof(factory.serial); i++) {
            factory.serial[i] = digest[i] % 10 + '0';
        }
        // @hack spelling: set the tenth digit before the ninth, reversing their
        // order in the serial number
        factory.serial[9] = '9';
        factory.serial[8] = '9';
        memcpy(factory.online_key, xo_development_online_key,
               sizeof(factory.online_key));
    } else {
        hr = XO_E_MACHINE_ACCOUNT_REFUSED;
    }
    if (hr < 0) {
        active_logon->no_identity = 1;
        goto done;
    }
    XONLINE_USER identity;
    memset(&identity, 0, sizeof(identity));
    memcpy(identity.szGamertag, factory.serial, sizeof(factory.serial));
    memcpy(identity.key, factory.online_key, sizeof(factory.online_key));
    memcpy(identity.kerberosRealm, xo_machine_account_realm,
           sizeof(xo_machine_account_realm));
    if (task->ticket == 0) {
        task->ticket = (XoAccountTicket *)heap_alloc_zero(
            sizeof(XoAccountTicket), XO_ACCOUNT_TICKET_TAG);
        if (task->ticket == 0) {
            active_logon->out_of_memory = 1;
            hr = XONLINE_E_OUT_OF_MEMORY;
            goto done;
        }
    }
    hr =
        kerb_as_request_build(FALSE, &identity, request, &length, task->ticket);
    if (hr < 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto done;
    }
    sockaddr_in to;
    WSABUF buffer;
    to.sin_family = AF_INET;
    to.sin_addr.S_un.S_addr =
        task->dns->aina[task->unanswered_sends % task->dns->cina];
    buffer.len = length;
    buffer.buf = (char *)request;
    task->overlapped.hEvent = task->context.event;
    to.sin_port = XO_KDC_PORT;
    SOCKET socket = active_logon->socket;
    if (WSASendTo(socket, &buffer, 1, &length, 0, (const sockaddr *)&to,
                  sizeof(to), &task->overlapped, 0) == SOCKET_ERROR) {
        active_logon->machine_account_exchange = XO_EXCHANGE_SEND_FAILED;
        active_logon->error = WSAGetLastError();
        hr = XO_E_MACHINE_ACCOUNT_FAILED;
    } else {
        active_logon->machine_account_exchange = XO_EXCHANGE_SENT;
        task->deadline = GetTickCount() +
                         xo_machine_account_timeouts[task->unanswered_sends];
        xnet_event_timer_set(
            &task->timer, task->context.event,
            xo_machine_account_timeouts[task->unanswered_sends]);
    }
done:
    return hr;
}

#define SAVED_WAIT_TIME 2000 // ms, once the machine account is saved

HRESULT CXo::machine_account_continue(XONLINETASK_HANDLE handle)
{
    XoMachineAccountTask *task = (XoMachineAccountTask *)handle;
    HRESULT hr;
    switch (task->state) {
    case XO_KERB_SAVED_WAIT:
        if (GetTickCount() >= task->deadline) {
            // @hack redundant: the deadline branch sets XO_KERB_DONE, which the
            // test after the switch sets again. removing this store leaves that
            // test to set the state
            task->state = XO_KERB_DONE;
            task->result = XONLINETASK_S_SUCCESS;
        }
        break;
    case XO_KERB_RECEIVE:
        hr = task_continue(&task->receive.context);
        if (hr == XONLINETASK_S_SUCCESS) {
            DWORD received = 0;
            socket_task_results(&task->receive, &received, 0, 0);
            NTSTATUS status =
                kerb_as_reply_read(task->reply, received, task->ticket);
            if (HRESULT_CODE(status) == KRB_AP_ERR_SKEW ||
                HRESULT_CODE(status) == KDC_ERR_PREAUTH_REQUIRED) {
                if (task->retries < XO_KERB_RETRIES) {
                    task->retries++;
                    hr = machine_account_send(task);
                    if (hr < 0) {
                        task->result = hr;
                        break;
                    }
                    goto receive;
                }
                active_logon->machine_account_exchange = XO_EXCHANGE_REFUSED;
                active_logon->error = status;
                task->result = XO_E_MACHINE_ACCOUNT_FAILED;
                break;
            }
            // drop a reply that kerb_as_reply_read can't use
            // @hack spelling: the resend path uses goto to reach the receive
            // inside this arm. one receive after the tests removes the jump
            if (status == STATUS_LOGON_FAILURE) {
            receive:
                hr = socket_task_transfer(&task->receive, FALSE);
                if (hr < 0) {
                    active_logon->machine_account_exchange =
                        XO_EXCHANGE_SEND_FAILED;
                    active_logon->error = hr;
                    task->result = XO_E_MACHINE_ACCOUNT_FAILED;
                }
                break;
            }
            if (status == STATUS_INSUFFICIENT_RESOURCES) {
                active_logon->machine_account_exchange =
                    XO_EXCHANGE_OUT_OF_MEMORY;
                task->result = XONLINE_E_OUT_OF_MEMORY;
                break;
            }
            if (status < 0) {
                active_logon->machine_account_exchange = XO_EXCHANGE_REFUSED;
                active_logon->error = status;
                if (HRESULT_CODE(status) == KDC_ERR_PREAUTH_FAILED ||
                    HRESULT_CODE(status) == KDC_ERR_C_PRINCIPAL_UNKNOWN ||
                    HRESULT_CODE(status) == KDC_ERR_CLIENT_REVOKED) {
                    active_logon->account_refused = 1;
                    task->result = XO_E_MACHINE_ACCOUNT_REFUSED;
                } else {
                    task->result = XO_E_MACHINE_ACCOUNT_FAILED;
                }
                break;
            }
            if (task->ticket->machine_account == 0) {
                active_logon->machine_account_exchange = XO_EXCHANGE_REFUSED;
                active_logon->error = XO_E_MACHINE_ACCOUNT_FAILED;
                task->result = XO_E_MACHINE_ACCOUNT_FAILED;
                break;
            }
            machine.xuid.qwUserID = task->ticket->machine_account->machine_id;
            memcpy(machine.szGamertag, task->ticket->machine_account->gamertag,
                   sizeof(machine.szGamertag));
            memcpy(machine.domain, task->ticket->machine_account->domain,
                   sizeof(machine.domain));
            memcpy(machine.kerberosRealm, task->ticket->machine_account->realm,
                   sizeof(machine.kerberosRealm));
            memcpy(machine.key, task->ticket->machine_account->key,
                   sizeof(machine.key));
            if (!machine_account_save()) {
                active_logon->machine_account_exchange = XO_EXCHANGE_REFUSED;
                active_logon->error = XONLINE_E_IO_ERROR;
                task->result = XONLINE_E_IO_ERROR;
                break;
            }
            active_logon->machine_account_exchange = XO_EXCHANGE_DONE;
            task->state = XO_KERB_SAVED_WAIT;
            task->deadline = GetTickCount() + SAVED_WAIT_TIME;
            xnet_event_timer_set(&task->timer, task->context.event,
                                 SAVED_WAIT_TIME);
        } else if (hr < 0) {
            active_logon->machine_account_exchange = XO_EXCHANGE_RECEIVE_FAILED;
            active_logon->error = hr;
            task->result = XO_E_MACHINE_ACCOUNT_FAILED;
            // @hack spelling: goto finish handles this exit. a break gives the
            // same result
            goto finish;
            // @bug arithmetic: within seconds of GetTickCount's wrap, every
            // 49.7 days, deadline wraps and this test holds at once. the task
            // can then fail without waiting for a reply
        } else if (GetTickCount() >= task->deadline) {
            task->unanswered_sends++;
            if (task->unanswered_sends >= xo_machine_account_sends) {
                active_logon->machine_account_exchange = XO_EXCHANGE_NO_REPLY;
                task->result = XO_E_MACHINE_ACCOUNT_NO_REPLY;
            } else {
                hr = machine_account_send(task);
                if (hr < 0) {
                    task->result = hr;
                }
            }
        }
        break;
    case XO_KERB_SERVER_LOOKUP:
        hr = lookup_task_continue(&task->lookup.context);
        if (hr == XONLINETASK_S_SUCCESS) {
            lookup_task_results(&task->lookup.context, &task->dns);
            active_logon->machine_lookup = XO_STAGE_DONE;
            task->reply_buffer.len = sizeof(task->reply);
            task->reply_buffer.buf = (char *)task->reply;
            socket_task_transfer_init(active_logon->socket, &task->reply_buffer,
                                      1, 0, task->context.event,
                                      &task->receive);
            hr = machine_account_send(task);
            if (hr < 0) {
                task->result = hr;
                break;
            }
            hr = socket_task_transfer(&task->receive, FALSE);
            if (hr < 0) {
                active_logon->machine_account_exchange =
                    XO_EXCHANGE_SEND_FAILED;
                active_logon->error = hr;
                task->result = XO_E_MACHINE_ACCOUNT_FAILED;
                break;
            }
            task->state = XO_KERB_RECEIVE;
        } else if (hr < 0) {
            active_logon->machine_lookup = XO_STAGE_FAILED;
            task->result = hr;
        }
        break;
    }
finish:
    if (task->result != XONLINETASK_S_RUNNING) {
        task->state = XO_KERB_DONE;
    }
    return task->result;
}

void CXo::machine_account_close(XONLINETASK_HANDLE handle)
{
    XoMachineAccountTask *task = (XoMachineAccountTask *)handle;
    if (task->lookup.server != 0) {
        task_close(&task->lookup.context);
    }
    if (active_logon->socket != INVALID_SOCKET) {
        WSACancelOverlappedIO(active_logon->socket);
    }
    if (task->ticket != 0) {
        if (task->ticket->chained != 0) {
            heap_free(task->ticket->chained);
        }
        if (task->ticket->machine_account != 0) {
            heap_free(task->ticket->machine_account);
        }
        heap_free(task->ticket);
    }
    xnet_event_timer_set(&task->timer, 0, INFINITE);
    heap_free(task);
}

#define MACHINE_ACCOUNT_TASK_TAG 0x2016

HRESULT CXo::machine_account_start(BOOL reuse, void *event,
                                   XONLINETASK_HANDLE *task)
{
    HRESULT hr = S_OK;
    // @hack redundant: *task starts at 0 even though each following path
    // stores to it
    *task = 0;
    XoMachineAccountTask *request = (XoMachineAccountTask *)heap_alloc_zero(
        sizeof(XoMachineAccountTask), MACHINE_ACCOUNT_TASK_TAG);
    if (request == 0) {
        active_logon->out_of_memory = 1;
        hr = XONLINE_E_OUT_OF_MEMORY;
        goto finish;
    }
    task_context_init(&request->context);
    request->context.continue_task = &CXo::machine_account_continue;
    request->context.close_task = &CXo::machine_account_close;
    request->context.event = event;
    // @hack redundant: heap_alloc_zero already leaves request->result at
    // XONLINETASK_S_RUNNING. the explicit store repeats that value
    request->result = XONLINETASK_S_RUNNING;
    if (reuse) {
        active_logon->machine_stored = XO_STAGE_STARTED;
        if (machine.xuid.qwUserID != 0) {
            active_logon->machine_stored = XO_STAGE_DONE;
            request->state = XO_KERB_DONE;
            request->result = XONLINETASK_S_SUCCESS;
        } else {
            active_logon->machine_stored = XO_STAGE_FAILED;
        }
    }
    if (request->result == XONLINETASK_S_RUNNING) {
        hr = lookup_task_start(XO_SERVER_MACHINE_ACCOUNT, event,
                               &request->lookup);
        active_logon->machine_lookup = XO_STAGE_STARTED;
        request->state = XO_KERB_SERVER_LOOKUP;
        machine_account_continue(&request->context);
    }
    *task = &request->context;
finish:
    if (hr < 0) {
        *task = 0;
        if (request != 0) {
            heap_free(request);
        }
    }
    return hr;
}
