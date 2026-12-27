// CXo, the library's one object: all that the library keeps, and the members
// its sources share. XOnlineStartup makes it and XOnlineCleanup frees it.
//
// where a call of xonline.h only passes its arguments on to a member, the
// member has the call's contract. a member that tests for a null object
// returns XONLINE_E_NOT_INITIALIZED for it, or null in place of a pointer
#ifndef XONLINE_CLIENT_H
#define XONLINE_CLIENT_H

#include <string.h>
#include <winbase.h>
#include <winsockx.h>
#include <xonline.h>
#include "xboxkrnl/types.h"
#include "xnet/addr.h"
#include "xnet/timer.h"
#include "xnet/xnet.h"
#include "xonline/asn1.h"
#include "xonline/cache.h"
#include "xonline/http.h"
#include "xonline/kerberos.h"
#include "xonline/logon.h"
#include "xonline/messaging.h"
#include "xonline/notify.h"
#include "xonline/presence.h"
#include "xonline/signature.h"
#include "xonline/task.h"
#include "xonline/users.h"

struct XnApRequestTime;
struct XoDashLogonInfo;
struct XoStatsRequest;
struct XoUpnpParseResult;
struct XoXmlElement;
struct XoXmlQuery;

// nothing in the game makes an XoTaskPair or an XoTaskRecord. CXo::tasks_close
// closes the tasks they name
struct XoTaskPair {
    BYTE unk_0[0x164];
    XONLINETASK_HANDLE first;
    BYTE unk_168[8];
    XONLINETASK_HANDLE second;
};

struct XoTaskRecord {
    BYTE unk_0[0x14d0];
    XONLINETASK_HANDLE task;
};

// what CXo::user_result_flags keeps of each logon user. nothing reads it
// the presence service says that the user has a message, or an account that
// needs management
#define XO_USER_PRESENCE_RESULT 0x1
#define XO_USER_FAILED_LOGON 0x2 // the user's logon failed

#pragma pack(push, 1)

struct XoUserRecordEntry {
    // both are set to 0. nothing reads them
    ULONGLONG unk_0;
    BYTE unk_8;
};

// a logon user's record, which only CXo::user_record_clear touches
struct XoUserRecord {
    BYTE unk_0; // set to 0. nothing reads it
    XoUserRecordEntry entries[20];
};

#pragma pack(pop)

class CXo
{
  public:
    DWORD startup_count; // the XOnlineStartup calls not yet cleaned up
    // from the title's certificate
    DWORD title_id;
    DWORD title_version;
    DWORD game_region;
    // a default that every console has. serial_number_read gives the console's
    // own. a development console's identity is made from this one
    char serial_number[12];
    // the certificate's online service: four characters and a zero, or empty
    char service_name[8];
    // the console's machine account, whose qwUserID is 0 where there is none.
    // its hr is no result: the low byte keeps a region, which the logon
    // compares with byte 1 of each user's dwUserFlags
    XONLINE_USER machine;
    // from xnet_config_open: INVALID_HANDLE_VALUE where it failed, or 0 before
    // startup
    HANDLE config;
    void *heap; // the object's own, from HeapCreate
    // set it to have the next logon use no cached ticket. the logon clears it.
    // nothing in the game sets it
    BOOL next_logon_uncached;
    XoAsn1Module kerb_module; // from krb_asn1_module_init
    // the event logon_start made for a caller that gave none, or null
    void *logon_event;
    // the logon whose Kerberos and UPnP tasks run, or null. they record their
    // progress in it, and the Kerberos tasks send on its socket
    XoLogonTask *active_logon;
    XoLogonTask *logon; // the one XOnlineLogon started, or null
    // the logon of a change of users. nothing in the game starts one
    XoLogonTask *change_logon;
    // it points to saved_users from when the logon connects until its task
    // closes, and is null otherwise
    XONLINE_USER *users;
    XoService services[XO_SERVICES];
    XONLINE_USER saved_users[XONLINE_MAX_LOGON_USERS];
    XONLINE_USER changed_users[XONLINE_MAX_LOGON_USERS];
    // the users the logon authenticates, each once, by rising id
    DWORD logon_user_count;
    XoStoredUser *logon_stored_users[XONLINE_MAX_LOGON_USERS];
    // the tickets the logon got, which the object frees
    DWORD ticket_count;
    XoServiceTicket *tickets[XO_SERVICES];
    XoServer servers[XO_SERVERS];
    // XO_USER_ bits for each user. logon_close clears all four at once
    union {
        BYTE user_result_flags[XONLINE_MAX_LOGON_USERS];
        DWORD user_result_flags_all;
    };
    // good while signature_key_valid is set. it stays good after the logon that
    // got it closes
    XoSignatureKey signature_key;
    BOOL signature_key_valid;
    XoCacheSlot users_cache;
    XoCacheSlot account_ticket_cache;
    BOOL account_ticket_cache_changed; // the logon is still to save it
    // the ticket that the cache's last update wrote, its key sealed
    XoAccountTicket account_ticket_record;
    XoCacheSlot service_ticket_cache;
    BOOL service_ticket_cache_changed;
    // the ticket that the cache's last update wrote, its key sealed
    XoServiceTicket service_ticket_record;
    XoTaskPair *task_pair;
    BOOL close_first_only; // leave task_pair->second open
    BYTE unk_13a0[8];
    XoPresenceUser presence[XONLINE_MAX_LOGON_USERS];
    // the number of the next presence or messaging request
    DWORD request_number;
    // the task that writes mute list changes. nothing in the game makes one
    XoPresenceTask *mutelist_write_task;
    XoPresenceTask *presence_task; // nothing sets it to a task
    CXoCache *friends_cache;
    XONLINETASK_HANDLE friends_cache_task;
    CXoCache *mutelists_cache;
    XONLINETASK_HANDLE mutelists_cache_task;
    // the key id and key the presence logon sends with the console's address.
    // presence_startup makes both at random
    XNKID presence_key_id;
    XNKEY presence_key;
    XoMessageCallbacks message_callbacks[XO_MESSAGE_HANDLERS];
    // set it to have messaging_poll only record new messages while there is no
    // handler. nothing in the game does
    BOOL record_unhandled;
    CXoNotify notify;
    BYTE unk_1840[16];
    // two more copies of title_id. nothing reads either
    ULONGLONG unk_1850;
    DWORD unk_1858;
    // other titles whose messages this title hears of. nothing adds one
    DWORD title_count;
    DWORD title_ids[4];
    CXoCache *caches[XO_CACHES]; // the open caches, by their XO_CACHE_ index
    XoTaskRecord *task_record;
    XoUserRecord user_records[XONLINE_MAX_LOGON_USERS];
    BYTE unk_1b7c[0x20];
    DWORD unk_1b9c; // set to 0. nothing reads it

