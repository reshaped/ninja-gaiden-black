// hard disk configuration area, network settings and CXo calls into the stack

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xnet/section.h"
#include "xnet/addr.h"
#include "xnet/addressing/addressing.h"
#include "xnet/base.h"
#include "xnet/config.h"
#include "xnet/stack.h"
#include "xnet/timer.h"
#include "xnet/xnet.h"
#include "xonline/client.h"
#include "xnet/config/text.inc"

#define CONFIG_FIRST_SECTOR 8 // where the area begins in partition 0
#define CONFIG_SECTOR_SIGNATURE 0x79132568
#define CONFIG_SECTOR_TRAILER 0xaa550000
#define CONFIG_SECTOR_VERSION 1 // minimum version accepted on read
#define XN_SETTINGS_SECTOR 0
// the bytes that XnSettings' digest covers
#define XN_SETTINGS_SIGNED_SIZE                                                \
    (sizeof(XnSettings) - offsetof(XnSettings, signature))

// a sector of the area as the disk holds it
struct XnConfigSector {
    DWORD signature; // CONFIG_SECTOR_SIGNATURE
    DWORD version;
    DWORD unk_8; // written as 1. a read refuses 0
    BYTE data[XN_CONFIG_DATA_SIZE];
    DWORD sum; // the complement of xnet_config_sum over the sector, sum at 0
    DWORD trailer; // CONFIG_SECTOR_TRAILER
};

HANDLE __stdcall xnet_config_open(void)
{
    STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    HANDLE handle;
    RtlInitAnsiString(&name, CONFIG_PARTITION_TEXT);
    attributes.RootDirectory = 0;
    attributes.Attributes = OBJ_CASE_INSENSITIVE;
    attributes.ObjectName = &name;
    if (!NT_SUCCESS(NtOpenFile(
            &handle, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes,
            &io_status, FILE_SHARE_READ | FILE_SHARE_WRITE,
            FILE_SYNCHRONOUS_IO_ALERT))) {
        handle = INVALID_HANDLE_VALUE;
    }
    return handle;
}

BOOL __stdcall xnet_config_close(HANDLE handle)
{
    if (handle != INVALID_HANDLE_VALUE) {
        NtClose(handle);
    }
    return TRUE;
}

void CXo::xnet_xonline_set(CXo *xo)
{
    xnet_stack->xonline_set(xo);
}

BOOL CXo::xnet_logon_users_set(const ULONGLONG *users)
{
    return xnet_stack->logon_users_set(users);
}

DWORD CXo::xnet_user_attr1_get(DWORD user)
{
    return xnet_stack->user_attr1_get(user);
}

BOOL CXo::xnet_user_attrs_read(DWORD user, DWORD *attrs, unsigned int count)
{
    return xnet_stack->user_attrs_read(user, attrs, count);
}

BOOL CXo::xnet_user_attrs_update(DWORD user, const DWORD *attrs,
                                 unsigned int count)
{
    return xnet_stack->user_attrs_update(user, attrs, count);
}

DWORD CXo::xnet_user_event_add(DWORD user, void *event)
{
    return xnet_stack->user_event_add(user, event);
}

DWORD CXo::xnet_user_event_remove(DWORD user, DWORD slot)
{
    return xnet_stack->user_event_remove(user, slot);
}

void CXo::xnet_rate_limit_set(DWORD bits_per_sec, DWORD seconds)
{
    xnet_stack->rate_limit_set(bits_per_sec, seconds);
}

void CXo::xnet_keyex_clock_reset()
{
    xnet_stack->keyex_clock_reset();
}

void CXo::xnet_logon_end()
{
    xnet_stack->logon_end();
}

void CXo::xnet_event_timer_set(XnEventTimer *timer, void *event, DWORD timeout)
{
    xnet_stack->event_timer_set(timer, event, timeout);
}

void CXo::xnet_dpc_level_set(BOOL raise)
{
    xnet_stack->dpc_level_set(raise);
}

