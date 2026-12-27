// read archive entries through ADX and named files through the Xbox file API

#include <cri_adxf.h>
#include <stdio.h>
#include <winbase.h>
#include "file/directory.h"
#include "file/partition.h"
#include "file/root.h"
#include "system/disc_error.h"
#include "system/task.h"
#include "file/archive/text.inc"

// read sources
#define READ_FROM_DISC 0
#define READ_FROM_COPY 1 // the archive's copy on the utility drive, Z:
#define READ_FROM_TITLE 2 // the title's own drive, T:

int archive_file_read_start(const char *name, void *buffer, int file,
                            int partition);

int archive_read_drives[ARCHIVE_READS]; // READ_FROM_ value per slot

// save the last request so archive_file_busy can retry it
int archive_request_file;

void *archive_request_buffer;

int archive_request_partition;

ADX_FS *archive_reads[ARCHIVE_READS];

int archive_read_size; // nothing reads it

int archive_read_current;

const char *archive_request_name;

// nonzero to read from T: in place of the game's root. nothing sets it
int file_read_named_from_title = 0;

void archive_file_request(const char *name, void *buffer, int partition,
                          int file)
{
    archive_read_current =
        archive_file_read_start(name, buffer, file, partition);
    if (archive_read_current == -1) {
        archive_read_current =
            archive_file_read_start(name, buffer, file, partition);
    }
    // @hack spelling: store partition first rather than following
    // argument order
    archive_request_partition = partition;
    archive_request_name = name;
    archive_request_buffer = buffer;
    archive_request_file = file;
}

int archive_file_size(const char *name, int partition, int file)
{
    char path[128];
    // @hack spelling: advance handle with i instead of taking &archive_reads[i]
    // after the search
    // @bug memory: if no slot is free, the function writes a handle past the
    // end of archive_reads
    ADX_FS **handle = archive_reads;
    for (int i = 0; i < ARCHIVE_READS; i++, handle++) {
        if (!*handle) {
            break;
        }
    }
    const char *fname;
    if (partition >= 0) {
        fname = partitions.partitions[partition]->fname;
        // @hack redundant: build the partition path but never use it
        if (fname[0] == 'D' || fname[0] == 'd') {
            root_path_join(path, name);
        } else if (fname[0] == 'T' || fname[0] == 't') {
            sprintf(path, NAME_AS_PATH_FORMAT_TEXT, name);
        } else if (fname[0] == 'Z' || fname[0] == 'z') {
            sprintf(path, UTILITY_PATH_FORMAT_TEXT, name);
        }
    }
    int tries = 0;
    if (partition >= 0) {
        *handle = ADXF_OpenAfs(partition, file);
        while (!*handle) {
            if (tries > ARCHIVE_OPEN_RETRIES) {
                if (fname[0] == 'T' || fname[0] == 't') {
                    read_failure_hook();
                } else {
                    disc_error_show();
                }
            }
            tries++;
            *handle = ADXF_OpenAfs(partition, file);
        }
    } else {
        // @bug uninitialized: nothing wrote path for a partition below 0
        do {
            *handle = ADXF_Open(path, 0);
        } while (!*handle);
    }
    int size = ADXF_GetFsizeSct(*handle) * ADXF_DEF_SCT_SIZE;
    ADXF_Close(*handle);
    *handle = 0;
    return size;
}

unsigned long file_read_named(const char *name, void *buffer)
{
    char path[128];
    unsigned long size = INVALID_FILE_SIZE;
    if (name) {
        if (!file_read_named_from_title) {
            root_path_join(path, name);
        } else {
            sprintf(path, TITLE_PATH_FORMAT_TEXT, name);
        }
        void *file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
                                 OPEN_EXISTING, 0, 0);
        while (file == INVALID_HANDLE_VALUE) {
            disc_error_show();
            file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
                               OPEN_EXISTING, 0, 0);
        }
        size = GetFileSize(file, 0);
        if (size != INVALID_FILE_SIZE && buffer) {
            unsigned long read;
            ReadFile(file, buffer, size, &read, 0);
        }
        CloseHandle(file);
    }
    return size;
}