    // fill the object, which must be zeroed, for the title. it returns
    // E_OUTOFMEMORY without a heap, and E_FAIL where the configuration doesn't
    // open. cleanup must follow a failure too
    HRESULT startup(XONLINE_STARTUP_PARAMS *params);
    // close the caches, their tasks, and those of task_record and task_pair. it
    // returns FALSE where it closed a task that no XoCacheSlot holds, such as
    // friends_cache_task.
    //
    // it clears the caches array alone. every other pointer to what it closed
    // dangles
    BOOL tasks_close();
    // read the console's serial number into serial: 12 characters, with no
    // zero. a failure returns the kernel's status
    HRESULT serial_number_read(char *serial);
    void cleanup();
    HRESULT title_update(DWORD context);
    HRESULT title_update_with_data(XoLaunchData *request);
    void task_context_init(XONLINETASK_CONTEXT *context);
    void task_noop(XONLINETASK_HANDLE task);
    HRESULT task_continue(XONLINETASK_HANDLE task);
    HRESULT task_close(XONLINETASK_HANDLE task);

    // the mem_ members use XAPI's default allocator. the heap_ members use the
    // object's heap, and ignore tag. an _alloc_zero clears the block. an alloc
    // returns null without room, and a free takes null
    void *mem_alloc(DWORD size, DWORD tag);
    void *mem_alloc_zero(DWORD size, DWORD tag);
    void mem_free(void *memory, DWORD tag);
    void mem_free_untagged(void *memory);
    void *heap_alloc(DWORD size, DWORD tag);
    void *heap_alloc_zero(DWORD size, DWORD tag);
    void heap_free(void *memory);

    // a file's or a socket's I/O as a task, in a record of the caller's. fill
    // the record with an _init member, then start the task with
    // file_task_start, socket_task_connect or socket_task_transfer.
    //
    // a start returns S_OK where the I/O is done or pending, or the call's
    // failure. a _results member gives what the task moved, and returns the
    // task's result
    HRESULT file_task_continue(XONLINETASK_HANDLE task);
    void file_task_close(XONLINETASK_HANDLE task);
    HRESULT file_task_start(XoFileTask *task, BOOL read);
    void file_task_init(void *file, void *buffer, DWORD length,
                        LARGE_INTEGER offset, void *event, XoFileTask *task);
    HRESULT file_task_results(XoFileTask *task, DWORD *transferred,
                              void **buffer);
    void socket_task_close(XONLINETASK_HANDLE task);
    HRESULT socket_task_results(XoSocketTask *task, DWORD *transferred,
                                DWORD *flags, WSABUF **buffers);
    HRESULT socket_task_connect_continue(XONLINETASK_HANDLE task);
    HRESULT socket_task_connect(const sockaddr_in *address, XoSocketTask *task);
    void socket_task_connect_init(SOCKET socket, void *event,
                                  XoSocketTask *task);
    HRESULT socket_task_transfer_continue(XONLINETASK_HANDLE task);
    HRESULT socket_task_transfer(XoSocketTask *task, BOOL send);
    void socket_task_transfer_init(SOCKET socket, WSABUF *buffers, DWORD count,
                                   DWORD flags, void *event,
                                   XoSocketTask *task);

    // wait for the users cache's open to end. a failure closes the cache
    void users_cache_open_finish();
    // copy stored into user, clear dwUserFlags and set hr to S_OK. merge
    // options into dwUserOptions only if options contains XO_USER_FROM_MU
    void user_from_stored(const XoStoredUser *stored, DWORD options,
                          XONLINE_USER *user);
    // sign stored and seal its key, with the initialization vector chain. a
    // null chain seals it as a memory unit's user. unseal it with the same
    // chain. an unseal returns FALSE for a user that is damaged or malformed
    void stored_user_seal(XoStoredUser *stored, const BYTE *chain);
    BOOL stored_user_unseal(XoStoredUser *stored, const BYTE *chain);
    // unseal stored and add it to list, the *count users read so far. list is
    // sorted by last logon, the latest first, and times holds the time of each.
    // a user there already is replaced only by a newer version. one that fails
    // to unseal is left out
    void user_list_add(XoStoredUser *stored, const BYTE *chain, DWORD options,
                       ULONGLONG *times, XONLINE_USER *list, DWORD *count);
    HRESULT users_get(XONLINE_USER *list, DWORD *count);
    // write machine, sealed, to the configuration. a failure returns FALSE
    BOOL machine_account_save();

    // the Kerberos tasks. as_request_start, machine_account_start,
    // account_ticket_start and service_tickets_start each make one, which its
    // close frees. a start that fails leaves *task null.
    //
    // a _take member returns the task's result. a success hands the caller the
    // ticket, to heap_free, and *cached tells whether it came from the cache.
    // any other result gives null, and leaves *cached alone

