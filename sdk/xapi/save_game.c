// each saved game has a directory named from a hash of the save name. its
// metadata file gives the name itself

#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "xapi/disk.h"
#include "xapi/init.h"
#include "xapi/meta_names.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/types.h"
#include "xapi/save_game/text.inc"

// the characters of save_meta_name, its backslash included
#define SAVE_META_NAME_LENGTH 13

// XFindClose reads the first word to identify the search record type
#define CONTENT_FIND_SIGNATURE 'CONT'
#define SAVE_GAME_FIND_SIGNATURE 'SBVE'
#define NICKNAME_FIND_SIGNATURE 'NICK'
#define OTHER_FIND_SIGNATURE 0xbe4bea00

// a search of saves, which XFindFirstSaveGame's handle points at
typedef struct XapiSaveGameFind {
    unsigned long signature; // SAVE_GAME_FIND_SIGNATURE
    void *handle; // FindFirstFileA's
    int root_length;
    char root[MAX_PATH];
} XapiSaveGameFind;

const XapiMetaNames save_game_meta_names = {
#include "xapi/save_game/save_game_meta_names.inc"
};

int HexDigitToChar(int digit)
{
    if (digit <= 9) {
        return digit + '0';
    }
    return digit + 'A' - 10;
}

// hex digits in a save directory name
#define SAVE_GAME_NAME_DIGITS 12

// the hash is the save's name read as a number in base 0x10000, modulo the
// largest prime below 2 to the 48th
#define HASH_BASE 0x10000
#define HASH_MODULUS 0xffffffffffc5

// write the hex hash of name into text as the directory name
// @bug memory: the function never reads size. a root longer than 234 characters
// overflows the XCreateSaveGame path, and one longer than 294 overflows the
// XDeleteSaveGame path
void XapiSaveGameHashEncode(const WCHAR *name, char *text, int size)
{
    unsigned __int64 hash = 0;
    const WCHAR *p;
    int i;

    for (p = name; *p; p++) {
        hash = (hash * HASH_BASE + *p) % HASH_MODULUS;
    }
    for (i = SAVE_GAME_NAME_DIGITS - 1; i >= 0; i--) {
        text[i] =
            HexDigitToChar(hash >> ((SAVE_GAME_NAME_DIGITS - 1 - i) * 4) & 0xf);
    }
    text[SAVE_GAME_NAME_DIGITS] = 0;
}

// read past the byte-order mark that opens a metadata file, from the file's
// start when rewind is set. it returns FALSE for a file with no room for one
BOOL XapiValidateAndSkipUnicodeSignature(void *file, BOOL rewind)
{
    unsigned long read;
    WCHAR signature;

    if (rewind) {
        SetFilePointer(file, 0, 0, FILE_BEGIN);
    }
    // @bug logic: || where && was meant. a file without the mark passes, with
    // its first character skipped. a failed read passes too, when the stack
    // happens to hold the mark in signature's place
    return (ReadFile(file, &signature, sizeof(signature), &read, 0) &&
            read == sizeof(signature)) ||
           signature == UNICODE_SIGNATURE;
}

// the most characters read at a time
#define META_READ_CHARS 140

// the bytes of a line end, two characters
#define LINE_END_BYTES (2 * sizeof(WCHAR))

