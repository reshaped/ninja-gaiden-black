// the console's own calls: its settings, physical memory, sections, drives,
// saved games, signatures and launches. a call that fails returns a Win32
// error, or else sets the thread's last error
#ifndef XBOX_H
#define XBOX_H
#include <windef.h>
#include <winnt.h>
#include <winbase.h>
#include <xinput.h>

// for XGetGameRegion, a bit for each region whose discs play
#define XC_GAME_REGION_NA 0x1
#define XC_GAME_REGION_JAPAN 0x2
#define XC_GAME_REGION_RESTOFWORLD 0x4

// for XGetAVPack: the cable the console started with
#define XC_AV_PACK_HDTV 1
#define XC_AV_PACK_RFU 3
#define XC_AV_PACK_STANDARD 6

#define XC_VIDEO_STANDARD_PAL_I 3

// for XGetVideoFlags
#define XC_VIDEO_FLAGS_WIDESCREEN 0x1
#define XC_VIDEO_FLAGS_HDTV_720p 0x2
#define XC_VIDEO_FLAGS_HDTV_1080i 0x4
#define XC_VIDEO_FLAGS_HDTV_480p 0x8
#define XC_VIDEO_FLAGS_LETTERBOX 0x10
#define XC_VIDEO_FLAGS_PAL_60Hz 0x40

#define XC_AUDIO_FLAGS_MONO 0x1
// for XGetAudioFlags: the modes the user allows, and the encodings
#define XC_AUDIO_FLAGS_BASIC(flags) ((flags) & 0xffff)
#define XC_AUDIO_FLAGS_ENCODED(flags) ((flags) & 0xffff0000)

#define XC_LANGUAGE_ENGLISH 1
#define XC_LANGUAGE_JAPANESE 2
#define XC_LANGUAGE_GERMAN 3
#define XC_LANGUAGE_FRENCH 4
#define XC_LANGUAGE_SPANISH 5
#define XC_LANGUAGE_ITALIAN 6

#define XSAVEGAME_NOCOPY 0x1 // the save may not be copied

// for a signature's flags
#define XCALCSIG_FLAG_SAVE_GAME 0x0
// a saved game that only this console can sign
#define XCALCSIG_FLAG_NON_ROAMABLE 0x1
#define XCALCSIG_FLAG_CONTENT 0x2
#define XCALCSIG_FLAG_DIGEST 0x4
#define XCALCSIG_FLAG_ONLINE 0x8 // fails until XOnline has a key

// in bytes
#define XCALCSIG_SIGNATURE_SIZE 20
#define XC_SYMMETRIC_KEY_SIZE 16

// the kinds of launch data
#define LDT_TITLE 0
#define LDT_LAUNCH_DASHBOARD 1 // the data is an LD_LAUNCH_DASHBOARD
#define LDT_FROM_DASHBOARD 2
#define LDT_FROM_DEBUGGER_CMDLINE 3
#define LDT_NONE 0xffffffff

#define MAX_LAUNCH_DATA_SIZE 3072 // in bytes

// for LD_LAUNCH_DASHBOARD.dwReason
#define XLD_LAUNCH_DASHBOARD_ERROR 1
#define XLD_LAUNCH_DASHBOARD_MEMORY 2
#define XLD_LAUNCH_DASHBOARD_NETWORK_CONFIGURATION 6
#define XLD_LAUNCH_DASHBOARD_NEW_ACCOUNT_SIGNUP 7
#define XLD_LAUNCH_DASHBOARD_ACCOUNT_MANAGEMENT 8
// for dwParameter1, after XLD_LAUNCH_DASHBOARD_ERROR
#define XLD_ERROR_INVALID_XBE 1
#define XLD_ERROR_INVALID_HARD_DISK 2
#define XLD_ERROR_XBE_PARENTAL_CONTROL 4

#define MAX_GAMENAME 128 // in characters, with the null

// called on a thread with TRUE as it starts, and FALSE as it ends
typedef void(__stdcall *XTHREAD_NOTIFY_PROC)(BOOL create);

// the caller's, for as long as it is registered
typedef struct XTHREAD_NOTIFICATION {
    LIST_ENTRY Reserved;
    XTHREAD_NOTIFY_PROC pfnNotifyRoutine;
} XTHREAD_NOTIFICATION;

typedef struct XGAME_FIND_DATA {
    WIN32_FIND_DATAA wfd; // the save's directory
    char szSaveGameDirectory[MAX_PATH]; // its path, with a backslash
    WCHAR szSaveGameName[MAX_GAMENAME]; // the name that made it
} XGAME_FIND_DATA;

