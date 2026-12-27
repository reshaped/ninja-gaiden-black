// the worker copies each archive to the utility drive through a ring buffer.
// the game's thread then switches reads to the copy, in archive_read_from_copy

#include <cri_adxf.h>
#include <sj.h>
#include <stdio.h>
#include <winbase.h>
#include "file/install.h"
#include "file/partition.h"
#include "file/root.h"
#include "system/disc_error.h"
#include "file/install_copy/text.inc"

#define INSTALL_COPY_RING 0x10000 // ring size and chunk limit in bytes
#define INSTALL_COPY_STACK 0x3000 // bytes
#define INSTALL_COPY_CREATE_WAIT 60 // milliseconds between tries
#define INSTALL_COPY_CREATE_TRIES 10
// polling interval in milliseconds and consecutive polls without a whole chunk
// before INSTALL_COPY_TIMED_OUT
#define INSTALL_COPY_WAIT 50
#define INSTALL_COPY_WAITS 100

unsigned long __stdcall install_copy_thread(void *parameter);

char install_copy_path[0x80]; // on the utility drive

SJ_OBJ *install_copy_stream;

ADX_FS *install_copy_adxf;

void *install_copy_file;

SJCK install_copy_chunk;

unsigned char install_copy_ring[INSTALL_COPY_RING];

int install_copy_archive; // nothing reads it

char install_copy_source[0x80]; // the archive's path on the disc

volatile int install_copy_command = INSTALL_COPY_RUN;

void *install_copy_thread_handle = 0;

int unread_c06094 = 0;

int install_copy_status = INSTALL_COPY_IDLE;

int install_copy_create_gave_up = 0; // nothing reads it

// the archive's bytes plus a sector less one byte, so that dividing by
// ADXF_DEF_SCT_SIZE rounds its sectors up
unsigned int install_copy_padded_size;

int unread_d21664;

// start the copy thread, to copy the file called name under the game's root to
// copy_name on the utility drive. the file is opened here first, so that one
// that won't open stops the game on the disc error
void install_copy_start(const char *name, const char *copy_name, int archive)
{
    root_path_join(install_copy_source, name);
    sprintf(install_copy_path, UTILITY_PATH_FORMAT_TEXT, copy_name);
    install_copy_status = INSTALL_COPYING;
    install_copy_archive = archive;
    int tries = 0;
    install_copy_adxf = ADXF_Open(install_copy_source, 0);
    while (!install_copy_adxf) {
        if (tries > ARCHIVE_OPEN_RETRIES) {
            disc_error_show();
            tries = 0;
        }
        tries++;
        install_copy_adxf = ADXF_Open(install_copy_source, 0);
    }
    ADXF_Close(install_copy_adxf);
    // @bug memory: the handle of a thread that ended by itself is lost here,
    // unclosed. the steps start one copy after another without
    // install_copy_stop, which closes it
    install_copy_thread_handle =
        CreateThread(0, INSTALL_COPY_STACK, install_copy_thread, 0, 0, 0);
}

static __forceinline void install_copy_close(void)
{
    CloseHandle(install_copy_file);
    ADXF_Close(install_copy_adxf);
    install_copy_stream->vtbl->Reset(install_copy_stream);
    install_copy_stream->vtbl->Destroy(install_copy_stream);
}

