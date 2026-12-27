// the logon: the task XOnlineLogon starts, and those it runs in turn for the
// machine account, the users' account ticket and the services' tickets
#ifndef XONLINE_LOGON_H
#define XONLINE_LOGON_H

#include <winbase.h>
#include <winsockx.h>
#include "xnet/timer.h"
#include "xnet/xnet.h"
#include "xonline/cache.h"
#include "xonline/io_task.h"
#include "xonline/users.h"

struct XoAccountTicket;
struct XoPresenceTask;
struct XoServiceTicket;
struct XoUpnpTask;

// the logon's own failures, and upnp.h's XO_E_UPNP_ ones. each is
// XO_E_LOGON_FAILURES under XO_E_LOGON_FAILURE_MASK. a title gets any of them
// as XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE
#define XO_E_LOGON_FAILURES 0x80151900
#define XO_E_LOGON_FAILURE_MASK 0xffffff00
// XNet has no address, or not the gateway and DNS servers the logon needs
#define XO_E_LOGON_NO_ADDRESS ((HRESULT)0x80151901L)
#define XO_E_LOOKUP_FAILED ((HRESULT)0x80151903L)
#define XO_E_LOOKUP_TIMED_OUT ((HRESULT)0x80151904L)
// the console has no identity to get a machine account with, or the server
// refused the one it has
#define XO_E_MACHINE_ACCOUNT_REFUSED ((HRESULT)0x80151905L)
#define XO_E_MACHINE_ACCOUNT_FAILED ((HRESULT)0x80151906L)
#define XO_E_MACHINE_ACCOUNT_NO_REPLY ((HRESULT)0x80151907L)
#define XO_E_AS_FAILED ((HRESULT)0x80151908L)
#define XO_E_AS_NO_REPLY ((HRESULT)0x80151909L)
#define XO_E_TGS_FAILED ((HRESULT)0x8015190aL)
#define XO_E_TGS_NO_REPLY ((HRESULT)0x8015190bL)
// a result the TGS itself gives for a request as a whole. the logon fails with
// it only after it has tried a new machine account and new tickets
#define XO_E_TGS_REFUSED ((HRESULT)0x8015190cL)
// XNet's logon failed twice, or XNet has no secure address for a service
#define XO_E_XNET_LOGON_FAILED ((HRESULT)0x8015190eL)
#define XO_E_PRESENCE_LOGON_FAILED ((HRESULT)0x8015190fL)
#define XO_E_LOGON_TIMED_OUT ((HRESULT)0x80151911L)

// the logon handles the next three itself, and never fails with one

// the machine account's AS request failed with XO_E_AS_FAILED
#define XO_E_MACHINE_AS_REFUSED ((HRESULT)0x80151914L)
// the TGS found the account ticket revoked, expired or damaged
#define XO_E_ACCOUNT_TICKET_REFUSED ((HRESULT)0x80151915L)
// the cache has no ticket to use, and the task may not ask the KDC or has no
// account ticket to ask it with
#define XO_E_CACHE_MISS ((HRESULT)0x80151916L)

#define XO_KDC_PORT 0x5800 // 88, in network byte order

// the most bytes of a request to the KDC, or of its reply
#define XO_KERB_MESSAGE_SIZE 0x5c0

// the most times a request is sent again because the KDC's error asks for it
#define XO_KERB_RETRIES 2

// an AS or TGS request fails once this many of its sends go unanswered
extern DWORD xo_kerberos_sends;
extern DWORD xo_kerberos_timeouts[6]; // the ms each send waits for a reply

// the logon's servers, by their index in CXo::servers
#define XO_SERVER_MACHINE_ACCOUNT 0 // makes a console its machine account
#define XO_SERVER_AS 1 // grants account tickets
#define XO_SERVER_TGS 2 // grants service tickets
#define XO_SERVERS 3

// the states of a server's lookup. one that timed out or failed starts again
// when a task next asks for it
#define XO_LOOKUP_NONE 0
#define XO_LOOKUP_RUNNING 1
#define XO_LOOKUP_TIMED_OUT 2
#define XO_LOOKUP_FAILED 3
#define XO_LOOKUP_FOUND 4

// the most services a logon can keep, those that it adds itself included.
// nothing checks the count
#define XO_SERVICES 16

// the services the library itself calls on
#define XO_SERVICE_PRESENCE 0x1 // friends, and XNet's logon
#define XO_SERVICE_SIGNATURE 0xc // the key of online signatures
#define XO_SERVICE_MESSAGING 0x12
#define XO_SERVICE_NAT_PROBE 0x14 // the server XNet's NAT probe goes to

struct XoServer {
    char name[0x18]; // made at startup, for the title's online service
    LONG state; // an XO_LOOKUP_ state, claimed by an interlocked exchange
    XNDNS dns; // the addresses, once the state is XO_LOOKUP_FOUND
};

// a service a logon asked for
struct XoService {
    XONLINE_SERVICE_INFO info;
    // S_FALSE until the TGS answers for the service. for
    // XO_SERVICE_SIGNATURE, the fetch of the key then puts its result here
    HRESULT result;
    // one of the logon's tickets, or null. it is good only while result is
    // S_OK, and can point to a freed ticket otherwise
    XoServiceTicket *ticket;
};