// launch data that asks the dashboard for a screen
typedef struct LD_LAUNCH_DASHBOARD {
    unsigned long dwReason; // an XLD_LAUNCH_DASHBOARD_ screen
    unsigned long dwContext;
    // for XLD_LAUNCH_DASHBOARD_MEMORY, dwParameter1 holds the drive letter and
    // dwParameter2 holds the number of blocks to free. for a dashboard error,
    // dwParameter1 holds the XLD_ERROR_ code
    unsigned long dwParameter1;
    unsigned long dwParameter2;
    unsigned char Reserved[MAX_LAUNCH_DATA_SIZE - 16];
} LD_LAUNCH_DASHBOARD;

#ifdef __cplusplus
extern "C" {
#endif

// read a setting of at most length bytes. it returns ERROR_SUCCESS, or a Win32
// error
unsigned long __stdcall XQueryValue(unsigned long index, unsigned long *type,
                                    void *value, unsigned long length,
                                    unsigned long *result_length);

// each of these returns 0 for a setting that the kernel can't give

unsigned long __stdcall XGetGameRegion(void);
unsigned long __stdcall XGetAVPack(void);
unsigned long __stdcall XGetVideoStandard(void);
// high-definition modes need XC_AV_PACK_HDTV, and are never given for PAL-I
unsigned long __stdcall XGetVideoFlags(void);
// XC_AV_PACK_RFU gives XC_AUDIO_FLAGS_MONO alone, and XC_AV_PACK_STANDARD gives
// no encodings
unsigned long __stdcall XGetAudioFlags(void);
unsigned long __stdcall XGetLanguage(void);
// return the limit on the ratings of games
unsigned long __stdcall XGetParentalControlSetting(void);
// restart the six-hour countdown to automatic shutdown while idle
void __stdcall XAutoPowerDownResetTimer(void);

// allocate contiguous memory at the requested physical address. if address is
// MAXULONG_PTR, any block satisfying alignment will do. protect contains PAGE_
// flags. return null on failure
void *__stdcall XPhysicalAlloc(unsigned long size, unsigned long address,
                               unsigned long alignment, unsigned long protect);
// allocate contiguous memory between lowest and highest, as XPhysicalAlloc
void *__stdcall XPhysicalAllocEx(unsigned long size, unsigned long lowest,
                                 unsigned long highest, unsigned long alignment,
                                 unsigned long protect);
// set the protection of whole pages, those that the bytes touch
void __stdcall XPhysicalProtect(void *address, unsigned long size,
                                unsigned long protect);
void __stdcall XPhysicalFree(void *address);
unsigned long __stdcall XQueryMemoryProtect(void *address);
// for XMemAllocDefault's attributes
typedef struct XALLOC_ATTRIBUTES {
    unsigned long dwObjectType : 13;
    unsigned long dwHeapTracksAttributes : 1;
    unsigned long dwUnused : 1;
    unsigned long dwFixed : 1;
    unsigned long dwAllocatorId : 8;
    // physical allocations use page alignment for codes 0 and 1. code 1 also
    // limits the block to the first 16 MB. other codes select 1 << dwAlignment
    // bytes
    unsigned long dwAlignment : 4;
    unsigned long dwMemoryProtect : 2; // an XALLOC_MEMPROTECT_
    unsigned long dwZeroInitialize : 1;
    unsigned long dwMemoryType : 1; // an XALLOC_MEMTYPE_
} XALLOC_ATTRIBUTES;

#define XALLOC_MEMTYPE_HEAP 0
#define XALLOC_MEMTYPE_PHYSICAL 1

#define XALLOC_MEMPROTECT_NOCACHE 1
#define XALLOC_MEMPROTECT_READWRITE 2
#define XALLOC_MEMPROTECT_WRITECOMBINE 3

// for dwAllocatorId
typedef enum XALLOC_ALLOCATOR_IDS {
    eXALLOCAllocatorId_D3D = 0x80,
    eXALLOCAllocatorId_XAPI = 0x83
} XALLOC_ALLOCATOR_IDS;

// allocate size bytes from the title heap or physical memory according to
// attributes. return null on failure. heap failure leaves the last error
// unchanged
void *__stdcall XMemAllocDefault(unsigned long size, unsigned long attributes);
// free the block using the same memory type in attributes as for allocation
void __stdcall XMemFreeDefault(void *address, unsigned long attributes);

// run the notification routine on thread startup and exit. pass FALSE for
// do_register to remove the routine
void __stdcall XRegisterThreadNotifyRoutine(XTHREAD_NOTIFICATION *notification,
                                            BOOL do_register);

// find a section by name ignoring case. return its handle or
// INVALID_HANDLE_VALUE
void *__stdcall XGetSectionHandleA(const char *name);
// load the section and return its virtual address, or null on failure
void *__stdcall XLoadSectionByHandle(void *handle);
BOOL __stdcall XFreeSectionByHandle(void *handle);
// return the bytes that the section takes once it is loaded
unsigned long __stdcall XGetSectionSize(void *handle);

// return the cluster size in bytes for the drive containing root or zero on
// failure
unsigned long __stdcall XGetDiskClusterSizeA(const char *root);
// mount the shared cache partition as drive Z. format it if the game has no
// valid cache entry or if format_clean is set. format_clean also forces a
// format on the next mount
BOOL __stdcall XMountUtilityDrive(BOOL format_clean);
// format Z:
BOOL __stdcall XFormatUtilityDrive(void);
// mount the data of another title, which the running one's certificate must
// list. root's drive picks what is mounted, and *drive gets its letter. T:
// gives that title's data, as 'W'. a memory unit gives its saves on the unit,
// as 'X'. any other drive gives its saves on the hard disk, as 'X'. it returns
// ERROR_SUCCESS, or a Win32 error
unsigned long __stdcall
XMountAlternateTitleA(const char *root, unsigned long title_id, char *drive);
// drive is a letter that XMountAlternateTitleA gave. it returns ERROR_SUCCESS,
// or a Win32 error
unsigned long __stdcall XUnmountAlternateTitleA(char drive);

// saved games. root is a drive's root, with its backslash. a name must fit
// MAX_GAMENAME, unchecked

// open a save's directory, or make it, and give its path in path_out with a
// backslash. path_out may be null, and otherwise size must not be 0.
//
// disposition is OPEN_EXISTING, OPEN_ALWAYS or CREATE_NEW. it returns
// ERROR_SUCCESS, or a Win32 error: ERROR_CANNOT_MAKE or ERROR_NO_MATCH where
// the directory is not this save's, or is damaged. by a shipped bug, a
// failed write of a new save's name leaves a damaged directory, which
// XDeleteSaveGame won't delete
unsigned long __stdcall XCreateSaveGame(const char *root, const WCHAR *name,
                                        unsigned long disposition,
                                        unsigned long flags, char *path_out,
                                        unsigned int size);
// delete a save and its directory contents. return ERROR_SUCCESS,
// ERROR_NO_MATCH if the directory belongs to a different save or another Win32
// error
unsigned long __stdcall XDeleteSaveGame(const char *root, const WCHAR *name);
// find root's first save. it returns a handle for XFindNextSaveGame and
// XFindClose, or INVALID_HANDLE_VALUE
void *__stdcall XFindFirstSaveGame(const char *root, XGAME_FIND_DATA *data);
// return FALSE with ERROR_NO_MORE_FILES after the last
BOOL __stdcall XFindNextSaveGame(void *handle, XGAME_FIND_DATA *data);
BOOL __stdcall XFindClose(void *handle);

// open a song of the user's soundtracks. async asks for overlapped, unbuffered
// reads. it returns a handle for CloseHandle, or INVALID_HANDLE_VALUE
void *__stdcall XOpenSoundtrackSong(unsigned long song, BOOL async);

// begin a signature of flags' kind. a saved game's takes title_id's key, for
// the running title or one that its certificate lists. other kinds don't read
// title_id. it returns a handle for XCalculateSignatureEnd, or
// INVALID_HANDLE_VALUE
void *__stdcall XCalculateSignatureBeginEx(unsigned long flags,
                                           unsigned long title_id);
// as XCalculateSignatureBeginEx, for the running title
void *__stdcall XCalculateSignatureBegin(unsigned long flags);
// return ERROR_SUCCESS, or a Win32 error
unsigned long __stdcall XCalculateSignatureUpdate(void *handle,
                                                  const unsigned char *data,
                                                  unsigned long size);
// write the signature, and free the handle. signature takes
// XCALCSIG_SIGNATURE_SIZE bytes, or 100 for XCALCSIG_FLAG_ONLINE, and null
// drops it. it returns ERROR_SUCCESS, or a Win32 error
unsigned long __stdcall XCalculateSignatureEnd(void *handle,
                                               unsigned char *signature);

// reboot into an executable on D: or an update on T:. null path selects the
// dashboard. data is null or points to MAX_LAUNCH_DATA_SIZE bytes. only failure
// returns, with a Win32 error
unsigned long __stdcall XLaunchNewImageA(const char *path, void *data);
// retrieve MAX_LAUNCH_DATA_SIZE bytes of launch data once. return
// ERROR_NOT_FOUND if no data is available from this title, the dashboard or the
// debugger
unsigned long __stdcall XGetLaunchInfo(unsigned long *type, void *data);

#ifdef __cplusplus
}
#endif

#endif
