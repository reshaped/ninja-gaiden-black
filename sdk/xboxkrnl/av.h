// video encoder settings and display persistence across reboot
#ifndef XBOXKRNL_AV_H
#define XBOXKRNL_AV_H
#include <xboxkrnl.h>

// for AvSendTVEncoderOption's option. *result gets the answer of an AV_QUERY_
// option, or of AV_OPTION_GUESS_FIELD
#define AV_QUERY_AV_CAPABILITIES 6
#define AV_OPTION_BLANK_SCREEN 9 // 1 blanks the screen, and 0 shows it
#define AV_OPTION_FLICKER_FILTER 11 // from 0, for none, to 5
#define AV_OPTION_ENABLE_LUMA_FILTER 14 // 1 softens the picture
#define AV_OPTION_GUESS_FIELD 15 // the answer's low bit is the field shown
#define AV_QUERY_ENCODER_TYPE 16

// AV_QUERY_AV_CAPABILITIES answers with the AV pack and the television
// standard, in these two masks. its higher bits are the AV_FLAGS_ of the modes
// that the console's settings allow
#define AV_PACK_MASK 0xff
#define AV_PACK_NONE 0
#define AV_PACK_SCART 3
#define AV_PACK_HDTV 4
#define AV_PACK_VGA 5
#define AV_STANDARD_MASK 0xff00
#define AV_STANDARD_BIT_SHIFT 8
#define AV_STANDARD_NTSC_M 0x100
#define AV_STANDARD_NTSC_J 0x200
#define AV_STANDARD_PAL_I 0x300

// what a mode is like. an av_mode is a code, and these aren't its bits
#define AV_FLAGS_WIDESCREEN 0x10000
#define AV_FLAGS_HDTV_720p 0x20000
#define AV_FLAGS_HDTV_1080i 0x40000
#define AV_FLAGS_HDTV_480p 0x80000
#define AV_FLAGS_INTERLACED 0x200000
#define AV_FLAGS_60Hz 0x400000
#define AV_FLAGS_50Hz 0x800000
#define AV_FLAGS_FIELD 0x1000000
#define AV_FLAGS_10x11PAR 0x2000000

#ifdef __cplusplus
extern "C" {
#endif

// registers is where the GPU's registers are mapped, or null for an AV_QUERY_
// option. result may be null for an option with no answer
__declspec(dllimport) void __stdcall AvSendTVEncoderOption(void *registers,
                                                           ULONG option,
                                                           ULONG parameter,
                                                           ULONG *result);
// take one step toward showing the picture at frame_buffer in av_mode. start
// from a step of 0, and pass each step returned to the next call. the mode is
// set once it returns 0.
//
// frame_buffer comes from the surface's Data field and format is its D3DFORMAT.
// pitch counts bytes between rows. pass half the row pitch for AV_FLAGS_FIELD
__declspec(dllimport) ULONG __stdcall
AvSetDisplayMode(void *registers, ULONG step, ULONG av_mode, ULONG format,
                 ULONG pitch, ULONG frame_buffer);
// address of the contiguous image buffer kept on screen across a reboot, or
// null. Direct3D stores a D3DSurface followed by its pixels. the kernel saves
// the address. the caller preserves and frees the buffer
__declspec(dllimport) void *__stdcall AvGetSavedDataAddress(void);
__declspec(dllimport) void __stdcall AvSetSavedDataAddress(void *address);

#ifdef __cplusplus
}
#endif

#endif