unsigned long __stdcall install_copy_thread(void *parameter)
{
    unread_d21664 = 0;
    install_copy_status = INSTALL_COPYING;
    install_copy_create_gave_up = 0;
    SJRBF_Init();
    install_copy_stream = SJRBF_Create(install_copy_ring, INSTALL_COPY_RING, 0);
    do {
        install_copy_adxf = ADXF_Open(install_copy_source, 0);
    } while (!install_copy_adxf);
    install_copy_file = CreateFileA(install_copy_path, GENERIC_WRITE, 0, 0,
                                    CREATE_ALWAYS, 0, 0);
    int tries = 1;
    while (install_copy_file == INVALID_HANDLE_VALUE) {
        Sleep(INSTALL_COPY_CREATE_WAIT);
        install_copy_file = CreateFileA(install_copy_path, GENERIC_WRITE, 0, 0,
                                        CREATE_ALWAYS, 0, 0);
        tries++;
        // without a file, the copy goes on and its first WriteFile fails
        if (tries > INSTALL_COPY_CREATE_TRIES) {
            install_copy_create_gave_up = 1;
            break;
        }
    }
    SetFilePointer(install_copy_file, 0, 0, FILE_BEGIN);
    int bytes_left = ADXF_GetFsizeByte(install_copy_adxf);
    install_copy_padded_size = bytes_left + ADXF_DEF_SCT_SIZE - 1;
    ADXF_ReadSj32(install_copy_adxf,
                  install_copy_padded_size / ADXF_DEF_SCT_SIZE,
                  install_copy_stream);
    int waits = 0;
    for (;;) {
        Sleep(INSTALL_COPY_WAIT);
        if (install_copy_command != INSTALL_COPY_PAUSED) {
            waits++;
            // a chunk is a full ring, or the archive's last bytes
            if (install_copy_stream->vtbl->GetNumData(
                    install_copy_stream, SJ_LIN_DATA) == INSTALL_COPY_RING ||
                (bytes_left < INSTALL_COPY_RING &&
                 install_copy_stream->vtbl->GetNumData(
                     install_copy_stream, SJ_LIN_DATA) >= bytes_left)) {
                waits = 0;
                if (install_copy_command == INSTALL_COPY_PAUSE) {
                    install_copy_command = INSTALL_COPY_PAUSED;
                    continue;
                }
                // @hack spelling: repeat cleanup inside the loop for each stop
                // path
                if (install_copy_command == INSTALL_COPY_STOP) {
                    CloseHandle(install_copy_file);
                    ADXF_Close(install_copy_adxf);
                    install_copy_stream->vtbl->Destroy(install_copy_stream);
                    break;
                }
                install_copy_stream->vtbl->GetChunk(
                    install_copy_stream, SJ_LIN_DATA, INSTALL_COPY_RING,
                    &install_copy_chunk);
                unsigned long written;
                if (bytes_left < INSTALL_COPY_RING) {
                    if (!WriteFile(install_copy_file, install_copy_chunk.data,
                                   bytes_left, &written, 0)) {
                        install_copy_status = INSTALL_COPY_WRITE_FAILED;
                        install_copy_close();
                        ExitThread(0);
                    }
                    install_copy_close();
                    install_copy_status = INSTALL_COPIED;
                    ExitThread(0);
                }
                if (!WriteFile(install_copy_file, install_copy_chunk.data,
                               install_copy_chunk.len, &written, 0)) {
                    install_copy_status = INSTALL_COPY_WRITE_FAILED;
                    install_copy_close();
                    ExitThread(0);
                }
                // a pause asked for during the write keeps the chunk until
                // install_copy_command is INSTALL_COPY_RUN or
                // INSTALL_COPY_STOP
                while (install_copy_command != INSTALL_COPY_STOP) {
                    if (install_copy_command == INSTALL_COPY_RUN) {
                        install_copy_stream->vtbl->PutChunk(
                            install_copy_stream, SJ_LIN_FREE,
                            &install_copy_chunk);
                        bytes_left -= INSTALL_COPY_RING;
                        goto next;
                    }
                    install_copy_command = INSTALL_COPY_PAUSED;
                    Sleep(INSTALL_COPY_WAIT);
                }
                CloseHandle(install_copy_file);
                ADXF_Close(install_copy_adxf);
                install_copy_stream->vtbl->Destroy(install_copy_stream);
                break;
            }
        }
        if (waits < INSTALL_COPY_WAITS) {
            continue;
        }
        install_copy_status = INSTALL_COPY_TIMED_OUT;
        install_copy_close();
        ExitThread(0);
    next:;
    }
    install_copy_command = INSTALL_COPY_RUN;
    // @bug memory: the handle is forgotten without being closed
    install_copy_thread_handle = 0;
    unread_c06094 = 0;
    install_copy_status = INSTALL_COPY_IDLE;
    install_copy_create_gave_up = 0;
    ExitThread(0);
}

void archive_install_start(short archive)
{
    char name[32];
    sprintf(name, ARCHIVE_FILE_FORMAT_TEXT, archive_name_hook(archive));
    install_copy_start(name, name, archive);
}

void archive_read_from_copy(short archive)
{
    int partition = archive;
    char path[32];
    sprintf(path, ARCHIVE_COPY_PATH_FORMAT_TEXT, archive_name_hook(partition));
    partition_set_path(partition, path);
    install_copy_status = INSTALL_COPY_IDLE;
}

void archive_read_from_disc(short archive, int wait)
{
    char copy_path[32];
    char path[64];
    sprintf(copy_path, ARCHIVE_COPY_PATH_FORMAT_TEXT,
            archive_name_hook(archive));
    sprintf(path, ARCHIVE_FILE_FORMAT_TEXT, archive_name_hook(archive));
    // @bug logic: using path as both destination and name duplicates the root.
    // partition_set_path only reads the drive letter for disc paths
#ifdef NGB_ARM64
    // strcat must not append path to itself. appending the root gives the same
    root_path_join(path, game_root);
#else
    root_path_join(path, path);
#endif
    partition_set_path(archive, path);
    if (wait) {
        while (partitions_load_status != PARTITIONS_LOAD_IDLE) {
            partitions_load_step();
        }
    }
    DeleteFileA(copy_path);
}