    // give the addresses a lookup found, or null until it succeeds. it returns
    // the lookup's result
    HRESULT lookup_task_results(XONLINETASK_HANDLE task, XNDNS **dns);
    // take the ticket, and free the one chained before it
    HRESULT as_request_take(XONLINETASK_HANDLE task, XoAccountTicket **ticket);
    void account_ticket_close(XONLINETASK_HANDLE task);
    HRESULT account_ticket_take(XONLINETASK_HANDLE task,
                                XoAccountTicket **ticket, DWORD *cached);
    HRESULT service_tickets_take(XONLINETASK_HANDLE task,
                                 XoServiceTicket **ticket, DWORD *cached);
    // free logon's tickets, and set its services' results to S_FALSE, as before
    // any was asked for. each service's pointer to its ticket dangles
    void logon_tickets_free(XoLogonTask *logon);
    HRESULT logon_results(XONLINETASK_HANDLE task);
    XONLINE_USER *logon_users();
    // return the index in users of the user of id, or -1 for none or a guest. a
    // logon must be connected
    int logon_user_find(ULONGLONG id);
    HRESULT dash_logon_info_fill(XoDashLogonInfo *info);
    void users_cache_close();
    void account_ticket_cache_close();
    void service_ticket_cache_close();
    // sign key, a ticket's session key, into signature, then seal key for the
    // cache. only the same logon users on the same hard disk can unseal it. an
    // unseal returns FALSE where the signature doesn't hold
    void ticket_key_seal(BYTE *key, BYTE *signature);
    BOOL ticket_key_unseal(BYTE *key, BYTE *signature);
    HRESULT lookup_task_continue(XONLINETASK_HANDLE task);
    void lookup_task_close(XONLINETASK_HANDLE task);
    // look up servers[index], or wait for another task's lookup of it. task is
    // the caller's, and succeeds at once where the server is found already. a
    // lookup that timed out or failed starts again. it returns
    // XO_E_LOOKUP_FAILED where the lookup can't start
    HRESULT lookup_task_start(int index, void *event, XoLookupTask *task);
    HRESULT as_request_send(XoAsRequestTask *task);
    HRESULT as_request_continue(XONLINETASK_HANDLE task);
    void as_request_close(XONLINETASK_HANDLE task);
    // start an AS request for account, which the task borrows until it ends.
    // set for_machine where account is the console's own, to ask in the default
    // realm. chained is the ticket of the request before it in the chain, or
    // null. the task owns it, unless the start fails
    HRESULT as_request_start(BOOL for_machine, XoAccountTicket *chained,
                             XoStoredUser *account, void *event,
                             XONLINETASK_HANDLE *task);
    HRESULT machine_account_send(XoMachineAccountTask *task);
    HRESULT machine_account_continue(XONLINETASK_HANDLE task);
    void machine_account_close(XONLINETASK_HANDLE task);
    // start the request for the console's machine account. with reuse, the task
    // succeeds at once where the object has an account already
    HRESULT machine_account_start(BOOL reuse, void *event,
                                  XONLINETASK_HANDLE *task);
    HRESULT account_ticket_continue(XONLINETASK_HANDLE task);
    // start an account ticket task for the logon's users and machine_account
    HRESULT account_ticket_start(const XoStoredUser *machine_account,
                                 DWORD cached_only, void *event,
                                 XONLINETASK_HANDLE *task);
    HRESULT service_tickets_send(XoServiceTicketTask *task);
    HRESULT service_tickets_continue(XONLINETASK_HANDLE task);
    void service_tickets_close(XONLINETASK_HANDLE task);
    // get one ticket for count services, at most XO_SERVICES. the task borrows
    // account_ticket. where that is null, it looks in the cache alone.
    //
    // where count is above XO_KERB_NORMAL_SERVICES, no more than
    // XO_KERB_EXTRA_SERVICES of the ids may be XO_KERB_COMPACT_ID_END or up
    HRESULT service_tickets_start(XoAccountTicket *account_ticket,
                                  const DWORD *services, DWORD count,
                                  DWORD cached_only, void *event,
                                  XONLINETASK_HANDLE *task);
    HRESULT service_ticket_cache_delete();
    void logon_close(XONLINETASK_HANDLE task);
    // return whether the user of id is logged on, other than as a guest. a
    // logon must be connected
    BOOL user_is_logged_on(ULONGLONG id);
    HRESULT service_info_get(DWORD service, XONLINE_SERVICE_INFO *info);
    XoGatewayKeyExchange *service_key_exchange(DWORD service);
    NTSTATUS service_ap_request_build(DWORD service, XnApRequestTime *time,
                                      const BYTE *checksum,
                                      unsigned int checksum_length,
                                      BYTE *buffer, unsigned int *length);
    NTSTATUS service_ap_reply_verify(DWORD service, const BYTE *times,
                                     unsigned int count, BYTE *subkey,
                                     unsigned int subkey_length,
                                     const BYTE *reply,
                                     unsigned int reply_length);
    // what XNet calls. service_key_exchange_for_xnet returns null without a
    // ticket for service. service_ap_request_for_xnet and
    // service_ap_reply_for_xnet run service_ap_request_build and
    // service_ap_reply_verify, and return TRUE for a success. a failed ticket
    // request can leave service a freed ticket, which all three then read
    XoGatewayKeyExchange *service_key_exchange_for_xnet(DWORD service);
    BOOL service_ap_request_for_xnet(DWORD service, XnApRequestTime *time,
                                     const BYTE *checksum,
                                     unsigned int checksum_length, BYTE *buffer,
                                     unsigned int *length);
    BOOL service_ap_reply_for_xnet(DWORD service, const BYTE *times,
                                   unsigned int count, BYTE *subkey,
                                   unsigned int subkey_length,
                                   const BYTE *reply,
                                   unsigned int reply_length);
    HRESULT logon_continue(XONLINETASK_HANDLE task);
    HRESULT logon_start(const XONLINE_USER *requested_users,
                        const DWORD *requested_services, DWORD service_count,
                        void *event, XONLINETASK_HANDLE *task);
    // return the service index or -1 if absent
    __forceinline int service_find(DWORD service)
    {
        return xo_find_service(services, service);
    }
    // return the key of online signatures, or null before a logon gets one
    XoSignatureKey *signature_key_get()
    {
        return signature_key_valid ? &signature_key : 0;
    }

