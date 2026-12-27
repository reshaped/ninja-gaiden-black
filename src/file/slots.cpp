#include <limits.h>
#include <winbase.h>
#include <winerror.h>
#include "file/slots.h"

FileSlot file_slots[FILE_SLOTS];

int file_close(int number)
{
    FileSlot *slot = file_slot(number);
    if (!slot) {
        return -1;
    }
    if (!slot->handle) {
        return 0;
    }
    if ((slot->flags & FILE_SLOT_OVERLAPPED) &&
        !GetOverlappedResult(slot->handle, &slot->overlapped,
                             &slot->transferred, TRUE)) {
        return -1;
    }
    CloseHandle(slot->handle);
    slot->handle = 0;
    return 1;
}

int file_read(int number, char *buffer, unsigned long length)
{
    FileSlot *slot = file_slot(number);
    if (!slot) {
        return -1;
    }
    if (!slot->handle) {
        return -1;
    }
    if (!(slot->flags & FILE_SLOT_READ)) {
        return -1;
    }
    if (!buffer) {
        if (!slot->buffer) {
            return -1;
        }
        buffer = slot->buffer + slot->transferred;
    }
    slot->buffer = buffer;
    slot->length = length;
    if (slot->flags & FILE_SLOT_OVERLAPPED) {
        slot->overlapped.Offset += slot->transferred;
        slot->transferred = 0;
        if (!ReadFile(slot->handle, buffer, length, &slot->transferred,
                      &slot->overlapped)) {
            unsigned long error = GetLastError();
            if (error == ERROR_HANDLE_EOF) {
                return 2;
            }
            if (error == ERROR_IO_PENDING) {
                return 0;
            }
            return -1;
        }
    } else {
        slot->transferred = 0;
        if (!ReadFile(slot->handle, buffer, length, &slot->transferred, 0)) {
            return -1;
        }
    }
    return 1;
}

int file_write(int number, char *buffer, unsigned long length)
{
    FileSlot *slot = file_slot(number);
    if (!slot) {
        return -1;
    }
    if (!slot->handle) {
        return -1;
    }
    if (!(slot->flags & FILE_SLOT_WRITE)) {
        return -1;
    }
    if (!buffer) {
        if (!slot->buffer) {
            return -1;
        }
        buffer = slot->buffer + slot->transferred;
    }
    slot->buffer = buffer;
    slot->length = length;
    if (slot->flags & FILE_SLOT_OVERLAPPED) {
        slot->overlapped.Offset += slot->transferred;
        slot->transferred = 0;
        if (!WriteFile(slot->handle, buffer, length, &slot->transferred,
                       &slot->overlapped)) {
            unsigned long error = GetLastError();
            if (error == ERROR_IO_PENDING) {
                return 0;
            }
            if (error == ERROR_HANDLE_EOF) {
                return 1;
            }
            return -1;
        }
    } else {
        slot->transferred = 0;
        if (!WriteFile(slot->handle, buffer, length, &slot->transferred, 0)) {
            return -1;
        }
    }
    return 1;
}

int file_size(int number)
{
    FileSlot *slot = file_slot(number);
    if (!slot || !slot->handle) {
        return -1;
    }
    unsigned long high;
    unsigned long size = GetFileSize(slot->handle, &high);
    // @bug uninitialized: a GetFileSize that fails leaves high unwritten, and
    // the test reads it. size is then past INT_MAX, so the answer is -1
    // whatever high holds
    if (high > 0 || size > INT_MAX) {
        return -1;
    }
    return size;
}
