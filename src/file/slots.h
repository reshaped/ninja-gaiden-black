// open at most FILE_SLOTS files through the Xbox file API. slot numbers start
// at 1. an invalid slot returns -1
#ifndef FILE_SLOTS_H
#define FILE_SLOTS_H

#include <string.h>
#include <xtl.h>

#define FILE_SLOTS 4

// FileSlot.flags
#define FILE_SLOT_READ 0x001
#define FILE_SLOT_WRITE 0x002
// overlapped reads and writes return 0 while pending. EOF returns 2 for reads
// and 1 for writes. no caller opens a slot in this mode
#define FILE_SLOT_OVERLAPPED 0x100

struct FileSlot {
    void *handle; // null for a free slot
    unsigned int flags;
    char *buffer; // buffer for the last read or write
    unsigned long length; // the bytes the last read or write asked for
    OVERLAPPED overlapped;
    unsigned long transferred; // the bytes the last read or write moved
};

extern FileSlot file_slots[FILE_SLOTS];

// out-of-range slot numbers return null
inline FileSlot *file_slot(int number)
{
    if (number < 1 || number > FILE_SLOTS) {
        return 0;
    }
    return &file_slots[number - 1];
}

// open the file at path to read. returns the file's number, or -1 when no slot
// is free or the file won't open
// @hack link: force inlining in install_record_read, install_record_load,
// movie_start, sound_device_start and sound_effects_image_load
__forceinline int file_open_read(const char *path)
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
        CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                    OPEN_EXISTING, 0, 0);
    if (handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    slot->handle = handle;
    slot->flags = FILE_SLOT_READ;
    slot->buffer = 0;
    slot->length = 0;
    slot->transferred = 0;
    memset(&slot->overlapped, 0, sizeof(slot->overlapped));
    return number;
}

// return 1 on close, 0 for an unused slot and -1 for an invalid slot or failed
// wait
int file_close(int number);
// a null buffer continues in memory immediately after the last transfer. return
// -1 if no previous buffer exists or the read fails. even a short read returns
// 1. check FileSlot.transferred for the byte count
int file_read(int number, char *buffer, unsigned long length);
// null resumes at the previous buffer plus the actual byte count. return 1 on
// success or -1 for a missing buffer or failed write
int file_write(int number, char *buffer, unsigned long length);
// byte count, or -1 for a closed file, query failure or size above INT_MAX
int file_size(int number);

#endif