    // the logon's Kerberos messages.
    //
    // a _build member encodes a request into buffer, of *length bytes, and sets
    // *length to the request's size. it returns 0, or a status below 0 where
    // there is no room or a coding fails.
    //
    // a _read member returns 0 once it has filled ticket. for an error of the
    // KDC's it returns a status below 0, with the error in the low 16 bits. for
    // KRB_AP_ERR_SKEW it has also set the clock to the KDC's.
    //
    // it returns STATUS_LOGON_FAILURE for a reply to drop, one that is damaged
    // or answers no request of ticket's. it returns
    // STATUS_INSUFFICIENT_RESOURCES where there is no room.
    //
    // where the Xbox's own part of a reply doesn't decode, ticket is left
    // unfilled. it then returns KDC_ERR_MORE_DATA or, above 0,
    // KRB_ERR_GENERIC

    // check that reply, an AP reply under ticket, answers a request made at
    // one of the count times. its subkey, of subkey_length bytes, goes to
    // subkey. it returns 0, STATUS_INSUFFICIENT_RESOURCES for a reply that
    // doesn't decode, or STATUS_LOGON_FAILURE for any other fault
    NTSTATUS kerb_ap_reply_verify(XoServiceTicket *ticket,
                                  const LARGE_INTEGER *times, DWORD count,
                                  BYTE *subkey, DWORD subkey_length,
                                  const BYTE *reply, DWORD reply_length);
    // build user's AS request, for a ticket to the TGS of its own realm or of
    // the default one. it carries ticket->chained, where there is one. ticket
    // gets the request's key, realm and nonce, user's key, and the ids of the
    // users asked for so far. a failure may leave the key and realm set
    NTSTATUS kerb_as_request_build(BOOL default_realm, XONLINE_USER *user,
                                   BYTE *buffer, DWORD *length,
                                   XoAccountTicket *ticket);
    // read the reply to ticket's AS request. ticket gets the KDC's ticket with
    // its key, name, realm and times. an error's data goes to ticket->pa_data.
    //
    // a machine account goes to ticket->machine_account, in a new block of the
    // object's heap. a block already there leaks, and a failure may leave one
    // there
    NTSTATUS kerb_as_reply_read(const BYTE *buffer, DWORD length,
                                XoAccountTicket *ticket);
    // read the reply to ticket's TGS request, made under account_ticket. the
    // TGS's own result goes to ticket->result, and may be a failure even where
    // this returns 0. the services' and users' results are set only where it is
    // a success
    NTSTATUS kerb_tgs_reply_read(XoAccountTicket *account_ticket,
                                 const BYTE *buffer, DWORD length,
                                 XoServiceTicket *ticket);
    // build a TGS request for ticket's services, under account_ticket. ticket
    // gets its realm, time and nonce. a failure may leave the realm and time
    // set
    NTSTATUS kerb_tgs_request_build(XoAccountTicket *account_ticket,
                                    BYTE *buffer, DWORD *length,
                                    XoServiceTicket *ticket);
    // build an AP request under ticket that asks for mutual authentication.
    // checksum goes in it as it is. *time gets the time to verify the reply
    // against
    NTSTATUS kerb_ap_request_build(XoServiceTicket *ticket, LARGE_INTEGER *time,
                                   BYTE *checksum, DWORD checksum_length,
                                   BYTE *buffer, DWORD *length);

    // the caches. request is the one that cache_open made for cache. while it
    // runs, the cache is busy, and cache_lookup, cache_remove, cache_save,
    // cache_retrieve and cache_update return E_FAIL.
    //
    // cache_save_journal, cache_save_entry_key and cache_save_entry_data are an
    // update's own writes, on the cache's own request. they don't test busy
    XONLINETASK_HANDLE cache_open_task(CXoCache *cache);
    // close the cache of index, where it is open, and delete its file
    HRESULT cache_delete(DWORD index);
    // close cache and free it. a busy one stays open, and it returns E_FAIL
    HRESULT cache_close(CXoCache *cache);
    void cache_request_close(XONLINETASK_HANDLE task);
    HRESULT cache_save(CXoCache *cache, CXoCacheRequest *request);
    // find item's key, and fill item as XoCacheItem says. a miss returns S_OK
    // too, with item->found FALSE. what a hit puts in the journal stays in
    // memory until a save
    HRESULT cache_lookup(CXoCache *cache, XoCacheItem *item);
    // free the entry of item's key, and the journal's copy of it, in memory
    // alone until a save
    HRESULT cache_remove(CXoCache *cache, XoCacheItem *item);
    // wait for request, then start to save cache and close it. a start that
    // fails closes and frees the cache too. by a shipped bug, where request is
    // an open that has freed the cache, this reads through null
    HRESULT cache_save_and_close(CXoCache *cache, CXoCacheRequest *request);
    // read the data that the cache's last lookup left pending into item->data.
    // damage found in it fails the request, clears item->found and frees the
    // entry. by a shipped bug, some damage goes unseen, as in the data's last
    // sector
    HRESULT cache_retrieve(CXoCache *cache, CXoCacheRequest *request,
                           XoCacheItem *item);
    HRESULT cache_save_journal(CXoCache *cache, CXoCacheRequest *request,
                               const BYTE *key, const BYTE *data);
    HRESULT cache_save_entry_key(CXoCache *cache, CXoCacheRequest *request,
                                 const BYTE *key);
    HRESULT cache_request_continue(XONLINETASK_HANDLE task);
    HRESULT cache_save_entry_data(CXoCache *cache, CXoCacheRequest *request,
                                  const BYTE *data);
    // open the cache of index. *task is the request that every other call on it
    // takes. a failure leaves *cache and *task null.
    //
    // where task then can't read the file, or can't start to format it, it has
    // freed *cache, which dangles. a format whose write fails leaves the cache
    // open
    HRESULT cache_open(DWORD index, XoCacheCompare compare, void *event,
                       BOOL from_heap, CXoCache **cache,
                       XONLINETASK_HANDLE *task);
    // write key and data to key's entry, or to a new one. the request borrows
    // both until it ends. without flush, the key and the journal stay in memory
    // until the next save. by a shipped bug, an update whose write fails leaves
    // the cache busy until request is closed
    HRESULT cache_update(CXoCache *cache, CXoCacheRequest *request,
                         const void *key, const void *data, BOOL flush);
    // set the length of file, a handle, in bytes
    HRESULT file_size_set(void *file, DWORD size);

