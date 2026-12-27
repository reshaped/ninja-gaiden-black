// XAPI handles UTF-8 to UTF-16 conversion. the kernel handles the console code
// page

#include <string.h>
#include <winbase.h>
#include <winerror.h>
#include <winnls.h>
#include <winnt.h>
#include <xboxkrnl.h>
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xapi/multi_byte/values.inc"

typedef struct UNICODE_STRING {
    unsigned short Length; // bytes, as is MaximumLength
    unsigned short MaximumLength;
    WCHAR *Buffer;
} UNICODE_STRING;

// amount to subtract from the UTF8ToUnicode byte sum to get the character,
// indexed by trailing byte count
unsigned long XapiUTF8Offsets[6] = {
#include "xapi/multi_byte/XapiUTF8Offsets.inc"
};

// the bytes after the first in a sequence, by the first
char XapiUTF8TrailingBytes[256] = {
#include "xapi/multi_byte/XapiUTF8TrailingBytes.inc"
};

// what is written for a character past XapiUTF8MaximumUtf16
unsigned long XapiUTF8ReplacementChar = UTF8_REPLACEMENT_CHAR_INITIAL;

// the last character one WCHAR holds
unsigned long XapiUTF8MaximumBmp = UTF8_MAXIMUM_BMP_INITIAL;

unsigned long XapiUTF8MaximumUtf16 = UTF8_MAXIMUM_UTF16_INITIAL;

// code points above XapiUTF8MaximumBmp through XapiUTF8MaximumUtf16 use a
// surrogate pair. subtract XapiUTF8HalfBase and split the result at
// XapiUTF8HalfShift to get each half's payload
int XapiUTF8HalfShift = UTF8_HALF_SHIFT_INITIAL;

unsigned long XapiUTF8HalfBase = UTF8_HALF_BASE_INITIAL;

unsigned long XapiUTF8HalfMask = UTF8_HALF_MASK_INITIAL;

unsigned long XapiUTF8SurrogateHighStart = UTF8_SURROGATE_HIGH_START_INITIAL;

unsigned long XapiUTF8SurrogateLowStart = UTF8_SURROGATE_LOW_START_INITIAL;

unsigned long unread_41c960[217] = {
#include "xapi/multi_byte/unread_41c960.inc"
};

// MultiByteToWideChar for UTF-8
int __stdcall UTF8ToUnicode(const char *source, int source_length,
                            WCHAR *target, int target_length)
{
    int wchars = 0;
    const unsigned char *next = (const unsigned char *)source;
    WCHAR *out = target;
    unsigned long character;
    unsigned short trailing;

    if (source_length == -1) {
        source_length = strlen(source) + 1;
    }
    while ((const char *)next - source < source_length) {
        character = 0;
        trailing = XapiUTF8TrailingBytes[*next];
        // @bug memory: > where >= was meant. a sequence cut one byte short is
        // converted with the byte past the source
        if ((const char *)next + trailing - source > source_length) {
            break;
        }
        // each case falls through, 6 bits up for each byte left
        switch (trailing) {
        case 5:
            character += *next++;
            character <<= 6;
        case 4:
            character += *next++;
            character <<= 6;
        case 3:
            character += *next++;
            character <<= 6;
        case 2:
            character += *next++;
            character <<= 6;
        case 1:
            character += *next++;
            character <<= 6;
        case 0:
            character += *next++;
        }
        character -= XapiUTF8Offsets[trailing];
        // a WCHAR counts whether target has room for it or not
        if (character <= XapiUTF8MaximumBmp) {
            if (++wchars <= target_length) {
                *out++ = (WCHAR)character;
            }
        } else if (character > XapiUTF8MaximumUtf16) {
            if (++wchars <= target_length) {
                *out++ = (WCHAR)XapiUTF8ReplacementChar;
            }
        } else {
            character -= XapiUTF8HalfBase;
            if (++wchars <= target_length) {
                *out++ = (WCHAR)((character >> XapiUTF8HalfShift) +
                                 XapiUTF8SurrogateHighStart);
            }
            if (++wchars <= target_length) {
                *out++ = (WCHAR)((character & XapiUTF8HalfMask) +
                                 XapiUTF8SurrogateLowStart);
            }
        }
    }
    if (target_length == 0) {
        return wchars;
    }
    if (target_length < wchars) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return wchars;
}

int __stdcall MultiByteToWideChar(unsigned int code_page, unsigned long flags,
                                  const char *source, int source_length,
                                  WCHAR *target, int target_length)
{
    STRING ansi;
    UNICODE_STRING unicode;
    NTSTATUS status;
    unsigned short length; // characters, with a null

    if (code_page == CP_UTF7) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (code_page == CP_UTF8) {
        return UTF8ToUnicode(source, source_length, target, target_length);
    }
    // @bug arithmetic: length keeps the low 16 bits of the count. a source of
    // 65,535 characters counts as 0, and a longer one is cut short
    if (source_length == -1) {
        length = (unsigned short)(strlen(source) + 1);
    } else {
        length = (unsigned short)(source_length + 1);
    }
    if (target_length == 0) {
        return length;
    }
    if (target_length < length) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    ansi.Buffer = (char *)source;
    ansi.Length = length - 1;
    ansi.MaximumLength = length;
    unicode.Buffer = target;
    unicode.Length = (length - 1) * sizeof(WCHAR);
    // @bug arithmetic: MaximumLength keeps 16 bits, so the kernel is told of
    // less room than a target of 32,768 characters or more has
    unicode.MaximumLength = target_length * sizeof(WCHAR);
    status = RtlAnsiStringToUnicodeString(&unicode, &ansi, FALSE);
    if (NT_SUCCESS(status)) {
        return length;
    }
    SetLastError(RtlNtStatusToDosError(status));
    return 0;
}
