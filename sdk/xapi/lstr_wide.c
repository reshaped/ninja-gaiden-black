// Win32 wide string functions

#include <excpt.h>
#include <string.h>
#include <winbase.h>
#include <winnls.h>

int __stdcall lstrcmpW(const WCHAR *a, const WCHAR *b)
{
    int result = CompareStringW(0, a, -1, b, -1);
    // CompareStringW fails only for a null string, which sorts first
    if (result == 0) {
        if (a) {
            if (b) {
                return wcscmp(a, b);
            }
            return 1;
        }
        return b ? -1 : 0;
    }
    return result - CSTR_EQUAL;
}

WCHAR *__stdcall lstrcpyW(WCHAR *to, const WCHAR *from)
{
    __try {
        return wcscpy(to, from);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