    HRESULT http_get_before(XoHttpTask *http);
    HRESULT http_get_after(XoHttpTask *http);
    HRESULT http_get_cleanup(XoHttpTask *http);
    HRESULT http_get_continue(XONLINETASK_HANDLE task);
    HRESULT http_get_start(const char *path, const void *headers,
                           DWORD headers_size, const void *data,
                           DWORD data_size, const FILETIME *if_range,
                           ULONGLONG range_start, XoHttpTask *http);
    // a GET's on_header. it fails a status of XO_HTTP_STATUS_FIRST_ERROR or
    // more. it also fails a body longer than the buffer, and sets
    // http->buffer_size to the body's length
    HRESULT http_get_check_header(XoHttpTask *http);
    // return TRUE while the response's body has more to come
    HRESULT http_get_is_incomplete(XoHttpTask *http);
    HRESULT http_get_connect(XoHttpTask *http);
    HRESULT http_get_send(XoHttpTask *http);
    HRESULT http_get_receive(XoHttpTask *http);
    HRESULT http_get_during(XoHttpTask *http);
    HRESULT http_get(const char *path, const void *headers, DWORD headers_size,
                     const FILETIME *if_range, ULONGLONG range_start,
                     XoHttpTask *http);
    HRESULT http_post_before(XoHttpTask *http);
    HRESULT http_throttle_wait(XoHttpTask *http);
    HRESULT http_post_connect(XoHttpTask *http);
    HRESULT http_post_after(XoHttpTask *http);
    HRESULT http_post_cleanup(XoHttpTask *http);
    HRESULT http_post_continue(XONLINETASK_HANDLE task);
    void http_throttle_end(XoHttpTask *http);
    HRESULT http_post_start(const char *path, const void *headers,
                            DWORD headers_size, const void *data,
                            DWORD data_size, XoHttpTask *http);
    // return TRUE while the request's body has more to send
    HRESULT http_memory_post_is_incomplete(XoHttpTask *http);
    // return S_OK. it is an on_header that takes any response, or a
    // wants_during that never runs the during task
    HRESULT http_header_ignore(XoHttpTask *http);
    HRESULT http_memory_post_fill(DWORD kind, XoHttpTask *http,
                                  XONLINETASK_HANDLE task);
    HRESULT http_memory_post_during_continue(XONLINETASK_HANDLE task);
    // give a request's response so far, each part where its pointer isn't null.
    // *time gets the response's Date. it returns the request's result. a POST
    // that XO_HTTP_PAUSE_WHEN_FULL has paused then goes on
    HRESULT http_results(XONLINETASK_HANDLE task, BYTE **buffer, DWORD *length,
                         ULONGLONG *received, ULONGLONG *content_length,
                         DWORD *status, FILETIME *time);
    HRESULT http_post_during(XoHttpTask *http);
    HRESULT http_post_send(XoHttpTask *http);
    HRESULT http_post_receive(XoHttpTask *http);
    HRESULT http_post_receive_pausing(XoHttpTask *http);
    HRESULT http_post_receive_resume(XoHttpTask *http);
    HRESULT http_post(const char *path, const void *headers, DWORD headers_size,
                      XoHttpTask *http);
    // start a POST of data to path at service, or at target's server where
    // target names one. the reply goes to buffer. each state may take timeout
    // ms. before is a task to run first, or null.
    //
    // post must be zeroed. it uses buffer and data until http_cleanup
    HRESULT http_memory_post_start(DWORD service, DWORD throttle_kind,
                                   const char *path, BYTE *buffer,
                                   DWORD buffer_size, const void *headers,
                                   DWORD headers_size, const void *data,
                                   DWORD data_size, DWORD timeout, void *event,
                                   XoHttpMemoryPost *post,
                                   const XoServiceTarget *target,
                                   XONLINETASK_HANDLE before);
    // make a POST and start it, as http_memory_post_start does. its close frees
    // it. where buffer is null, the POST makes one of *buffer_size bytes for
    // the reply. where the request's head doesn't fit the buffer, *buffer_size
    // gets the size it needs. a failure leaks a record from the heap
    HRESULT http_memory_post(DWORD service, DWORD throttle_kind,
                             const char *path, BYTE *buffer, DWORD *buffer_size,
                             const void *headers, DWORD headers_size,
                             const void *data, DWORD data_size, DWORD timeout,
                             void *event, BOOL from_heap,
                             XONLINETASK_HANDLE *task);
    // write time as a null-terminated HTTP date. *size supplies the buffer
    // capacity in bytes and receives the text length. if the buffer is too
    // small, set *size to the required capacity and return
    // HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER)
    HRESULT http_date_format(char *buffer, DWORD *size, const FILETIME *time);
    // parse an RFC 1123 HTTP date. invalid text or an impossible date returns
    // FALSE and leaves *time unchanged
    BOOL http_date_parse(const char *text, FILETIME *time);
    // write GET headers for path. service ranges from 0 to 20 or can be
    // XO_HTTP_SERVICE_NONE. *size supplies the buffer capacity in bytes and
    // receives the header length. if the buffer is too small, set *size to the
    // retry size and return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER).
    //
    // host supplies the address for the Host field. append any extra headers
    // verbatim. if_range requests bytes from range_start onward if the resource
    // is unchanged since that date. only XO_HTTP_GET_ flags apply
    HRESULT http_get_format(DWORD service, const char *path, DWORD host,
                            char *buffer, DWORD *size, const void *headers,
                            DWORD headers_size, const FILETIME *if_range,
                            ULONGLONG range_start, DWORD flags);
    // write POST headers for content_length bytes using the same size
    // convention as http_get_format. omit the Host field and ignore host
    HRESULT http_post_format(DWORD service, const char *path, DWORD host,
                             char *buffer, DWORD *size, const void *headers,
                             DWORD headers_size, ULONGLONG content_length,
                             DWORD flags);
    // register a request against the service limits. *delay receives the wait
    // in milliseconds and *number identifies the request for
    // http_throttle_release. a new request of the same kind can preempt the
    // previous one or return XONLINE_E_TASK_THROTTLED. size and unused are
    // ignored.
    //
    // for service IDs 1 through 20, the throttle record keeps a pointer to http
    // until release. service 0 and XO_HTTP_SERVICE_NONE impose no limits
    HRESULT http_throttle_acquire(DWORD service, DWORD kind, XoHttpTask *http,
                                  DWORD size, DWORD unused, DWORD *delay,
                                  DWORD *number);
    // release the request number assigned by http_throttle_acquire. http and
    // started are ignored
    void http_throttle_release(DWORD service, DWORD kind, DWORD number,
                               XoHttpTask *http, BOOL started);
    // parse a response header into http and update the limit for this request
    // type. parsing can shorten line in place. return TRUE for the empty line
    // ending the headers
    BOOL http_header_parse(char *line, XoHttpTask *http);
    // process count newly received bytes after the buffered data. *done is TRUE
    // only on the call that completes the headers and any body prefix requested
    // by XO_HTTP_RECEIVE_BODY. move remaining bytes to the start of the buffer
    // and count them in http->buffered.
    //
    // later calls only clear *done. the caller then adds count to received and
    // buffered. fail if the body is too short for receive_body
    HRESULT http_receive(XoHttpTask *http, DWORD count, BOOL *done);
    // store the request event in *event if supplied. if the request needs a new
    // event, create one and close it during cleanup
    HRESULT http_event_get(XoHttpTask *http, void **event);
    // run the current entry in states. done is both the state count and the
    // terminal state index. return the state result or the final request result
    // after completion. a state exceeding timeout milliseconds ends the request
    // with HRESULT_FROM_WIN32(ERROR_TIMEOUT). preempted requests return
    // XONLINE_E_TASK_ABORTED_BY_DUPLICATE immediately
    HRESULT http_states_run(XoHttpTask *http, const XoHttpState *states,
                            DWORD done);
    // copy the server address from the service record to *to
    HRESULT http_address(const XONLINE_SERVICE_INFO *from, sockaddr_in *to);
    // start an asynchronous connection to the service using socket_task
    HRESULT http_connect(XoHttpTask *http);
    // close the resources owned by http but leave the task record in place
    void http_cleanup(XoHttpTask *http);
    // clean up a request and free it
    void http_close(XONLINETASK_HANDLE task);
    // read length bytes of text, or all of it where length is 0, as a
    // hexadecimal number of up to 16 digits. any other text returns
    // HRESULT_FROM_WIN32(ERROR_INVALID_DATA), with *value as it was
    HRESULT hex_parse(const char *text, DWORD length, ULONGLONG *value);

