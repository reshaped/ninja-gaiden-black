// a content package's metadata header, read and checked

#include <stddef.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xapi/content.h"
#include "xapi/error.h"
#include "xapi/meta_names.h"
#include "xapi/signature.h"

// size of the first read, through the header_size field
#define HEADER_LEAD_SIZE offsetof(XapiContentHeader, unk_1c)

// maximum chunk size for data following the record
#define DIGEST_READ_SIZE 0x200

// nothing reads this copy
const XapiMetaNames content_meta_names = {
#include "xapi/content/content_meta_names.inc"
};

// the format of a package's path in content_directory. nothing reads it
const char content_path_format[15] = {
#include "xapi/content/content_path_format.inc"
};

// write the content signature key of title_id into key, XC_SERVICE_DIGEST_SIZE
// bytes. it is the HMAC of the id under the console's hard disk key
void __stdcall XComputeContentSignatureKey(unsigned long title_id,
                                           unsigned char *key)
{
    XcHMAC(XboxHDKey, sizeof(XboxHDKey), (unsigned char *)&title_id,
           sizeof(title_id), 0, 0, key);
}

// write the expected header digest to digest. use the key for title_id, or the
// key for the header's title if title_id is 0. header_size must be at least
// sizeof(header->digest). the caller must position a non-null file at the end
// of the record. read the remaining header bytes from file, or omit them if
// file is null. on a failed or short read, return FALSE with the last error set
BOOL __stdcall XapiComputeContentHeaderSignature(void *file,
                                                 unsigned long title_id,
                                                 XapiContentHeader *header,
                                                 unsigned char *digest)
{
    unsigned char key[XC_SERVICE_DIGEST_SIZE];
    unsigned char context[XC_SHA_CONTEXT_SIZE];
    unsigned char buffer[DIGEST_READ_SIZE];
    IO_STATUS_BLOCK io_status;
    unsigned long left;
    unsigned long chunk;
    unsigned long length;
    NTSTATUS status;

    if (!title_id) {
        title_id = header->title_id;
    }
    XComputeContentSignatureKey(title_id, key);
    length = sizeof(*header);
    if (header->header_size < sizeof(*header)) {
        length = header->header_size;
    }
    XShaHmacInitialize(key, sizeof(key), context);
    XShaHmacUpdate(context, (unsigned char *)&header->magic,
                   length - sizeof(header->digest));
    if (file && header->header_size > sizeof(*header)) {
        left = header->header_size - sizeof(*header);
        while (left) {
            chunk = sizeof(buffer);
            if (left < sizeof(buffer)) {
                chunk = left;
            }
            status = NtReadFile(file, 0, 0, 0, &io_status, buffer, chunk, 0);
            if (!NT_SUCCESS(status)) {
                XapiSetLastNTError(status);
                return FALSE;
            }
            if (io_status.Information != chunk) {
                XapiSetLastNTError(STATUS_END_OF_FILE);
                return FALSE;
            }
            XShaHmacUpdate(context, buffer, chunk);
            left -= chunk;
        }
    }
    XShaHmacComputeFinal(context, key, sizeof(key), digest);
    return TRUE;
}

BOOL __stdcall XapiLoadContentMetadataHeader(void *file, unsigned long title_id,
                                             BOOL verify,
                                             XapiContentHeader *header)
{
    LARGE_INTEGER offset;
    IO_STATUS_BLOCK io_status;
    unsigned char digest[XC_SERVICE_DIGEST_SIZE];
    unsigned long size;
    NTSTATUS status;

    offset.QuadPart = 0;
    status = NtReadFile(file, 0, 0, 0, &io_status, header, HEADER_LEAD_SIZE,
                        &offset);
    if (!NT_SUCCESS(status)) {
        goto failed;
    }
    if (io_status.Information != HEADER_LEAD_SIZE) {
        status = STATUS_INVALID_DEVICE_REQUEST;
        goto failed;
    }
    size = header->header_size;
    if (size > sizeof(*header)) {
        size = sizeof(*header);
    }
    // @bug memory: a header_size below HEADER_LEAD_SIZE wraps the read length
    // to nearly 4 GB. the read can overrun the header record
    status = NtReadFile(file, 0, 0, 0, &io_status,
                        (unsigned char *)header + HEADER_LEAD_SIZE,
                        size - HEADER_LEAD_SIZE, 0);
    if (!NT_SUCCESS(status)) {
        goto failed;
    }
    if (io_status.Information != size - HEADER_LEAD_SIZE) {
        status = STATUS_INVALID_DEVICE_REQUEST;
        goto failed;
    }
    if (header->magic != XAPI_CONTENT_MAGIC) {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (size < sizeof(*header)) {
        memset((unsigned char *)header + size, 0, sizeof(*header) - size);
    }
    if (verify) {
        if (!XapiComputeContentHeaderSignature(file, title_id, header,
                                               digest)) {
            return FALSE;
        }
        if (memcmp(digest, header->digest, sizeof(digest)) != 0) {
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
    }
    return TRUE;

failed:
    XapiSetLastNTError(status);
    return FALSE;
}
