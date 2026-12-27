// the devkit captures displayed frames at intervals for the debug monitor. it
// can halve frame dimensions or save frames to disk for later playback

#include <d3d8.h>
#include <d3d8types.h>
#include <stdio.h>
#include <winbase.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/movie_capture.h"
#include "d3d8/own_draw.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"
#include "d3d8/state.h"
#include "xboxkrnl/io.h"
#include "xboxkrnl/types.h"
#include "d3d8/movie_capture/text.inc"

// the high byte of movie_command identifies the debug monitor request
#define MOVIE_REQUEST 0xff000000
// monitor requests and replies. replies may occupy the whole word
#define MOVIE_START 0x21000000
#define MOVIE_STARTED 0x22000000
#define MOVIE_STOP 0x23000000
#define MOVIE_STOPPED 0x24000000
// separate error codes for frame buffer allocation and file creation or
// reopening
#define MOVIE_FAILED_MEMORY 0x25000003
#define MOVIE_FAILED_FILE 0x25000004
// a frame waits in the capture's memory for the monitor to take it
#define MOVIE_FRAME_READY 0x26000000
// capture the next frame once the monitor has cleared movie_command
#define MOVIE_CAPTURE_NEXT 0x28000000
// close the file of frames and open it again to play them back
#define MOVIE_PLAY 0x29000000
#define MOVIE_PLAY_STARTED 0x2a000000
// write the library's version into the request's answer
#define MOVIE_VERSION 0x41000000
#define MOVIE_VERSION_GIVEN 0x43000000
// unsupported request version
#define MOVIE_VERSION_REFUSED 0x44000004

// the device's movie_state: a capture runs, or its file plays back
#define MOVIE_CAPTURING 0x10
#define MOVIE_PLAYING_BACK 0x20

// movie_flags' bits, as a start sets them
#define MOVIE_HALVINGS 0x3 // the times the shown buffer's sides are halved
#define MOVIE_DEEP 0x4 // pixels of 32 bits, not 16
// presentation interval override. zero keeps the game's interval
#define MOVIE_INTERVAL 0x70
#define MOVIE_INTERVAL_SHIFT 4
// the frames written to the file, not handed to the monitor
#define MOVIE_TO_FILE 0x80

// movie_saved_interval sentinel when no presentation interval is saved
#define INTERVAL_NONE_KEPT 0xffffffff

// the file is read and written past the cache, in whole sectors
#define SECTOR_SIZE 0x200
#define SECTORS_ROUND_UP(bytes)                                                \
    (((bytes) + SECTOR_SIZE - 1) & ~(SECTOR_SIZE - 1))
// timeout in milliseconds for each file read or write
#define MOVIE_IO_TIMEOUT 1000

// capture writes a BITMAPINFOHEADER before the pixels. each frame overwrites
// part of it with time, frequency and count. unk_10 retains biCompression and
// biSizeImage. unk_1c retains the final three fields
struct MovieFrameHeader {
    // the performance counter once the frame's copy is done
    LARGE_INTEGER time;
    LARGE_INTEGER frequency; // the counter's ticks a second
    LARGE_INTEGER unk_10;
    // during capture, frames delivered or written before this frame. during
    // playback, frames left after this frame or zero on read failure
    unsigned int count;
    char unk_1c[0x24];
};

// a bitmap's header, but biClrImportant is the pitch of its rows in bytes.
// biBitCount is 24 for pixels of 32 bits, and biSizeImage counts the
// MovieFrameHeader too
struct BITMAPINFOHEADER {
    unsigned int biSize;
    unsigned int biWidth;
    unsigned int biHeight;
    unsigned short biPlanes;
    unsigned short biBitCount;
    unsigned int biCompression;
    unsigned int biSizeImage;
    unsigned int biXPelsPerMeter;
    unsigned int biYPelsPerMeter;
    unsigned int biClrUsed;
    unsigned int biClrImportant;
};
#define BI_RGB 0