    HRESULT presence_poll_send(DWORD user, WORD bit, XoPresenceTask *task);
    HRESULT presence_session_continue(XONLINETASK_HANDLE task);
    HRESULT friends_cache_open(XoPresenceTask *task);
    HRESULT friends_cache_flush(XoPresenceTask *task);
    void friends_cache_close(XoPresenceTask *task);
    HRESULT mutelists_cache_open(XoPresenceTask *task);
    HRESULT mutelists_cache_flush(XoPresenceTask *task);
    void mutelists_cache_close(XoPresenceTask *task);
    HRESULT presence_requests_run(XoPresenceTask *task);
    void presence_task_cleanup(XoPresenceTask *task);
    void presence_task_close(XONLINETASK_HANDLE task);
    BOOL presence_user_has_task(DWORD user);
    XoPresenceUser *presence_user_find(ULONGLONG user_id);
    DWORD presence_user_index(ULONGLONG user_id);
    XoPresenceUser *presence_user_find_by_request(DWORD number);
    HRESULT presence_poll(XoPresenceTask *task);
    HRESULT mutelist_parse(XoMutelist *list, WORD count, DWORD version,
                           const BYTE **cursor, const BYTE *end);
    HRESULT mutelist_add(XoMutelist *list, ULONGLONG user_id);
    HRESULT mutelist_remove(XoMutelist *list, ULONGLONG user_id);
    // require a list with at most XO_FRIENDS entries. each friend needs an ID
    // and gamertag. guests and entries with both sent and received requests are
    // invalid.
    //
    // pending_allowed permits the versions XO_FRIEND_ADDED and
    // XO_FRIEND_REMOVED. an XO_FRIEND_ADDED entry then needs no gamertag
    BOOL friend_list_is_valid(XoFriendList *list, BOOL pending_allowed);
    BOOL mutelist_is_valid(XoMutelist *list);
    // start presence over, with new random keys. what it still holds leaks, so
    // call presence_cleanup first
    HRESULT presence_startup();
    // free per-user presence data, close caches and clear the tasks. each task
    // record remains allocated until its caller closes it
    void presence_cleanup();
    HRESULT presence_requests_continue(XONLINETASK_HANDLE task);
    HRESULT mutelist_read_continue(XONLINETASK_HANDLE task);
    HRESULT mutelist_write_continue(XONLINETASK_HANDLE task);
    int friend_compare(const XONLINE_FRIEND *first,
                       const XONLINE_FRIEND *second);
    HRESULT friends_sort(XoFriendList *list);
    HRESULT friend_reposition(XoFriendList *list, DWORD index);
    HRESULT friends_on_message(void *context, DWORD user, BOOL gone,
                               XoMessageSummary *summary);
    void friends_task_close(XONLINETASK_HANDLE task);
    HRESULT friends_parse(XoFriendList *list, WORD count, DWORD version,
                          const BYTE **cursor, const BYTE *end);
    // set the title, state and session for a friend. data and extra must fit in
    // XONLINE_FRIEND.data, with extra following data. a zero ID returns
    // E_INVALIDARG.
    //
    // mark new entries XO_FRIEND_ADDED. if the list is full, replace the last
    // entry only if it already has that mark. otherwise return E_FAIL
    HRESULT friend_presence_set(XoFriendList *list, ULONGLONG id, DWORD title,
                                DWORD state, ULONGLONG session, WORD data_size,
                                const BYTE *data, WORD extra_size,
                                const BYTE *extra);
    HRESULT friend_add(XoFriendList *list, ULONGLONG id, const char *gamertag,
                       DWORD length, DWORD state, DWORD version);
    HRESULT friend_remove(XoFriendList *list, ULONGLONG id, DWORD version);
    // clear the bits selected by mask for friend id, then set the bits in state
    void friend_state_set(XoFriendList *list, ULONGLONG id, DWORD mask,
                          DWORD state);
    void friend_invite_receive(XoFriendList *list, ULONGLONG id, DWORD title,
                               ULONGLONG invite_session, ULONGLONG invite_time);
    void friends_invites_clear(XoFriendList *list);
    HRESULT presence_logon_continue(XONLINETASK_HANDLE task);
    // apply a poll's reply to its user's attributes and friends. it returns the
    // last friend change's result, or the reply's own where it has no change. a
    // reply whose own result is a failure returns XONLINE_E_INTERNAL_ERROR. a
    // malformed one returns XONLINE_E_OVERFLOW, and the updates before the
    // fault stay.
    //
    // a reply for an id that no user has corrupts memory
    HRESULT presence_updates_parse(const BYTE *message, ULONGLONG length);
    HRESULT friends_task_continue(XONLINETASK_HANDLE task);
    // make a task of kind for user, freed by its close, or leave *task null
    HRESULT presence_task_create(XoPresenceTask **task, void *event,
                                 XoPresenceTaskKind kind, DWORD user);
    // start the presence task for four user slots. the task borrows users until
    // completion and can update each hr from the service response. reset the
    // presence record and lists for each new user. skip guests and users
    // already signed in.
    //
    // on failure, *task remains null. any lists created so far remain in the
    // presence array and the task record leaks
    HRESULT presence_logon_start(XONLINE_USER *users, void *event,
                                 XoPresenceTask **task);
    // clear user_records[user]. it returns S_OK
    HRESULT user_record_clear(DWORD user);

