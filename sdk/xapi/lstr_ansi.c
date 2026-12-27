// Win32's calls on narrow strings, which survive a bad pointer

#include <excpt.h>
#include <string.h>
#include <winbase.h>

char *__stdcall lstrcpynA(char *to, const char *from, int length)
{
    char *next;
    const char *source;

    __try {
        source = from;
        next = to;
        if (length) {
            while (length && *source) {
                *next++ = *source++;
                length--;
            }
            if (length) {
                *next = 0;
            } else {
                // the null takes the last place
                next--;
                *next = 0;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return to;
}

int __stdcall lstrlenA(const char *s)
{
    if (!s) {
        return 0;
    }
    __try {
        return strlen(s);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