BOOL __stdcall xnet_config_read(HANDLE handle, DWORD sector, void *data,
                                DWORD size)
{
    if (handle == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    if (sector >= XN_CONFIG_SECTORS) {
        return FALSE;
    }
    XnConfigSector buffer;
    LARGE_INTEGER offset;
    offset.QuadPart = (sector + CONFIG_FIRST_SECTOR) * sizeof(buffer);
    IO_STATUS_BLOCK io_status;
    if (!NT_SUCCESS(NtReadFile(handle, 0, 0, 0, &io_status, &buffer,
                               sizeof(buffer), &offset))) {
        return FALSE;
    }
    DWORD sum_read = buffer.sum;
    buffer.sum = 0;
    // @hack redundant: store the new sum in the sector before comparing it. the
    // computed value could go straight into the comparison with sum_read
    buffer.sum = ~xnet_config_sum(&buffer, sizeof(buffer));
    if (buffer.signature != CONFIG_SECTOR_SIGNATURE ||
        buffer.trailer != CONFIG_SECTOR_TRAILER ||
        buffer.version < CONFIG_SECTOR_VERSION || buffer.unk_8 < 1 ||
        buffer.sum != sum_read) {
        return FALSE;
    }
    memcpy(data, buffer.data, sizeof(buffer.data));
    return TRUE;
}

BOOL __stdcall xnet_config_write(HANDLE handle, DWORD sector, const void *data,
                                 DWORD size)
{
    if (handle == INVALID_HANDLE_VALUE) {
        return FALSE;
    }
    if (sector >= XN_CONFIG_SECTORS) {
        return FALSE;
    }
    XnConfigSector buffer;
    LARGE_INTEGER offset;
    offset.QuadPart = (sector + CONFIG_FIRST_SECTOR) * sizeof(buffer);
    buffer.signature = CONFIG_SECTOR_SIGNATURE;
    buffer.version = CONFIG_SECTOR_VERSION;
    buffer.unk_8 = 1;
    buffer.trailer = CONFIG_SECTOR_TRAILER;
    memcpy(buffer.data, data, sizeof(buffer.data));
    buffer.sum = 0;
    buffer.sum = ~xnet_config_sum(&buffer, sizeof(buffer));
    IO_STATUS_BLOCK io_status;
    if (!NT_SUCCESS(NtWriteFile(handle, 0, 0, 0, &io_status, &buffer,
                                sizeof(buffer), &offset))) {
        return FALSE;
    }
    return TRUE;
}

BOOL __stdcall xnet_settings_save(const XnSettings *settings)
{
    HANDLE handle =
        xnet_stack != 0 ? xnet_stack->config_volume : xnet_config_open();
    XnSettings copy = *settings;
    copy.signature = XN_SETTINGS_SIGNATURE;
    copy.signature_end = XN_SETTINGS_SIGNATURE_END;
    xnet_hmac_digest(XboxHDKey, sizeof(XboxHDKey), (BYTE *)&copy.signature,
                     XN_SETTINGS_SIGNED_SIZE, (BYTE *)&copy.signature,
                     sizeof(copy.signature), copy.digest, sizeof(copy.digest));
    BOOL saved =
        xnet_config_write(handle, XN_SETTINGS_SECTOR, &copy, sizeof(copy));
    if (xnet_stack == 0) {
        xnet_config_close(handle);
    }
    return saved;
}

void CXo::xnet_logon_start(XnIpAddr address, const ULONGLONG *users,
                           void *event)
{
    xnet_stack->logon_start(address, users, event);
}

DWORD CXo::xnet_nat_probe(XnIpAddr address, BOOL reset)
{
    return xnet_stack->nat_probe(address, reset);
}

BOOL __stdcall xnet_settings_load(XnSettings *settings)
{
    HANDLE handle =
        xnet_stack != 0 ? xnet_stack->config_volume : xnet_config_open();
    // @bug uninitialized: a read that fails is ignored, and leaves *settings as
    // the caller had it, a local that no caller sets. the reset below then
    // saves seed and unk_18 with whatever bytes the local held
    xnet_config_read(handle, XN_SETTINGS_SECTOR, settings, sizeof(*settings));
    DWORD signature = XN_SETTINGS_SIGNATURE;
    if (!xnet_hmac_verify(XboxHDKey, sizeof(XboxHDKey),
                          (BYTE *)&settings->signature, XN_SETTINGS_SIGNED_SIZE,
                          (BYTE *)&signature, sizeof(signature),
                          settings->digest, sizeof(settings->digest))) {
        memset(&settings->signature, 0, XN_SETTINGS_SIGNED_SIZE);
        settings->unk_14 = 0;
        settings->signature = XN_SETTINGS_SIGNATURE;
        settings->signature_end = XN_SETTINGS_SIGNATURE_END;
        xnet_settings_save(settings);
    }
    if (xnet_stack == 0) {
        xnet_config_close(handle);
    }
    return TRUE;
}

BOOL __stdcall xnet_settings_save_lease(BOOL force, BOOL clear_session)
{
    XnSettings settings;
    if (xnet_stack != 0 && (force || xnet_stack->addressing_lease_save(0))) {
        xnet_settings_load(&settings);
        xnet_stack->addressing_lease_save(&settings);
        if (clear_session) {
            memset(settings.pppoe_ac, 0, sizeof(settings.pppoe_ac));
            settings.pppoe_session = 0;
        }
        xnet_settings_save(&settings);
    }
    return TRUE;
}

BOOL __stdcall xnet_settings_set_secure_port(WORD port)
{
    XnSettings settings;
    if (xnet_stack != 0 && xnet_settings_load(&settings) &&
        xnet_stack->secure_port_set(&settings, port)) {
        xnet_settings_save(&settings);
    }
    return TRUE;
}

void CXo::xnet_settings_apply_saved()
{
    XnSettings settings;
    if (xnet_stack->addressing_state == ADDRESSING_NONE &&
        xnet_settings_load(&settings)) {
        xnet_settings_apply(&settings, 0);
    }
}

DWORD CXo::xnet_logon_poll(BYTE *online, DWORD *reason)
{
    BOOL settings_changed = FALSE;
    DWORD state = xnet_stack->logon_poll(online, &settings_changed, reason);
    if (settings_changed) {
        xnet_settings_save_lease(TRUE, FALSE);
    }
    return state;
}
