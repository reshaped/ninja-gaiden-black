// directory traversal runs each file system call at the highest priority

#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <winnt.h>
#include "adx/dirwalk.h"
#include "adx/dirwalk/text.inc"

// when the last directory's search began. nothing reads it
LARGE_INTEGER dirwalk_start_time = {0};

DirWalkFunc dirwalk_func = 0;

void *dirwalk_object = 0;

// the thread's own priority, during a call into the file system
// @hack type: volatile int, not plain int
volatile int dirwalk_saved_priority = 0;

int dirwalk_set_func(DirWalkFunc func, void *obj)
{
    dirwalk_func = func;
    dirwalk_object = obj;
    return 0;
}

int dirwalk_directory(const char *path, int depth, int *count)
{
    char pattern[MAX_PATH];
    char full_name[MAX_PATH];
    WIN32_FIND_DATAA data;
    DirWalkFile file;
    HANDLE find;
    BOOL found;
    int result;
    sprintf(pattern, PATTERN_FORMAT_TEXT, path);
    QueryPerformanceCounter(&dirwalk_start_time);
    dirwalk_saved_priority = GetThreadPriority(GetCurrentThread());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    find = FindFirstFileA(pattern, &data);
    SetThreadPriority(GetCurrentThread(), dirwalk_saved_priority);
    if (find == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth != 0 && data.cFileName[0] != '.') {
                sprintf(full_name, FULL_NAME_FORMAT_TEXT, path, data.cFileName);
                result = dirwalk_directory(full_name, depth - 1, count);
                // @bug memory: this return and the one below leave find open
                if (result < 0) {
                    return result;
                }
            }
        } else {
            sprintf(full_name, FULL_NAME_FORMAT_TEXT, path, data.cFileName);
            file.path = full_name;
            file.size_low = data.nFileSizeLow;
            file.size_high = data.nFileSizeHigh;
            if (count != 0) {
                (*count)++;
            }
            if (dirwalk_func != 0) {
                result = dirwalk_func(&file, dirwalk_object);
                if (result < 0) {
                    return result;
                }
            }
        }
        dirwalk_saved_priority = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
        found = FindNextFileA(find, &data);
        SetThreadPriority(GetCurrentThread(), dirwalk_saved_priority);
    } while (found);
    dirwalk_saved_priority = GetThreadPriority(GetCurrentThread());
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    CloseHandle(find);
    SetThreadPriority(GetCurrentThread(), dirwalk_saved_priority);
    return 0;
}

int dirwalk_path(const char *path, int depth, int *count)
{
    char directory[MAX_PATH];
    char *last;
    if (count != 0) {
        *count = 0;
    }
    if (path == 0) {
        return -1;
    }
    strcpy(directory, path);
    last = &directory[strlen(directory) - 1];
    if (*last == '\\') {
        *last = '\0';
    }
    return dirwalk_directory(directory, depth, count);
}
