#include <string.h>
#include <winbase.h>
#include <winnt.h>
#include "file/install.h"
#include "file/slots.h"
#include "file/install_write/text.inc"

// like file_open_read (file/slots.h), but opens for writing and creates a
// missing file
// @hack link: file_open_write is __forceinline, not inline. this keeps
// install_record_write out of line in its callers
static __forceinline int file_open_write(const char *path)
{
    FileSlot *slot;
    int number;
    for (number = 1; number <= FILE_SLOTS; number++) {
        slot = file_slot(number);
        if (!slot->handle) {
            break;
        }
    }
    if (number > FILE_SLOTS) {
        return -1;
    }
    void *handle =
        CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                    OPEN_ALWAYS, 0, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    slot->handle = handle;
    slot->flags = FILE_SLOT_WRITE;
    slot->buffer = 0;
    slot->length = 0;
    slot->transferred = 0;
    memset(&slot->overlapped, 0, sizeof(slot->overlapped));
    return number;
}

void install_record_write(char *buffer, unsigned long length)
{
    char path[16] = INSTALL_RECORD_PATH_TEXT;
    int number = file_open_write(path);
    file_write(number, buffer, length);
    file_close(number);
}
