// the hard disk's configuration area, and the network's settings in its
// sector 0. XOnline keeps sectors of its own in the area
#ifndef XNET_CONFIG_H
#define XNET_CONFIG_H
#include <windef.h>
#include <winnt.h>

#define XN_CONFIG_SECTORS 24
#define XN_CONFIG_DATA_SIZE 0x1ec // a caller's bytes in each sector

// the random stream's seed. each start of the stack uses it, and saves a new
// one for the next start
struct XnRandomSeed {
    DWORD seed[5];
};

// the network's settings. addresses are in network order, and a string ends at
// its first 0
#pragma pack(push, 4)
struct XnSettings {
    XnRandomSeed seed;
    DWORD unk_14; // 0 in new settings. nothing reads it
    BYTE unk_18[16]; // nothing reads or sets it
    // an HMAC-SHA1 over signature and all after it, then signature again, under
    // the hard disk's key
    BYTE digest[20];
    DWORD signature; // XN_SETTINGS_SIGNATURE
    WORD flags; // XN_SETTINGS_ flags
    BYTE enet_addr[6]; // the station address XN_SETTINGS_ENET_ADDR asks for
    DWORD static_addr;
    DWORD static_mask;
    DWORD static_gateway;
    DWORD static_dns[2];
    char host_name[40]; // what DHCP is told
    char ppp_user[64];
    char ppp_password[64];
    char pppoe_ac_name[40];
    char pppoe_service[40];
    // the system time the lease below was saved at, or 0 for no lease
    LARGE_INTEGER lease_saved;
    // lease time remaining at lease_saved, capped at dhcp_saved_lease_max_days
    DWORD lease_seconds;
    DWORD lease_addr;
    DWORD lease_mask;
    DWORD lease_server;
    DWORD lease_gateways[4]; // the list ends at its first 0
    DWORD lease_dns[4]; // the list ends at its first 0
    BYTE nat_gateway[6]; // the station address of nat_port's gateway
    // the secure port that gateway maps, in host order, or 0 for 3074
    WORD nat_port;
    // the last PPPoE session, and its access concentrator. a later discovery
    // ends the session when that access concentrator offers again
    BYTE pppoe_ac[6];
    WORD pppoe_session;
    BYTE unk_19c[76]; // nothing reads it
    DWORD signature_end; // XN_SETTINGS_SIGNATURE_END
};
#pragma pack(pop)

#define XN_SETTINGS_SIGNATURE 'XBV2'
#define XN_SETTINGS_SIGNATURE_END 'XBCP'
#define XN_SETTINGS_ENET_ADDR 0x1
#define XN_SETTINGS_PPPOE 0x2
#define XN_SETTINGS_STATIC_ADDR 0x4
#define XN_SETTINGS_STATIC_DNS 0x8

extern "C" {

// open the disk's partition that holds the area. it returns
// INVALID_HANDLE_VALUE when it cannot
HANDLE __stdcall xnet_config_open(void);
// handle may be INVALID_HANDLE_VALUE. it returns TRUE
BOOL __stdcall xnet_config_close(HANDLE handle);

// each moves XN_CONFIG_DATA_SIZE bytes of data, and ignores size. each returns
// FALSE for INVALID_HANDLE_VALUE, for a sector past the area and for a disk
// error

// read a sector's data. it also returns FALSE for a sector that was never
// written or is damaged. a failure leaves data as it was
BOOL __stdcall xnet_config_read(HANDLE handle, DWORD sector, void *data,
                                DWORD size);
BOOL __stdcall xnet_config_write(HANDLE handle, DWORD sector, const void *data,
                                 DWORD size);

// add size bytes at data as 32-bit words, each carry added back in. bytes past
// the last whole word are left out
DWORD __stdcall xnet_config_sum(const void *data, DWORD size);

// write a signed copy of settings to sector 0. it returns FALSE on failure
BOOL __stdcall xnet_settings_save(const XnSettings *settings);
// read sector 0 into *settings, and return TRUE. a failed read leaves *settings
// as it was. settings whose digest is then wrong are cleared from signature on,
// and saved
BOOL __stdcall xnet_settings_load(XnSettings *settings);
// save the current DHCP lease and PPPoE session. unless force is set, save only
// a new lease or session. clear the saved lease if no lease is active or too
// little time remains. clear_session discards the saved session. return TRUE
// even if no stack exists and nothing changes
BOOL __stdcall xnet_settings_save_lease(BOOL force, BOOL clear_session);
// make port the stack's secure port, in host order, or 3074 for 0. while the
// console holds a lease that a DHCP server has confirmed, the settings keep the
// port, with that server as nat_gateway. without a stack it does nothing. it
// returns TRUE
BOOL __stdcall xnet_settings_set_secure_port(WORD port);
}

#endif