// return the read slot. if the utility drive copy fails to open, switch the
// partition to disc and return -1
int archive_file_read_start(const char *name, void *buffer, int file,
                            int partition)
{
    char path[128];
    char archive_path[128];
    const char *partition_name;
    const char *fname;
    // @hack spelling: advance handle with slot instead of taking
    // &archive_reads[slot] after the search
    // @bug memory: if no slot is free, the function writes the handle past the
    // end of archive_reads and the drive past the end of archive_read_drives
    int slot;
    ADX_FS **handle = archive_reads;
    for (slot = 0; slot < ARCHIVE_READS; slot++, handle++) {
        if (!*handle) {
            break;
        }
    }
    root_path_join(path, name);
    if (partition >= 0) {
        partition_name = archive_name_hook(partition);
        unsigned char state = partitions.states[partition];
        if (state == 0 || (state & PARTITION_ASKED) ||
            (state & PARTITION_LOADING)) {
            if (state == 0) {
                root_path_join(archive_path, partition_name);
                // here and below, sprintf adds the extension in place
                sprintf(archive_path, ARCHIVE_FILE_FORMAT_TEXT, archive_path);
                partition_set_path(partition, archive_path);
            }
            while (partitions_load_status != PARTITIONS_LOAD_IDLE) {
                task_leave(1);
            }
        }
        fname = partitions.partitions[partition]->fname;
        // @hack redundant: a path made for T: and Z:, which nothing reads
        if (fname[0] == 'T' || fname[0] == 't') {
            sprintf(archive_path, TITLE_PATH_FORMAT_TEXT, partition_name);
        } else if (fname[0] == 'Z' || fname[0] == 'z') {
            sprintf(archive_path, UTILITY_PATH_FORMAT_TEXT, partition_name);
        }
    }
    int tries = 0;
    if (partition >= 0) {
        while (!(*handle = ADXF_OpenAfs(partition, file))) {
            if (tries > ARCHIVE_OPEN_RETRIES) {
                if (fname[0] == 'Z' || fname[0] == 'z') {
                    root_path_join(archive_path, partition_name);
                    sprintf(archive_path, ARCHIVE_FILE_FORMAT_TEXT,
                            archive_path);
                    partition_set_path(partition, archive_path);
                    return -1;
                }
                if (fname[0] == 'T' || fname[0] == 't') {
                    read_failure_hook();
                } else {
                    disc_error_show();
                }
            }
            tries++;
        }
    } else {
        do {
            *handle = ADXF_Open(path, 0);
        } while (!*handle);
    }
    int sectors = ADXF_GetFsizeSct(*handle);
    archive_read_size = sectors * ADXF_DEF_SCT_SIZE;
    ADXF_ReadNw(*handle, sectors, buffer);
    archive_read_drives[slot] = READ_FROM_DISC;
    if (partition >= 0) {
        if (fname[0] == 'Z' || fname[0] == 'z') {
            archive_read_drives[slot] = READ_FROM_COPY;
        } else if (fname[0] == 'T' || fname[0] == 't') {
            archive_read_drives[slot] = READ_FROM_TITLE;
        }
    }
    return slot;
}

bool archive_file_busy(int slot)
{
    char path[128];
#ifdef NGB_ARM64
    // track_retry_step can ask while a copy that did not open leaves -1
    if (slot < 0) {
        return false;
    }
#endif
    if (slot >= ARCHIVE_READS) {
        return false;
    }
    ADX_FS **handle = &archive_reads[slot];
    if (!*handle) {
        return false;
    }
    int status = ADXF_GetStat(*handle);
    if (status == ADXF_STAT_READEND) {
        ADXF_Close(*handle);
        *handle = 0;
        return false;
    }
    if (status == ADXF_STAT_ERROR) {
        switch (archive_read_drives[slot]) {
        case READ_FROM_DISC:
            disc_error_show();
            break;
        case READ_FROM_COPY:
            ADXF_Stop(*handle);
            ADXF_Close(*handle);
            *handle = 0;
            if (archive_request_partition >= 0) {
                root_path_join(path,
                               archive_name_hook(archive_request_partition));
                sprintf(path, ARCHIVE_FILE_FORMAT_TEXT, path);
                partition_set_path(archive_request_partition, path);
                // retry in the lowest free slot. the caller can only follow the
                // retry if it reuses the slot just freed
                archive_file_read_start(
                    archive_request_name, archive_request_buffer,
                    archive_request_file, archive_request_partition);
            }
            break;
        case READ_FROM_TITLE:
            read_failure_hook();
            break;
        }
    }
    return true;
}

int archive_copy_exists(int archive)
{
    char path[128];
    WIN32_FIND_DATAA found;
    int exists = 0;
    sprintf(path, ARCHIVE_COPY_PATH_FORMAT_TEXT, archive_name(archive));
    void *search = FindFirstFileA(path, &found);
    if (search != INVALID_HANDLE_VALUE) {
        exists = 1;
    }
    // @bug logic: a failed search passes INVALID_HANDLE_VALUE to CloseHandle
    // and ignores the result
    CloseHandle(search);
    return exists;
}