// the words of a request to start a capture, at the device's movie_frame
struct MovieStart {
    unsigned int flags; // what movie_flags is set to
    unsigned int milliseconds; // the least time between two frames
    unsigned int unk_8; // for unread_3d95a4
    unsigned int unk_c; // for unread_3d95c8
};

// a request for the library's version, at the device's movie_frame
struct MovieVersionRequest {
    unsigned int version; // the version of the request itself
    char *answer; // where the version's text is written
};

// the bytes of a captured frame, from its header through its last row
unsigned int movie_frame_size;

// version field from the latest MovieVersionRequest
unsigned int movie_request_version;

IO_STATUS_BLOCK movie_io_status;

// MovieStart.unk_8 of the last start. playing back clears its bit 0, and
// nothing else reads it
unsigned int unread_3d95a4;

// D3DRS_PRESENTATIONINTERVAL as the game set it, kept while
// movie_interval_override has the capture's interval in its place. it is
// INTERVAL_NONE_KEPT otherwise
unsigned int movie_saved_interval;

// performance counter at the last capture interval, initially zero
LARGE_INTEGER movie_last_time;

// the frames handed to the monitor or written to the file so far, and in
// playback the frames left
int movie_frame_count;

// the least time between two frames, in the performance counter's ticks
LARGE_INTEGER movie_interval;

// MovieStart.unk_c of the last start
unsigned int unread_3d95c8;

// where in the file the next frame is written or read
LARGE_INTEGER movie_file_offset;

// the file of frames, null or INVALID_HANDLE_VALUE for none
void *movie_file;

unsigned int movie_flags;

// the file's path, and the name the kernel opens it by, lie in the
// program's default sections, not in Direct3D's
#pragma code_seg()
#pragma data_seg()
#pragma const_seg()
#pragma bss_seg()

char movie_file_path[] = MOVIE_FILE_PATH_TEXT;

STRING movie_file_name = {sizeof(movie_file_path) - 1, sizeof(movie_file_path),
                          movie_file_path};
#pragma code_seg("D3D")
#pragma data_seg("D3D_RW")
#pragma const_seg("D3D_RD")
#pragma bss_seg("D3D_ZI")

// one-millisecond waits for the debug monitor
#define MOVIE_HANDOVER_TRIES 10000

// after MOVIE_HANDOVER_TRIES + 1 waits of one millisecond, stop capture and
// decrement movie_frame_count to cancel the increment after the wait
// @hack link: with inline in place of __forceinline, movie_frame_capture calls
// this function out of line
static __forceinline void movie_frame_hand_over(D3DDevice *device)
{
    device->movie_command = MOVIE_FRAME_READY;
    unsigned int tries = 0;
    do {
        Sleep(1);
        if (tries++ >= MOVIE_HANDOVER_TRIES) {
            device->movie_command = 0;
            // @bug logic: playback already cleared MOVIE_CAPTURING, so a
            // timeout leaves playback running and each unclaimed frame incurs
            // the full wait. playback already decremented movie_frame_count, so
            // each timeout reduces the remaining count by an extra frame
            device->movie_state &= ~MOVIE_CAPTURING;
            movie_frame_count--;
        }
    } while (device->movie_command == MOVIE_FRAME_READY);
}

// the shown buffer, with a reference the caller drops
// @hack link: __forceinline removes the calls that inline leaves in
// movie_frame_capture and movie_capture_service
static __forceinline D3DSurface *shown_buffer_get()
{
    D3DSurface *shown = D3D__pDevice->buffers[1];
    D3DResource_AddRef(shown);
    return shown;
}

