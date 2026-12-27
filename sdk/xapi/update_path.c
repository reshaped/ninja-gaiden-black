// title update paths on the T: drive

#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include "xapi/reboot.h"
#include "xapi/update_path/text.inc"

BOOL __stdcall BuildUpdateFilePath(const char *name, char *path,
                                   unsigned long *size)
{
    int length = _snprintf(path, *size, UPDATE_DIRECTORY_TEXT "%s", name);
    // @bug memory: a path of exactly *size characters passes, but _snprintf
    // writes it without its null
    if (length < 0) {
        *size = strlen(name) + sizeof(UPDATE_DIRECTORY_TEXT);
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    *size = length + 1;
    return TRUE;
}