// the lookup of a server, or the wait for another task's lookup of it. it lies
// inside the task that needs the server, so its close doesn't free it. closing
// the task that runs the lookup cancels it, and the next task to need the
// server starts another
struct XoLookupTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    XoServer *server;
    XNDNS *dns; // the lookup this task runs, or null
};

// the states of the logon's Kerberos tasks. each uses only those it needs
enum XoKerbState {
    XO_KERB_CACHE_LOOKUP = 2,
    XO_KERB_CACHE_READ,
    XO_KERB_CACHE_MISS,
    XO_KERB_REQUEST,
    XO_KERB_SERVER_LOOKUP,
    XO_KERB_AS_CHAIN,
    XO_KERB_RECEIVE,
    // the machine account's task waits here once it has saved the account
    XO_KERB_SAVED_WAIT = 18,
    XO_KERB_DONE = 99
};

// an AS request for one account. it is sent again where the KDC's error asks
// for it, or where no reply comes in time
struct XoAsRequestTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    XoKerbState state;
    DWORD retries; // the sends the KDC's errors asked for
    DWORD unanswered_sends; // the sends that went unanswered
    DWORD deadline; // the GetTickCount the reply is due by
    XnEventTimer timer;
    BOOL for_machine; // the account is the machine's, in the default realm
    XONLINE_USER *account;
    XoLookupTask lookup;
    XNDNS *dns;
    WSAOVERLAPPED overlapped;
    WSABUF reply_buffer; // reply's address and size
    XoSocketTask receive;
    BYTE reply[XO_KERB_MESSAGE_SIZE];
    XoAccountTicket *ticket; // the task's until as_request_take
};

// the request for the console's machine account, with an AS request's fields
struct XoMachineAccountTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    XoKerbState state;
    DWORD retries;
    DWORD unanswered_sends;
    DWORD deadline;
    XnEventTimer timer;
    XoLookupTask lookup;
    XNDNS *dns;
    WSAOVERLAPPED overlapped;
    WSABUF reply_buffer;
    XoSocketTask receive;
    BYTE reply[XO_KERB_MESSAGE_SIZE];
    XoAccountTicket *ticket; // the exchange, whose reply is the account
};

// the users' account ticket, from the cache or from a chain of AS requests.
// the chain has one request for each logon user, and a last one for the
// machine. each is made with the ticket of the one before.
//
// a cached ticket past half its life is stale. with cached_only, the task
// takes only a cached ticket that isn't stale, and else fails with
// XO_E_CACHE_MISS. without it, the task makes the requests, and falls back on
// a stale ticket where they fail
struct XoAccountTicketTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    XoKerbState state;
    XoStoredUser machine;
    DWORD unk_80;
    // the user whose request runs, by its index in CXo::logon_stored_users,
    // or logon_user_count + 1 for the machine
    DWORD account;
    XONLINETASK_HANDLE as_request;
    XoCacheItem cache_item;
    BOOL saved; // the ticket has been offered to the cache
    BOOL cached; // the ticket came from the cache
    DWORD cached_only;
    XoAccountTicket *stale; // the stale ticket to fall back on, or null
    XoAccountTicket *ticket;
};

// the one ticket for the services asked for, from the cache or from a TGS
// request made with the account ticket. the task sends its request again as
// XoAsRequestTask does. cached_only and stale mean what they do in
// XoAccountTicketTask
struct XoServiceTicketTask {
    XONLINETASK_CONTEXT context;
    HRESULT result;
    XoKerbState state;
    DWORD retries;
    DWORD unanswered_sends;
    DWORD deadline;
    XnEventTimer timer;
    XoAccountTicket *account_ticket; // the logon's, or null
    XoLookupTask lookup;
    HRESULT lookup_result; // the lookup's last result
    XNDNS *dns;
    WSAOVERLAPPED overlapped;
    WSABUF reply_buffer;
    XoSocketTask receive;
    BYTE reply[XO_KERB_MESSAGE_SIZE];
    XoCacheItem cache_item;
    BOOL saved;
    BOOL cached;
    DWORD cached_only;
    // a copy of the exchange as it was made. a hit in the cache writes over
    // ticket. where that ticket is stale, the task goes on with this copy
    XoServiceTicket *request;
    XoServiceTicket *stale;
    XoServiceTicket *ticket;
};

// the states of a logon
#define XO_LOGON_ADDRESS 1
#define XO_LOGON_MACHINE_ACCOUNT_START 9
#define XO_LOGON_MACHINE_ACCOUNT 10
#define XO_LOGON_ACCOUNT_TICKET_START 11
#define XO_LOGON_ACCOUNT_TICKET 12
#define XO_LOGON_SERVICE_TICKETS_START 13
#define XO_LOGON_SERVICE_TICKETS 14
#define XO_LOGON_APPLY 15
#define XO_LOGON_XNET 16
#define XO_LOGON_PRESENCE 17
#define XO_LOGON_SIGNATURE_KEY_START 19
#define XO_LOGON_SIGNATURE_KEY 20
#define XO_LOGON_NAT_PROBE 21
// connected or failed. a connected logon stays in this state, where it watches
// XNet and runs messaging
#define XO_LOGON_DONE 99