// search from the current file position for key=value. on success, return TRUE
// and leave the file at the next line. value_length includes room for the
// terminator, so longer values are truncated
BOOL XapiFindValueInMetaFile(void *file, const WCHAR *key, WCHAR *value,
                             int value_length)
{
    WCHAR buffer[META_READ_CHARS + 1];
    BOOL skip_line = FALSE; // drop the text up to the next line end
    BOOL found = FALSE;
    WCHAR *end = buffer; // where the next read puts its text
    unsigned long room = META_READ_CHARS; // characters
    BOOL text_left = FALSE; // go on without a read
    int key_length;
    unsigned long read;
    unsigned long bytes;
    unsigned long offset;
    unsigned long kept;
    WCHAR *at;
    WCHAR *line_end;
    int line_length;
    int length;

    key_length = wcslen(key);
    buffer[META_READ_CHARS] = 0;
    for (;;) {
        // @bug uninitialized: reads leave the buffer unterminated until its
        // last slot. a search can find a key or line ending in leftover bytes
        if (!text_left) {
            if (!ReadFile(file, end, room * sizeof(WCHAR), &read, 0) || !read) {
                break;
            }
        }
        bytes = read + (end - buffer) * sizeof(WCHAR);
        text_left = FALSE;
        // move any text after the line break to the start of the buffer.
        // offsets and read counts are in bytes
        if (skip_line) {
            at = wcsstr(buffer, save_game_meta_names.line_end);
            end = buffer;
            room = META_READ_CHARS;
            if (!at) {
                continue;
            }
            offset = (char *)at - (char *)buffer + LINE_END_BYTES;
            if (offset < bytes) {
                kept = bytes - offset;
                memmove(end, (char *)buffer + offset, kept);
                end = (WCHAR *)((char *)buffer + kept);
                room = META_READ_CHARS - kept / sizeof(WCHAR);
            }
            skip_line = FALSE;
            continue;
        }
        at = wcsstr(buffer, key);
        if (at && at[key_length] == '=') {
            at += key_length + 1;
            line_end = wcsstr(at, save_game_meta_names.line_end);
            if (!line_end) {
                // @bug logic: a line split across two reads is discarded
                skip_line = TRUE;
                end = buffer;
                room = META_READ_CHARS;
                continue;
            }
            line_length = line_end - at;
            length = value_length - 1;
            if (length >= line_length) {
                length = line_length;
            }
            wcsncpy(value, at, length);
            value[length] = 0;
            offset = (char *)line_end - (char *)buffer + LINE_END_BYTES;
            if (offset < bytes) {
                SetFilePointer(file, offset - bytes, 0, FILE_CURRENT);
            }
            found = TRUE;
            break;
        }
        skip_line = TRUE;
        text_left = TRUE;
    }
    return found;
}

