// CRI's MPEG system stream parser. each handle retains the most recent pack,
// system and packet headers
#ifndef SOFDEC_MPS_MPS_H
#define SOFDEC_MPS_MPS_H

#ifdef __cplusplus
extern "C" {
#endif

struct MpsHandle;

// the states of a handle
#define MPS_STAT_FREE 1
#define MPS_STAT_USED 2

// MPEG's stream ids. a packet's start code is 0x000001, then its stream id
#define MPS_STREAM_FIRST 0xbc
#define MPS_STREAM_PRIVATE_1 0xbd
#define MPS_STREAM_PADDING 0xbe
#define MPS_STREAM_PRIVATE_2 0xbf
#define MPS_STREAM_AUDIO_FIRST 0xc0
#define MPS_STREAM_AUDIO_LAST 0xdf
#define MPS_STREAM_VIDEO_FIRST 0xe0
#define MPS_STREAM_VIDEO_LAST 0xef

// the kinds of packet, by stream id
#define MPS_KIND_AUDIO 0
#define MPS_KIND_VIDEO 1
#define MPS_KIND_PRIVATE 2 // private stream 1 or 2
#define MPS_KIND_PADDING 3
#define MPS_KIND_OTHER 4

// the kinds of start code, a bit each
#define MPS_PACK 0x10000
#define MPS_SYSTEM 0x20000
#define MPS_PACKET 0x40000
#define MPS_END 0x80000 // the end of the stream

// the kinds of system header, which index MpsHandle.systems
#define MPS_SYSTEM_AUDIO 0 // it has audio streams, and maybe video ones
#define MPS_SYSTEM_VIDEO 1 // it has video streams alone
#define MPS_SYSTEM_OTHER 2 // it has neither
#define MPS_SYSTEM_KINDS 3

// the indexes of MpsSystemInfo.flags
#define MPS_FLAG_CSPS 0 // set for a constrained system parameters stream
#define MPS_FLAG_AUDIO_LOCK 1
#define MPS_FLAG_VIDEO_LOCK 2
#define MPS_FLAGS 3

// the stream entries of a system header that MpsSystemHeader has room for
#define MPS_SYSTEM_STREAMS 48

#define MPS_UNKNOWN (-1) // a field that no header has set yet
#define MPS_NO_STAMP (-1) // a time stamp that the packet's header lacks
#define MPS_LENGTH_BYTES 2 // of a packet's length field
#define MPS_START_CODE_BYTES 4
#define MPS_PACK_BYTES 12 // of an MPEG-1 pack header, all told

// a call that refuses a handle, a null or a free one, reports its code below to
// the library's MpsError and returns the code. it leaves every output as it
// was, but for MPS_DecHd's
#define MPS_ERR_SET_ERR_FN ((int)0xff020101)
#define MPS_ERR_DESTROY ((int)0xff020103)
#define MPS_ERR_GET_PACK_HD ((int)0xff020201)
// MPS_GetSysHd's and MPS_GetLastSysHd's
#define MPS_ERR_GET_SYS_HD ((int)0xff020202)
#define MPS_ERR_GET_PKET_HD ((int)0xff020203)
#define MPS_ERR_DEC_HD ((int)0xff020301)

// called with each nonzero code reported, and MPS_SetErrFn's object
typedef void (*MpsErrorFunc)(void *object, int code);

typedef struct MpsError {
    MpsErrorFunc func; // or null
    void *object;
    int code; // the last code reported
} MpsError;

// a stream's entry in a system header
typedef struct MpsSystemStream {
    unsigned char stream_id;
    // the unit of buffer_size_bound: 0 for 128 bytes, 1 for 1024
    unsigned char buffer_bound_scale;
    unsigned short buffer_size_bound;
} MpsSystemStream;

// a system header as an MpsSystemFunc is told it. it lasts only for the call
typedef struct MpsSystemHeader {
    int rate_bound; // in units of 50 bytes a second
    unsigned char audio_bound;
    unsigned char fixed;
    unsigned char csps;
    unsigned char audio_lock;
    unsigned char video_lock;
    unsigned char video_bound;
    // the top bit and the low seven of the byte after video_bound, by their
    // names in MPEG-2. MPEG-1 reserves the whole byte
    unsigned char packet_rate_restriction;
    unsigned char reserved_bits;
    int count; // the entries of streams that are set
    MpsSystemStream streams[MPS_SYSTEM_STREAMS];
} MpsSystemHeader;

// called with each system header a handle decodes, and with the object
// mps_set_system_callback was given
typedef void (*MpsSystemFunc)(void *object, MpsSystemHeader *header);
// called with the stream id of each packet a handle decodes, and with the
// object mps_set_packet_callback was given. the handle's packet is already
// this one
typedef void (*MpsPacketFunc)(void *object, unsigned char stream_id);

typedef int (*MpsDecodeFunc)(struct MpsHandle *mps, const unsigned char *data,
                             int size, int *used, int *kinds);

// what a pack header said, read as MPEG-1 lays it out. for an MPEG-2 pack only
// mpeg1 is right
typedef struct MpsPackInfo {
    __int64 scr; // the system clock reference, in ticks of 90 kHz
    int mpeg1; // 1, or 0 for an MPEG-2 pack
    int mux_rate; // in units of 50 bytes a second
} MpsPackInfo;

// what a system header said
typedef struct MpsSystemInfo {
    int length; // the header's bytes after its length field
    int rate_bound; // in units of 50 bytes a second
    int audio_bound; // the most audio streams at once
    int video_bound; // the most video streams at once
    int fixed; // 1 for a fixed bit rate
    int flags[MPS_FLAGS]; // by MPS_FLAG_
} MpsSystemInfo;

// what a packet's header said, read as MPEG-1 lays it out
typedef struct MpsPacket {
    // the presentation and the decoding time stamp, in ticks of 90 kHz, each
    // MPS_NO_STAMP where the header has none. a padding or a private stream 2
    // packet leaves both as they were
    __int64 pts;
    __int64 dts;
    int stream_id;
    int kind; // an MPS_KIND_
    // the stream's number in its kind: from 0 for audio or video, 1 or 2 for a
    // private stream, and 0 for any other
    int channel;
    int length; // the bytes after the length field
    // the decoder's buffer in bytes, from the last packet that gave one
    int buffer_size;
    int size; // the bytes of data. negative where the header outruns length
} MpsPacket;

typedef struct MpsHandle {
    int stat; // an MPS_STAT_
    MpsError error;
    // the bytes of a packet's length field: MPS_LENGTH_BYTES, which nothing
    // changes. any other value has the field read as 4 bytes
    int length_bytes;
    int pad_14;
    MpsPackInfo pack;
    MpsSystemInfo last_system;
    // MPS_DecHd saves only the last system header decoded per call. it updates
    // the slot for that header's MPS_SYSTEM_ kind and leaves the other slots
    // alone
    MpsSystemInfo systems[MPS_SYSTEM_KINDS];
    MpsPacket packet;
    // nothing reads unk_d0, unk_d8, unk_dc or unk_e0. MPS_Create clears them
    int unk_d0;
    MpsDecodeFunc decode;
    int unk_d8;
    int unk_dc;
    int unk_e0;
    MpsSystemFunc system_func; // or null
    void *system_object;
    // the values of SFD_COND_87 and SFD_COND_88. nothing reads them
    int unk_ec;
    int unk_f0;
    MpsPacketFunc packet_func; // or null
    void *packet_object;
    int pad_fc;
} MpsHandle;

// the library's work, which MPS_Init is given
typedef struct MpsLibrary {
    MpsError error;
    int count;
    MpsHandle handles[1]; // count of them
} MpsLibrary;

// lay count free handles out in work, which the library keeps, and return 0.
// work must hold an MpsLibrary, and an MpsHandle more for each handle after the
// first
int MPS_Init(int count, void *work);
void MPS_Finish(void); // free every handle
// the hooks that MPS_Init and MPS_Finish end with, empty in this build
void MPSDEC_Init(void);
void MPSGET_Init(void);
void MPSDEC_Finish(void);
void MPSGET_Finish(void);

// returns 0 for a handle in use, or -1 for a null or a free one
int MPSLIB_CheckHn(MpsHandle *mps);
// report code to mps->error, or the library's for a null mps, and return it
int MPSLIB_SetErr(MpsHandle *mps, int code);
// set the error function of mps, or the library's for a null mps. it returns 0,
// or refuses a free mps. MPS reports every error to the library's function, and
// never calls a handle's
int MPS_SetErrFn(MpsHandle *mps, MpsErrorFunc func, void *object);

// take a free handle, with nothing decoded and no error function or callbacks.
// it returns null when none is free
MpsHandle *MPS_Create(void);
// free mps. it returns 0, or refuses mps
int MPS_Destroy(MpsHandle *mps);

// decode headers from data into mps and return 0. continue past packs and
// system headers. stop after a packet header, before an end code or
// unrecognized bytes, or when fewer than MPS_START_CODE_BYTES remain
//
// *kinds is the mask of start codes seen. *used counts the bytes consumed,
// excluding the packet payload and any end code. an invalid handle leaves both
// at 0 and returns an error
//
// the decoder reads whole headers, so *used can exceed size. the 8 bytes after
// the last header must be readable. a system header with more than
// MPS_SYSTEM_STREAMS streams overruns the stack
int MPS_DecHd(MpsHandle *mps, const unsigned char *data, int size, int *used,
              int *kinds);
// the decoder of every handle, which MPS_DecHd calls. it adds to *used and
// *kinds, so both must be 0
int mps_decode_headers(MpsHandle *mps, const unsigned char *data, int size,
                       int *used, int *kinds);
// returns the kind of the start code in the 4 bytes at data, or 0 for none
int MPSDEL_CheckDelim(const unsigned char *data);

// copy what the last header of a kind said. each returns 0, or refuses mps
int MPS_GetPackHd(MpsHandle *mps, MpsPackInfo *pack);
int MPS_GetLastSysHd(MpsHandle *mps, MpsSystemInfo *system);
// the last system header kept for kind, an MPS_SYSTEM_ kind
int MPS_GetSysHd(MpsHandle *mps, MpsSystemInfo *system, int kind);
int MPS_GetPketHd(MpsHandle *mps, MpsPacket *packet);

// have func called for each system header, or for each packet, that mps
// decodes. a null func ends the calls. a null or a free mps is ignored
void mps_set_system_callback(MpsHandle *mps, MpsSystemFunc func, void *object);
void mps_set_packet_callback(MpsHandle *mps, MpsPacketFunc func, void *object);
// a null or a free mps is ignored
void mps_set_unk_ec_f0(MpsHandle *mps, int unk_ec, int unk_f0);

#ifdef __cplusplus
}
#endif

#endif