#define XO_LOGON_TIMEOUT 90000 // ms, from when XNet has its address

// XNet's reason for a drop where the same user logged on elsewhere
#define XO_DROP_KICKED 2

// the bits the logon adds to a guest's dwUserFlags
#define XO_USER_GUEST_FLAGS 0x30000

// how far a part of the logon got
#define XO_STAGE_NONE 0
#define XO_STAGE_STARTED 1
#define XO_STAGE_DONE 2
#define XO_STAGE_FAILED 3

// how far an exchange of the logon got
#define XO_EXCHANGE_SENT 1
#define XO_EXCHANGE_DONE 2
// the server refused the request or gave no machine account, or the account
// couldn't be saved
#define XO_EXCHANGE_REFUSED 3
// the send failed, no receive started, or the logon has no bound socket
#define XO_EXCHANGE_SEND_FAILED 4
#define XO_EXCHANGE_RECEIVE_FAILED 5
#define XO_EXCHANGE_OUT_OF_MEMORY 6
#define XO_EXCHANGE_NO_REPLY 7

// changing users runs a second logon. the game never requests one.
// XO_S_CHANGE_APPLIED means XNet has the new users and logon is pending
#define XO_S_CHANGE_APPLIED ((HRESULT)0x001513f0L)
#define XO_S_CHANGE_DONE ((HRESULT)0x001513f1L)
#define XO_E_CHANGE_FAILED ((HRESULT)0x80151300L)

struct XoLogonTask {
    XONLINETASK_CONTEXT context;
    HRESULT result; // what the title gets
    HRESULT status; // what the logon connected or failed with, 0 till then
    DWORD state; // an XO_LOGON_ state
    XnEventTimer timer;
    DWORD deadline; // the GetTickCount by which it must connect
    // how far the logon got, which nothing reads. a field of 1 bit is set when
    // the failure it names happens. an _exchange field holds an XO_EXCHANGE_
    // stage, and every other an XO_STAGE_ stage
    union {
        DWORD progress;
        struct {
            DWORD no_address : 1;
            DWORD no_identity : 1;
            DWORD account_refused : 1;
            DWORD out_of_memory : 1;
            DWORD user_refused : 1;
            DWORD upnp_mapping : 2;
            DWORD machine_account_exchange : 3;
            DWORD account_ticket_exchange : 3;
            DWORD service_tickets_exchange : 3;
            DWORD machine_lookup : 2;
            DWORD account_lookup : 2;
            DWORD service_lookup : 2;
            DWORD machine_stored : 2;
            DWORD account_cache : 2;
            DWORD service_cache : 2;
            DWORD xnet_logon : 2;
            DWORD presence_logon : 2;
        };
    };
    // what the last failure was: a Winsock error, an NTSTATUS, an HRESULT, or
    // XNET_GET_XNADDR_ flags. nothing reads it
    int error;
    // while reuse_machine_account is set, the logon takes the machine account
    // the console has stored, where there is one. while a _cached_only flag is
    // set, it takes the tickets the flag names from their cache alone. where
    // one is missing or refused, it clears the flags of what to ask for anew,
    // and tries again
    DWORD reuse_machine_account;
    DWORD account_ticket_cached_only;
    DWORD service_tickets_cached_only;
    DWORD no_stale_tickets; // fail rather than fall back on a stale ticket
    // XNet's logon failed once, so the logon went for new service tickets
    DWORD xnet_retried;
    SOCKET socket; // the logon's UDP socket, or INVALID_SOCKET
    XoUpnpTask *upnp;
    XONLINETASK_HANDLE upnp_task; // the task of upnp while it runs, or null
    XONLINETASK_HANDLE machine_account_task;
    XONLINETASK_HANDLE account_ticket_task;
    XoAccountTicket *account_ticket;
    DWORD service_ids[XO_SERVICES]; // those still to ask the TGS for
    DWORD service_count;
    XONLINETASK_HANDLE service_ticket_task;
    XoServiceTicket *service_ticket;
    DWORD users_cached; // the users cache has been given this logon's time
    XoPresenceTask *presence_task;
    // a change of users has applied them, and its event is still to be set
    DWORD change_done;
    HRESULT user_results[XONLINE_MAX_LOGON_USERS]; // of a change of users
    XONLINE_USER users[XONLINE_MAX_LOGON_USERS];
    XoService services[XO_SERVICES];
    DWORD ticket_count;
    // the service tickets got so far, from the cache or from the TGS. the task
    // owns them until XO_LOGON_APPLY gives them to CXo::tickets
    XoServiceTicket *tickets[XO_SERVICES];
    XONLINETASK_HANDLE signature_key_task;
};

// look up a service ID in the service table. return -1 if absent
__forceinline int xo_find_service(const XoService *services, DWORD service)
{
    for (int i = 0; i < XO_SERVICES; i++) {
        if (services[i].info.dwServiceID == service) {
            return i;
        }
    }
    return -1;
}

#endif