    // free details, and its block
    HRESULT message_details_free(XoMessageDetails *details);
    // remove the first handler with these notice, details, user and context
    void message_handler_remove(XoMessageNoticeCallback notice,
                                XoMessageDetailsCallback details, DWORD user,
                                void *context);
    // return the result in a friend request's messaging task. a list, summary
    // or details task has none
    XoMessageResult *message_task_result(XONLINETASK_HANDLE task);
    // index of the logged-in user who owns this messaging task
    DWORD message_task_user(XONLINETASK_HANDLE handle);
    // check whether this title receives notifications for messages of this kind
    // from other titles. flags contains XO_NOTIFIED_ bits
    BOOL message_kind_is_shown(BYTE kind, DWORD flags);
    HRESULT message_task_alloc(BOOL from_heap, DWORD first_size,
                               DWORD request_size, DWORD buffer_size,
                               DWORD user, XoTaskContinue continue_task,
                               XoTaskClose close_task, void *event,
                               XoMessageTask **task, void **first,
                               void **request, void **buffer);
    void message_task_close(XONLINETASK_HANDLE handle);
    // check a service reply against the limits in XoMessageSummary. valid
    // summaries have XO_MESSAGE_DETAILS_WANTED cleared
    BOOL message_summary_validate(XoMessageSummary *summary);
    BOOL message_details_validate(DWORD size, BYTE *details,
                                  XoMessageSummary *summary, ULONGLONG *total);
    void message_list_tell_gone(DWORD user, XoMessageSummary *summary);
    void message_list_on_details(DWORD user, XoMessageSummary *summary,
                                 XoMessageTask *task);
    // close the pending tasks and free the list
    void message_list_free(DWORD user, XoMessageList *list);
    BOOL message_is_for_title(XoMessageSummary *summary, BOOL *listed);
    HRESULT message_request_create(BOOL from_heap, DWORD type,
                                   DWORD request_size, DWORD buffer_size,
                                   DWORD user, XoTaskContinue continue_task,
                                   void *event, XoMessageTask **task,
                                   XoMessageRequest **request, BYTE **buffer);
    HRESULT message_details_continue(XONLINETASK_HANDLE handle);
    BOOL message_list_insert(DWORD user, XoMessageSummary *summary);
    HRESULT message_details_request(BOOL from_heap, DWORD user, DWORD id,
                                    WORD details_size, DWORD flags_to_set,
                                    DWORD flags_to_clear, void *event,
                                    XONLINETASK_HANDLE *task);
    HRESULT message_list_continue(XONLINETASK_HANDLE handle);
    HRESULT message_summary_continue(XONLINETASK_HANDLE handle);
    BOOL message_summary_task_is_for(XONLINETASK_HANDLE handle, DWORD user,
                                     DWORD id);
    HRESULT message_list_request(DWORD user, void *event,
                                 XONLINETASK_HANDLE *task);
    HRESULT message_summary_request(DWORD user, DWORD id, void *event,
                                    XONLINETASK_HANDLE *task);
    // advance the current messaging request or start another. only one runs
    // across all users. new requests borrow task->event. a bug prevents retries
    // if a request fails to start
    void messaging_poll(XONLINETASK_HANDLE task);
    // finish the friend request with the service result and signal the event.
    // map the HRESULTs for ERROR_USER_EXISTS and ERROR_NO_SUCH_USER to
    // XO_E_PRESENCE_USER_EXISTS and XO_E_PRESENCE_NO_SUCH_USER
    void friend_request_complete(XONLINETASK_HANDLE task, HRESULT hr);
    // clear the value at presence[user].word if the pointer is non-null
    void presence_word_clear(DWORD user);
    // call presence_word_clear only for XO_MESSAGE_KIND_4 summaries
    void message_presence_word_clear(DWORD user, XoMessageSummary *summary);