// play the file's next frame back, or capture the frame shown once the interval
// has passed. a frame for the monitor is not handed over while a request waits
// in movie_command
void movie_frame_capture()
{
    D3DDevice *device = D3D__pDevice;
    float scales[MOVIE_HALVINGS + 1] = {1.0F, 2.0F, 4.0F, 8.0F};
    if (device->movie_state & MOVIE_PLAYING_BACK) {
        unsigned int length = SECTORS_ROUND_UP(movie_frame_size);
        long status =
            NtReadFile(movie_file, 0, 0, 0, &movie_io_status,
                       device->movie_frame, length, &movie_file_offset);
        // @hack spelling: count holds the field's address, instead of each
        // store naming device->movie_frame->count
        unsigned int *count = &device->movie_frame->count;
        if (status < 0) {
            *count = 0;
        } else {
            if (WaitForSingleObject(movie_file, MOVIE_IO_TIMEOUT) ==
                WAIT_TIMEOUT) {
                d3d_debug_print(READ_TIMEOUT_TEXT);
                return;
            }
            movie_file_offset.QuadPart += length;
            *count = --movie_frame_count;
        }
        if (!device->movie_command) {
            movie_frame_hand_over(device);
        }
        return;
    }
    if (!(device->movie_state & MOVIE_CAPTURING)) {
        return;
    }
    if (movie_last_time.QuadPart) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        if (now.QuadPart - movie_last_time.QuadPart < movie_interval.QuadPart) {
            return;
        }
        movie_last_time = now;
    } else {
        QueryPerformanceCounter(&movie_last_time);
    }
    if ((movie_flags & MOVIE_TO_FILE) &&
        WaitForSingleObject(movie_file, MOVIE_IO_TIMEOUT) == WAIT_TIMEOUT) {
        d3d_debug_print(WRITE_TIMEOUT_TEXT);
        return;
    }
    D3DSurface *shown = shown_buffer_get();
    unsigned int halvings = movie_flags & MOVIE_HALVINGS;
    unsigned int deep = movie_flags & MOVIE_DEEP;
    D3DSurface target;
    surface_header_set(
        surface_width(shown) >> halvings, surface_height(shown) >> halvings,
        deep ? D3DFMT_LIN_X8R8G8B8 : D3DFMT_LIN_X1R5G5B5, &target,
        ((unsigned int)device->movie_frame + sizeof(MovieFrameHeader)) &
            PHYSICAL_MASK,
        0);
    texture_draw(&target, (D3DTexture *)shown, scales[halvings]);
    D3DResource_Release(shown);
    device_wait_all();
    // @hack spelling: stamp skips time, frequency and unk_10 in LARGE_INTEGER
    // steps. the count goes into the low half of the fourth slot instead of
    // using the named header field
    LARGE_INTEGER *stamp = &device->movie_frame->time;
    QueryPerformanceCounter(stamp++);
    QueryPerformanceFrequency(stamp++);
    stamp++;
    stamp->u.LowPart = movie_frame_count;
    if (movie_flags & MOVIE_TO_FILE) {
        unsigned int length = SECTORS_ROUND_UP(movie_frame_size);
        if (NtWriteFile(movie_file, 0, 0, 0, &movie_io_status,
                        device->movie_frame, length, &movie_file_offset) >= 0) {
            movie_frame_count++;
            movie_file_offset.QuadPart += length;
        }
        return;
    }
    if (!device->movie_command) {
        movie_frame_hand_over(device);
        movie_frame_count++;
    }
}

void movie_interval_override()
{
    if ((D3D__pDevice->movie_state & MOVIE_CAPTURING) &&
        (movie_flags & MOVIE_INTERVAL) &&
        movie_saved_interval == INTERVAL_NONE_KEPT) {
        movie_saved_interval = D3D__RenderState[D3DRS_PRESENTATIONINTERVAL];
        switch ((movie_flags >> MOVIE_INTERVAL_SHIFT) &
                (MOVIE_INTERVAL >> MOVIE_INTERVAL_SHIFT)) {
        case 1:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_ONE;
            break;
        case 2:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_TWO;
            break;
        case 3:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_THREE;
            break;
        case 4:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_IMMEDIATE;
            break;
        case 5:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE;
            break;
        case 6:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_TWO;
            break;
        case 7:
            D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] =
                D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_THREE;
            break;
        }
    }
}

// the largest file of frames a capture makes, in bytes
#define MOVIE_FILE_MAX 0x40000000

// only this MovieVersionRequest version is supported
#define MOVIE_VERSION_ANSWERED 1