// fill in the save that data->wfd found in root: its directory's path and its
// name. root_length is strlen(root). it returns FALSE for an entry that is no
// save, which is one without a metadata file that gives a name
BOOL XapiFillInSaveGameData(XGAME_FIND_DATA *data, const char *root,
                            int root_length)
{
    BOOL result = FALSE;
    char *name;
    int length;
    void *file;

    // @hack spelling: 0 sits on the left of the comparison. ! expresses
    // the same test
    if (0 == (data->wfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return FALSE;
    }
    name = data->wfd.cFileName;
    length = strlen(name);
    strcpy(data->szSaveGameDirectory, root);
    strcpy(data->szSaveGameDirectory + root_length, name);
    if (length + root_length < sizeof(data->szSaveGameDirectory) - 1) {
        data->szSaveGameDirectory[length + root_length] = '\\';
        data->szSaveGameDirectory[length + root_length + 1] = 0;
    }
    if (length + root_length < MAX_PATH - SAVE_META_NAME_LENGTH) {
        strcpy(data->szSaveGameDirectory + length + root_length,
               save_game_meta_names.save_meta_name);
        file = CreateFileA(data->szSaveGameDirectory, GENERIC_READ,
                           FILE_SHARE_READ, 0, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, 0);
        if (file != INVALID_HANDLE_VALUE) {
            result = XapiValidateAndSkipUnicodeSignature(file, TRUE);
            if (result) {
                result =
                    XapiFindValueInMetaFile(file, save_game_meta_names.name_key,
                                            data->szSaveGameName, MAX_GAMENAME);
            }
            CloseHandle(file);
        }
        data->szSaveGameDirectory[length + root_length + 1] = 0;
    }
    return result;
}

// check that the metadata file at path gives name. it returns ERROR_NO_MATCH
// for another name or none, or the open's error
unsigned long XapiVerifyGameName(const char *path, const WCHAR *name)
{
    unsigned long error;
    WCHAR text[MAX_GAMENAME];
    // @bug logic: OPEN_ALWAYS where OPEN_EXISTING was meant. a directory
    // without a metadata file is given an empty one
    void *file = CreateFileA(path, GENERIC_READ | SYNCHRONIZE, 0, 0,
                             OPEN_ALWAYS, FILE_ATTRIBUTE_SYSTEM, 0);

    if (file != INVALID_HANDLE_VALUE) {
        if (!XapiValidateAndSkipUnicodeSignature(file, TRUE) ||
            !XapiFindValueInMetaFile(file, save_game_meta_names.name_key, text,
                                     MAX_GAMENAME) ||
            wcscmp(text, name)) {
            error = ERROR_NO_MATCH;
        } else {
            error = ERROR_SUCCESS;
        }
        CloseHandle(file);
    } else {
        error = GetLastError();
    }
    return error;
}

// set the last write time of the directory at path to now
void XapiTouchDirectoryTimestamp(const char *path)
{
    FILE_BASIC_INFORMATION information;
    IO_STATUS_BLOCK io_status;
    void *file = CreateFileA(path, GENERIC_READ | GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, 0,
                             OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);

    if (file != INVALID_HANDLE_VALUE) {
        memset(&information, 0, sizeof(information));
        KeQuerySystemTime(&information.LastWriteTime);
        NtSetInformationFile(file, &io_status, &information,
                             sizeof(information), FileBasicInformation);
        CloseHandle(file);
    }
}

// the size of a buffer for a metadata file's text, in characters
#define SAVE_META_TEXT_CHARS (MAX_GAMENAME + 24)

unsigned long __stdcall XCreateSaveGame(const char *root, const WCHAR *name,
                                        unsigned long disposition,
                                        unsigned long flags, char *path_out,
                                        unsigned int size)
{
    char path[MAX_PATH];
    WCHAR text[SAVE_META_TEXT_CHARS];
    STRING meta_name;
    OBJECT_ATTRIBUTES attributes;
    IO_STATUS_BLOCK io_status;
    LARGE_INTEGER allocation;
    void *file;
    unsigned long length;
    unsigned long verify_error;
    unsigned long error;
    NTSTATUS status;
    int path_length;
    BOOL created = FALSE;

    strcpy(path, root);
    path_length = strlen(path);
    XapiSaveGameHashEncode(name, path + path_length,
                           MAX_PATH - SAVE_META_NAME_LENGTH - path_length);
    path_length = strlen(path);
    if (disposition == OPEN_EXISTING) {
        strcpy(path + path_length, save_game_meta_names.save_meta_name);
        error = XapiVerifyGameName(path, name);
        path[path_length] = 0;
        if (error) {
            return error;
        }
    } else if (CreateDirectoryA(path, 0)) {
        // @hack spelling: a flag delays the metadata file write until after the
        // branches. writing the file here removes the need for the flag
        created = TRUE;
    } else {
        error = GetLastError();
        // @hack spelling: initialize verify_error to failure so CREATE_NEW and
        // the other errors share one return. each case could return separately
        verify_error = ERROR_NO_MATCH;
        if (error == ERROR_ALREADY_EXISTS) {
            strcpy(path + path_length, save_game_meta_names.save_meta_name);
            verify_error = XapiVerifyGameName(path, name);
            path[path_length] = 0;
            if (!verify_error) {
                XapiTouchDirectoryTimestamp(path);
            } else {
                return ERROR_CANNOT_MAKE;
            }
        }
        if (disposition == CREATE_NEW || verify_error) {
            return error;
        }
    }
    if (created) {
        strcpy(path + path_length, save_game_meta_names.save_meta_name);
        RtlInitAnsiString(&meta_name, path);
        attributes.RootDirectory = ObDosDevicesDirectory();
        attributes.Attributes = OBJ_CASE_INSENSITIVE;
        attributes.ObjectName = &meta_name;
        allocation.QuadPart = 1;
        status = NtCreateFile(
            &file, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attributes,
            &io_status, &allocation, FILE_ATTRIBUTE_SYSTEM, 0, FILE_OPEN_IF,
            FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH);
        path[path_length] = 0;
        if (!NT_SUCCESS(status)) {
            error = RtlNtStatusToDosError(status);
            goto failed;
        }
        // @bug memory: nothing bounds name. one of 144 characters, or 134 with
        // XSAVEGAME_NOCOPY, leaves text without its null, and wcslen and the
        // write run on past it
        _snwprintf(text, sizeof(text) / sizeof(text[0]),
                   (flags & XSAVEGAME_NOCOPY) ? NO_COPY_SAVE_META_FORMAT_TEXT
                                              : META_LINE_FORMAT_TEXT,
                   UNICODE_SIGNATURE, save_game_meta_names.name_key, '=', name,
                   save_game_meta_names.line_end,
                   save_game_meta_names.no_copy_line);
        length = wcslen(text) * sizeof(WCHAR);
        // @bug logic: every pass writes from text's start. after a short write
        // the file gets that start again, where the rest of text should be
        while (length) {
            unsigned long written;

            if (!WriteFile(file, text, length, &written, 0)) {
                error = GetLastError();
                CloseHandle(file);
                goto failed;
            }
            length -= written;
        }
        CloseHandle(file);
    }
    if (path_out) {
        lstrcpynA(path_out, path, size);
        // @bug arithmetic: a size of 0 wraps, and this writes past path_out
        if (path_length < size - 1) {
            path_out[path_length] = '\\';
            path_out[path_length + 1] = 0;
        }
    }
    return ERROR_SUCCESS;

failed:
    // @bug logic: after a failed write the directory holds the metadata file,
    // so it can't be removed
    RemoveDirectoryA(path);
    return error;
}

// the characters of a buffer for a path and the object namespace's prefix
#define DELETE_PATH_CHARS (MAX_PATH + 64)

unsigned long __stdcall XDeleteSaveGame(const char *root, const WCHAR *name)
{
    char path[DELETE_PATH_CHARS];
    char *drive_path;
    unsigned long error;
    int length;

    // deletion uses the full path. the check starts at the drive letter
    strcpy(path, DOS_DEVICES_TEXT);
    drive_path = strcpy(path + strlen(path), root);
    length = strlen(path);
    XapiSaveGameHashEncode(name, path + length,
                           sizeof(path) - SAVE_META_NAME_LENGTH - length);
    length = strlen(path);
    strcpy(path + length, save_game_meta_names.save_meta_name);
    error = XapiVerifyGameName(drive_path, name);
    // @hack redundant: a null the backslash below replaces before any read
    path[length] = 0;
    if (!error) {
        path[length] = '\\';
        path[length + 1] = 0;
        error = RtlNtStatusToDosError(XapiNukeDirectory(path, 0));
    }
    return error;
}

void *__stdcall XFindFirstSaveGame(const char *root, XGAME_FIND_DATA *data)
{
    char path[MAX_PATH];
    int length;
    void *handle;
    BOOL more;
    XapiSaveGameFind *find;

    strcpy(path, root);
    length = strlen(path);
    strcpy(path + length, save_game_meta_names.save_game_wildcard);
    handle = FindFirstFileA(path, &data->wfd);
    if (handle != INVALID_HANDLE_VALUE) {
        if (!XapiFillInSaveGameData(data, root, length)) {
            while ((more = FindNextFileA(handle, &data->wfd)) != FALSE) {
                if (XapiFillInSaveGameData(data, root, length)) {
                    break;
                }
            }
            if (!more) {
                CloseHandle(handle);
                handle = INVALID_HANDLE_VALUE;
                SetLastError(ERROR_NO_MORE_FILES);
            }
        }
        if (handle != INVALID_HANDLE_VALUE) {
            find = XMemAllocDefault(sizeof(XapiSaveGameFind),
                                    XAPI_ALLOC_ATTRIBUTES);
            if (find) {
                find->signature = SAVE_GAME_FIND_SIGNATURE;
                find->handle = handle;
                find->root_length = length;
                lstrcpynA(find->root, root, sizeof(find->root));
                handle = find;
            } else {
                CloseHandle(handle);
                handle = INVALID_HANDLE_VALUE;
                SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            }
        }
    }
    return handle;
}

BOOL __stdcall XFindNextSaveGame(void *handle, XGAME_FIND_DATA *data)
{
    XapiSaveGameFind *find = handle;
    BOOL more;

    while ((more = FindNextFileA(find->handle, &data->wfd)) != FALSE) {
        if (XapiFillInSaveGameData(data, find->root, find->root_length)) {
            break;
        }
    }
    return more;
}

// word index of the search handle in an OTHER_FIND_SIGNATURE record
#define OTHER_FIND_HANDLE_WORD 3

BOOL __stdcall XFindClose(void *handle)
{
    BOOL result = FALSE;
    void *search;

    switch (*(unsigned long *)handle) {
    // a search of content keeps its handle in the same place
    case CONTENT_FIND_SIGNATURE:
    case SAVE_GAME_FIND_SIGNATURE:
        search = ((XapiSaveGameFind *)handle)->handle;
        XMemFreeDefault(handle, XAPI_ALLOC_ATTRIBUTES);
        result = CloseHandle(search);
        break;
    case NICKNAME_FIND_SIGNATURE:
        XMemFreeDefault(handle, XAPI_ALLOC_ATTRIBUTES);
        result = TRUE;
        break;
    case OTHER_FIND_SIGNATURE:
        search = ((void **)handle)[OTHER_FIND_HANDLE_WORD];
        XMemFreeDefault(handle, XAPI_ALLOC_ATTRIBUTES);
        result = CloseHandle(search);
        break;
    }
    return result;
}
