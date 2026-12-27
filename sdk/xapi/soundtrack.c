// user soundtracks on the Xbox hard disk

#include <stdio.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include <xbox.h>
#include "xapi/error.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xapi/soundtrack/text.inc"

void *__stdcall XOpenSoundtrackSong(unsigned long song, BOOL async)
{
    char path[MAX_PATH];
    STRING name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    void *handle;
    NTSTATUS status;

    // the upper 16 bits of the song ID select the soundtrack directory
    sprintf(path, SONG_PATH_FORMAT_TEXT, SOUNDTRACK_DIRECTORY_TEXT, song >> 16,
            song);
    RtlInitAnsiString(&name, path);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, 0);
    status = NtCreateFile(
        &handle, GENERIC_READ | SYNCHRONIZE | FILE_READ_ATTRIBUTES, &attributes,
        &io_status, 0, 0, FILE_SHARE_READ, FILE_OPEN,
        FILE_NON_DIRECTORY_FILE | (async ? FILE_NO_INTERMEDIATE_BUFFERING
                                         : FILE_SYNCHRONOUS_IO_NONALERT));
    if (!NT_SUCCESS(status)) {
        XapiSetLastNTError(status);
    }
    return NT_SUCCESS(status) ? handle : INVALID_HANDLE_VALUE;
}