void movie_capture_service()
{
    D3DDevice *device = D3D__pDevice;
    if (movie_saved_interval != INTERVAL_NONE_KEPT &&
        (device->movie_state & MOVIE_CAPTURING)) {
        D3D__RenderState[D3DRS_PRESENTATIONINTERVAL] = movie_saved_interval;
        movie_saved_interval = INTERVAL_NONE_KEPT;
    }
    unsigned int command = device->movie_command;
    // @hack spelling: attributes belongs to MOVIE_PLAY but sits before the
    // switch rather than in that case
    OBJECT_ATTRIBUTES attributes;
    switch (command & MOVIE_REQUEST) {
    case MOVIE_STOP:
        // @bug logic: a failed NtCreateFile can leave movie_file at
        // INVALID_HANDLE_VALUE. this passes the non-null check, so both
        // NtSetInformationFile and NtClose receive an invalid handle
        if ((movie_flags & MOVIE_TO_FILE) && movie_file) {
            FILE_DISPOSITION_INFORMATION disposition;
            disposition.DeleteFile = TRUE;
            NtSetInformationFile(movie_file, &movie_io_status, &disposition,
                                 sizeof(disposition),
                                 FileDispositionInformation);
            NtClose(movie_file);
            movie_file = 0;
        }
        device->movie_state &= ~(MOVIE_CAPTURING | MOVIE_PLAYING_BACK);
        device->movie_command = MOVIE_STOPPED;
        if (device->movie_frame) {
            XMemFreeDefault(device->movie_frame,
                            D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        }
        device->movie_frame = 0;
        break;
    case MOVIE_START: {
        MovieStart *start = (MovieStart *)device->movie_frame;
        movie_flags = start->flags;
        // @hack spelling: milliseconds is read ahead of unk_8 and unk_c,
        // instead of reading start->milliseconds at its use
        unsigned int milliseconds = start->milliseconds;
        unread_3d95a4 = start->unk_8;
        unread_3d95c8 = start->unk_c;
        movie_saved_interval = INTERVAL_NONE_KEPT;
        LARGE_INTEGER frequency;
        QueryPerformanceFrequency(&frequency);
        movie_interval.QuadPart = milliseconds * frequency.QuadPart / 1000;
        movie_last_time.QuadPart = 0;
        D3DSurface *shown = shown_buffer_get();
        unsigned int halvings = movie_flags & MOVIE_HALVINGS;
        unsigned int deep = movie_flags & MOVIE_DEEP;
        D3DSurface target;
        surface_header_set(
            surface_width(shown) >> halvings, surface_height(shown) >> halvings,
            deep ? D3DFMT_LIN_X8R8G8B8 : D3DFMT_LIN_X1R5G5B5, &target, 0, 0);
        unsigned int size = surface_pitch(&target) * surface_height(&target) +
                            sizeof(MovieFrameHeader);
        BITMAPINFOHEADER header;
        header.biSize = sizeof(header);
        // @hack spelling: read width and height into locals before assigning
        // either field in header
        unsigned int width = surface_width(&target);
        header.biWidth = width;
        unsigned int height = surface_height(&target);
        header.biHeight = height;
        header.biPlanes = 1;
        header.biBitCount = deep ? 24 : 16;
        header.biCompression = BI_RGB;
        header.biSizeImage = size;
        movie_frame_size = size;
        header.biXPelsPerMeter = 0;
        header.biYPelsPerMeter = 0;
        header.biClrUsed = 0;
        header.biClrImportant = surface_pitch(&target);
        D3DResource_Release(shown);
        device->movie_frame = (MovieFrameHeader *)contiguous_alloc(
            SECTORS_ROUND_UP(size), D3DTILE_ALIGNMENT,
            XALLOC_MEMPROTECT_READWRITE);
        if (!device->movie_frame) {
            device->movie_command = MOVIE_FAILED_MEMORY;
            break;
        }
        *(BITMAPINFOHEADER *)device->movie_frame = header;
        if (movie_flags & MOVIE_TO_FILE) {
            // @hack type: the clamp compares file_size as a signed
            // LARGE_INTEGER. a ULARGE_INTEGER would avoid the cast for
            // GetDiskFreeSpaceExA
            LARGE_INTEGER file_size;
            OBJECT_ATTRIBUTES attributes;
            movie_file = INVALID_HANDLE_VALUE;
            // @bug uninitialized: a failed GetDiskFreeSpaceExA leaves file_size
            // unset. the signed comparison only caps the size at MOVIE_FILE_MAX
            // when the high bit is clear
            if (!GetDiskFreeSpaceExA(MOVIE_DRIVE_TEXT,
                                     (ULARGE_INTEGER *)&file_size, 0, 0)) {
                d3d_debug_print(FREE_SPACE_FAILED_TEXT, GetLastError());
            }
            if (file_size.QuadPart > MOVIE_FILE_MAX) {
                file_size.QuadPart = MOVIE_FILE_MAX;
            }
            InitializeObjectAttributes(&attributes, &movie_file_name,
                                       OBJ_CASE_INSENSITIVE, 0);
            long status = NtCreateFile(
                &movie_file,
                GENERIC_WRITE | SYNCHRONIZE | FILE_WRITE_ATTRIBUTES,
                &attributes, &movie_io_status, &file_size, 0, 0, FILE_SUPERSEDE,
                FILE_NON_DIRECTORY_FILE | FILE_NO_INTERMEDIATE_BUFFERING);
            if (status < 0) {
                d3d_debug_print(CREATE_FAILED_TEXT, status);
                device->movie_command = MOVIE_FAILED_FILE;
                break;
            }
            movie_file_offset.QuadPart = 0;
            SetFilePointerEx(movie_file, file_size, 0, FILE_BEGIN);
            SetEndOfFile(movie_file);
            SetFilePointerEx(movie_file, movie_file_offset, 0, FILE_BEGIN);
        }
        device->movie_state |= MOVIE_CAPTURING;
        device->movie_command = MOVIE_STARTED;
        movie_frame_count = 0;
        break;
    }
    case MOVIE_CAPTURE_NEXT:
        while (command) {
            Sleep(1);
            command = device->movie_command;
        }
        // fall through to normal capture once the monitor clears the request
    case 0:
        movie_frame_capture();
        break;
    case MOVIE_PLAY: {
        device->movie_state =
            (device->movie_state & ~MOVIE_CAPTURING) | MOVIE_PLAYING_BACK;
        if (WaitForSingleObject(movie_file, MOVIE_IO_TIMEOUT) == WAIT_TIMEOUT) {
            d3d_debug_print(WRITE_TIMEOUT_TEXT);
            // the last frame's write hasn't finished: it comes off the count
            if (movie_frame_count > 0) {
                movie_frame_count--;
            }
        }
        unread_3d95a4 &= ~1;
        NtClose(movie_file);
        movie_file = INVALID_HANDLE_VALUE;
        InitializeObjectAttributes(&attributes, &movie_file_name,
                                   OBJ_CASE_INSENSITIVE, 0);
        long status =
            NtCreateFile(&movie_file, GENERIC_READ | DELETE | SYNCHRONIZE,
                         &attributes, &movie_io_status, 0, 0, 0, FILE_OPEN,
                         FILE_SEQUENTIAL_ONLY | FILE_NO_INTERMEDIATE_BUFFERING);
        if (status < 0) {
            d3d_debug_print(REOPEN_FAILED_TEXT, status);
            device->movie_command = MOVIE_FAILED_FILE;
            break;
        }
        movie_file_offset.QuadPart = 0;
        device->movie_command = MOVIE_PLAY_STARTED;
        break;
    }
    case MOVIE_VERSION: {
        MovieVersionRequest *request =
            (MovieVersionRequest *)device->movie_frame;
        movie_request_version = request->version;
        switch (request->version) {
        case MOVIE_VERSION_ANSWERED:
            sprintf(request->answer, VERSION_FORMAT_TEXT, LIBRARY_VERSION_TEXT,
                    LIBRARY_BUILD_TEXT);
            device->movie_command = MOVIE_VERSION_GIVEN;
            break;
        default:
            device->movie_command = MOVIE_VERSION_REFUSED;
            break;
        }
        break;
    }
    }
}
