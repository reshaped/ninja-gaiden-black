#include <algorithm>
#ifdef NGB_ARM64
#include "archive_device.h"
#endif
#include "file/directory.h"
#include "file/partition.h"
#include "file/directory/text.inc"
#include "file/directory/values.inc"

LoadedDirectory *loaded_directory = &archive_directory;

char unread_44d434[] = UNREAD_TEXT;

int unread_44d43c = UNREAD_INITIAL;

LoadedDirectory archive_directory;

void directory_load(void *buffer, int size)
{
#ifdef NGB_ARM64
    // the mount owns the packed input and the live directory separately
    buffer = ngb::directory_buffer();
#else
    loaded_directory->directory = (FileDirectory *)buffer;
#endif
    loaded_directory->size = size;
    directory_relocate(file_read_named(DIRECTORY_NAME_TEXT, buffer));
}

void directory_relocate(unsigned long size)
{
    LoadedDirectory *loaded = loaded_directory;
#ifdef NGB_ARM64
    loaded->directory = ngb::bind_directory(ngb::directory_buffer(), size);
#else
    FileDirectory *directory = loaded->directory;
    directory->files = (FileEntry *)((char *)directory + (int)directory->files);
    directory->archives =
        (ArchiveEntry *)((char *)directory + (int)directory->archives);
    ArchiveEntry *archive = directory->archives;
    for (unsigned int i = 0; i < directory->archive_count; i++, archive++) {
        archive->files = (short *)((char *)archive + (int)archive->files);
    }
#endif
    loaded->relocated = 1;
}

short archive_count(void)
{
    return (short)loaded_directory->directory->archive_count;
}

const char *archive_name(short archive)
{
    return loaded_directory->directory->archives[archive].name;
}

short archive_file_index(short archive, short file)
{
    ArchiveEntry *entry = &loaded_directory->directory->archives[archive];
    short *first = entry->files;
    short *last = first + entry->count;
    short *found = std::lower_bound(first, last, file);
    if (found != last && *found == file) {
        return (short)(found - first);
    }
    return -1;
}
