// Win32's tests of memory, which touch a byte of each page

#include <excpt.h>
#include <winbase.h>
#include <windef.h>
#include "xboxkrnl/memory.h"

BOOL __stdcall IsBadReadPtr(const void *pointer, unsigned int size)
{
    const char *first;
    const char *last;
    const char *page;

    if (size != 0) {
        if (pointer == 0) {
            return TRUE;
        }
        first = pointer;
        last = first + size - 1;
        if (last < first) {
            return TRUE;
        }
        __try {
            *(volatile const char *)first;
            page = (const char *)((unsigned long)first & ~(PAGE_SIZE - 1));
            last = (const char *)((unsigned long)last & ~(PAGE_SIZE - 1));
            while (page != last) {
                page += PAGE_SIZE;
                *(volatile const char *)page;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return TRUE;
        }
    }
    return FALSE;
}

BOOL __stdcall IsBadWritePtr(void *pointer, unsigned int size)
{
    char *first;
    char *last;
    char *page;

    if (size != 0) {
        if (pointer == 0) {
            return TRUE;
        }
        first = pointer;
        last = first + size - 1;
        if (last < first) {
            return TRUE;
        }
        __try {
            *(volatile char *)first = *(volatile char *)first;
            page = (char *)((unsigned long)first & ~(PAGE_SIZE - 1));
            last = (char *)((unsigned long)last & ~(PAGE_SIZE - 1));
            while (page != last) {
                page += PAGE_SIZE;
                *(volatile char *)page = *(volatile char *)page;
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return TRUE;
        }
    }
    return FALSE;
}

BOOL __stdcall IsBadCodePtr(FARPROC function)
{
    return IsBadReadPtr((const void *)function, 1);
}
