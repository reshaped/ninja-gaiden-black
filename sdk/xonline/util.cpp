// file size and hexadecimal conversion helpers

#include <limits.h>
#include <string.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xonline/client.h"
#include "xonline/section.h"

HRESULT CXo::file_size_set(void *file, DWORD size)
{
    IO_STATUS_BLOCK io_status;
    LARGE_INTEGER end_of_file;
    end_of_file.QuadPart = size;
    NTSTATUS status =
        NtSetInformationFile(file, &io_status, &end_of_file,
                             sizeof(end_of_file), FileEndOfFileInformation);
    if (!NT_SUCCESS(status)) {
        return HRESULT_FROM_WIN32(RtlNtStatusToDosError(status));
    }
    return S_OK;
}

#define HEX_DIGIT_BITS 4
#define DIGITS_MOST (sizeof(ULONGLONG) * CHAR_BIT / HEX_DIGIT_BITS)

HRESULT CXo::hex_parse(const char *text, DWORD length, ULONGLONG *value)
{
    ULONGLONG result = 0;
    DWORD digits = length != 0 ? length : strlen(text);
    if (digits <= DIGITS_MOST) {
        for (DWORD i = 0; i < digits; i++) {
            ULONGLONG digit = text[digits - 1 - i];
            if (digit >= '0' && digit <= '9') {
                digit -= '0';
            } else if (digit >= 'a' && digit <= 'f') {
                digit -= 'a' - 10;
            } else if (digit >= 'A' && digit <= 'F') {
                digit -= 'A' - 10;
            } else {
                return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
            }
            result |= digit << (i * HEX_DIGIT_BITS);
        }
        *value = result;
        return S_OK;
    }
    return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
}