    HRESULT stats_results(XONLINETASK_HANDLE task, DWORD count,
                          XONLINE_STAT_SPEC *specs, DWORD buffer_size,
                          BYTE *buffer);
    HRESULT stats_enumerate_results(XONLINETASK_HANDLE task, DWORD row_capacity,
                                    XoStatsRow *rows, DWORD stat_capacity,
                                    XONLINE_STAT *stats, DWORD *total,
                                    DWORD *count, DWORD buffer_size,
                                    BYTE *buffer);
    HRESULT stats_request_continue(XONLINETASK_HANDLE task);
    void stats_request_close(XONLINETASK_HANDLE task);
    HRESULT stats_upload_continue(XONLINETASK_HANDLE task);
    void stats_upload_close(XONLINETASK_HANDLE task);
    HRESULT stats_request_create(DWORD kind, DWORD data_size, DWORD buffer_size,
                                 void *event, XoStatsRequest **out);
    HRESULT stats_set(DWORD count, const XONLINE_STAT_SPEC *specs, void *event,
                      XONLINETASK_HANDLE *task);
    HRESULT stats_enumerate(const XUID *user, DWORD rank, DWORD rows,
                            DWORD leaderboard, DWORD stat_count,
                            const WORD *stat_ids, void *event,
                            XONLINETASK_HANDLE *task);
    // make request's upload task from data, a reply that asks for an upload. it
    // returns XO_S_STATS_UPLOAD_READY, XO_E_STATS_UPLOAD_INVALID for too many
    // entries, or XO_E_STATS_UPLOAD_NAME for too long a name. data whose parts
    // are longer than upload_data overruns request. nothing reads length
    HRESULT stats_upload_prepare(XoStatsRequest *request, const BYTE *data,
                                 DWORD length);

    // give the port the router mapped, or 0 until the task succeeds. it returns
    // the task's result
    HRESULT upnp_task_results(XONLINETASK_HANDLE handle, WORD *port);
    void upnp_on_service(XoXmlQuery *service, XoUpnpParseResult *result,
                         XoXmlElement *ancestors, BOOL *more);
    void upnp_attributes_split(char *text, char **names, char **values,
                               DWORD capacity, DWORD *count);
    char *upnp_local_name(char *name, XoXmlElement *ancestors,
                          XoXmlElement *element, DWORD depth);
    BOOL upnp_name_is(char *name, const char *wanted, XoXmlElement *ancestors,
                      XoXmlElement *element, DWORD depth);
    HRESULT upnp_url_parse(char *url, DWORD *default_address, WORD default_port,
                           sockaddr_in *address, char **path);
    HRESULT upnp_search(XoUpnpTask *task);
    HRESULT upnp_search_answer_read(XoUpnpTask *task);
    void upnp_mapping_request_build(XoUpnpTask *task, WORD port);
    // end the task, but leave its record
    void upnp_task_close(XONLINETASK_HANDLE handle);
    void upnp_on_mapping_answer(XoXmlQuery *answer, XoUpnpParseResult *result,
                                XoXmlElement *ancestors, BOOL *more);
    void upnp_xml_parse(char *text, XoXmlQuery *query,
                        XoUpnpParseResult *result);
    void upnp_port_next(XoUpnpTask *task);
    HRESULT upnp_description_read(XoUpnpTask *task);
    HRESULT upnp_mapping_answer_read(XoUpnpTask *task, DWORD status);
    // advance the task once. return XONLINETASK_S_RUNNING,
    // XONLINETASK_S_SUCCESS or an XO_E_UPNP_ error
    HRESULT upnp_task_continue(XONLINETASK_HANDLE handle);
    // request a port mapping at gateway. active_logon must be set and the
    // caller must zero task first. startup returns S_OK even if the task
    // already failed. check the task result separately
    HRESULT upnp_task_start(DWORD gateway, WORD port, void *event,
                            XoUpnpTask *task);

    // these XNet wrappers call the corresponding XnStack methods described in
    // xnet/stack.h. xnet_logon_poll also saves a changed lease.
    // xnet_settings_apply_saved applies saved settings only in ADDRESSING_NONE
    void xnet_xonline_set(CXo *xo);
    BOOL xnet_logon_users_set(const ULONGLONG *users);
    DWORD xnet_user_attr1_get(DWORD user);
    BOOL xnet_user_attrs_read(DWORD user, DWORD *attrs, unsigned int count);
    BOOL xnet_user_attrs_update(DWORD user, const DWORD *attrs,
                                unsigned int count);
    DWORD xnet_user_event_add(DWORD user, void *event);
    DWORD xnet_user_event_remove(DWORD user, DWORD slot);
    void xnet_rate_limit_set(DWORD bits_per_sec, DWORD seconds);
    void xnet_keyex_clock_reset();
    void xnet_logon_end();
    void xnet_event_timer_set(XnEventTimer *timer, void *event, DWORD timeout);
    void xnet_dpc_level_set(BOOL raise);
    void xnet_logon_start(XnIpAddr address, const ULONGLONG *users,
                          void *event);
    DWORD xnet_nat_probe(XnIpAddr address, BOOL reset);
    void xnet_settings_apply_saved();
    DWORD xnet_logon_poll(BYTE *online, DWORD *reason);
};

// null before XOnlineStartup and after XOnlineCleanup
extern CXo *xo_object;

// the attributes of the library's blocks, for XMemAllocDefault and
// XMemFreeDefault. a block's tag is or'ed in
#define XO_ALLOC_ATTRIBUTES 0x21880000
#define XO_FREE_ATTRIBUTES 0x21882000 // of a block freed without its tag

// the library's XMemAllocDefault and XMemFreeDefault. xo_mem_free takes null
void *xo_mem_alloc(DWORD size, DWORD tag);
void xo_mem_free(void *memory, DWORD tag);

#endif
