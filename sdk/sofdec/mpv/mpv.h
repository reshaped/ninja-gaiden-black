// CRI's MPEG-1 video decoder. SFD supplies the frame buffers
#ifndef SOFDEC_MPV_MPV_H
#define SOFDEC_MPV_MPV_H
#include <sj.h>

#include "sofdec/mpv/macroblock.h"
#include "sofdec/sfd/error.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MPV_STAT_FREE 1
#define MPV_STAT_USED 2

// per-handle options set by MPV_SetCond
#define MPV_CONDITIONS 16
// when no start code remains, return MPV_END_OF_INPUT if recovery is enabled or
// MPV_MISSED_DELIMITER otherwise
#define MPV_COND_RECOVER 1
#define MPV_COND_DECODE 2 // unused
// diagonal half-pixel prediction. mode 0 averages all four neighbors. mode 1
// averages only the upper left and lower right samples
#define MPV_COND_DIAGONAL_HALF_PEL 3
// only 0 and 1 are valid. both produce the same result
#define MPV_COND_RECONSTRUCT 4
// sets the unused subtract_at field to 4 when enabled or -1 otherwise
#define MPV_COND_LUMA_OFFSET 5
// SfdCreateParam.buffer_format must be SFD_BUFFER_PLANAR. other formats leave a
// null decoder callback
#define MPV_COND_BUFFER_FORMAT 6
// interval between callbacks in macroblocks. each picture restarts the count
#define MPV_COND_COUNTDOWN 7
// void (*)(void *object), or null to disable
#define MPV_COND_COUNTDOWN_FUNC 8
#define MPV_COND_COUNTDOWN_OBJECT 9 // callback argument

// header levels that can carry user data
#define MPV_LEVEL_NONE 0
#define MPV_LEVEL_SEQUENCE 1
#define MPV_LEVEL_GROUP 2
#define MPV_LEVEL_PICTURE 3
#define MPV_LEVELS 4

#define MPV_MPEG_1 1
#define MPV_MPEG_2 2

#define MPV_BIT_RATE_VARIABLE 0x3ffff

// work buffer size in bytes for mpv_tables_init
#define MPVVLC_WORK_SIZE 0x5b0

// mpv_check_version excludes trailing padding from the size of MpvHandle
#define MPV_OBJECT_SIZE 0x13a8
#define MPV_PICTURE_SIZE 0x80

// initialization errors unreachable in this build
#define MPV_ERR_VLC_SIZE ((int)0xff03ff03)
#define MPV_ERR_VERSION ((int)0xff03ff07)
#define MPV_ERR_SECTION_ORDER ((int)0xff03ff05)
// invalid handle errors by function
#define MPV_ERR_DESTROY ((int)0xff030201)
#define MPV_ERR_SET_COND ((int)0xff030202)
#define MPV_ERR_SET_ERR_FUNC ((int)0xff030203)
#define MPV_ERR_DECODE_FRM ((int)0xff030209)
#define MPV_ERR_SKIP_FRM ((int)0xff03020a)
#define MPV_ERR_GET_PIC_ATR ((int)0xff03020c) // from MPV_DecodePicAtr too
#define MPV_ERR_GET_BIT_RATE ((int)0xff03020d)
#define MPV_ERR_GET_LINK_FLG ((int)0xff03020e)
#define MPV_ERR_GET_VBV ((int)0xff03020f)
#define MPV_ERR_GET_COND ((int)0xff030210)
#define MPV_ERR_REQUEST_STOP ((int)0xff030211)
#define MPV_ERR_NO_DELIMITER ((int)0xff030305)
// MPV_COND_RECOVER selects the result when no start code remains
#define MPV_MISSED_DELIMITER (-2)
#define MPV_END_OF_INPUT (-3)

typedef void (*MPV_ERRFN)(void *object, int code);
// user data callback. level identifies the preceding header
typedef void (*MpvUserDataFunc)(void *object, int level);

// big-endian bit reader
typedef struct MpvBits {
    // unread bits left-aligned and padded with zeros
    unsigned int cache;
    unsigned int next; // lookahead word
    int position; // bits consumed in the current word, 0 to 31
    char *p; // first byte after next
} MpvBits;

#define MPV_PLANE_CB 0
#define MPV_PLANE_CR 1
#define MPV_PLANE_Y 2
typedef struct MpvFrame {
    unsigned char *planes[3]; // by MPV_PLANE_ index
    short chroma_pitch; // Cb and Cr stride in bytes
    short luma_pitch; // Y stride in bytes
} MpvFrame;

// most recent picture headers. fields absent from the stream keep their
// MPV_Create defaults. unk_6c is never initialized. SFD copies the other
// unknown fields to SfdFrameFormat and tests only unk_57
typedef struct MpvPicture {
    // the first 14 fields also support word access
    union {
        struct {
            int width; // pixels
            int height;
            int mb_width; // 16 pixels per macroblock
            int mb_height;
            int frame_rate; // the sequence header's frame rate code
            int temporal_reference;
            int coding_type; // an SFD_PICTURE_ type
            // group time code
            int drop; // drop-frame flag
            int hours;
            int minutes;
            int seconds;
            int pictures;
            int groups; // group header count
            int sequences; // sequence header count
        };
        int words[14];
    };
    int pstruct; // always SFD_FRAME_PICTURE
    int chroma_format; // 4:2:0
    int chromapos[2]; // always 1 and 1
    int bit_rate; // units of 400 bit/s or MPV_BIT_RATE_VARIABLE
    int vbv_size; // units of 2048 bytes
    short unk_50; // always -1
    short unk_52; // always -1
    signed char shown; // extra fields displayed, always zero
    // always -1. zero would make MWSFD display a frame as two fields
    signed char progressive;
    signed char unk_56; // always -1
    // always -1. SFD trusts group time codes only when unk_57 is 0
    signed char unk_57;
    unsigned char second_field; // always 0
    unsigned char aspect_ratio; // the sequence header's code
    unsigned char constrained;
    unsigned char unk_5b; // always 0
    unsigned char unk_5c; // always 0
    unsigned char unk_5d; // always 0xff
    signed char unk_5e; // always -1
    signed char unk_5f; // always -1
    signed char unk_60; // always -1
    unsigned char unk_61; // always 0
    unsigned char unk_62; // always 0xff
    unsigned char unk_63; // always 0xff
    unsigned char unk_64; // always 0xff
    unsigned char pad_65[3];
    // display order within the group
    int display_order;
    unsigned char unk_6c[20];
} MpvPicture;

typedef struct MpvDecodeRequest {
    // past and future reference frames for forward and backward prediction.
    // both use the layout from mpv_set_current_frame. P pictures copy skipped
    // macroblocks to references[1], which must alias the output
    MpvFrame references[2];
    unsigned char *output; // Y, Cb and Cr planes
    MpvPicture *picture; // receives the picture metadata
    // changes in fault and recovery counts for this picture
    int faults;
    int recoveries;
} MpvDecodeRequest;

// user data destination for one header level
typedef struct MpvUserDataOutput {
    SJ_OBJ *sj; // null disables delivery
    MpvUserDataFunc func; // optional callback
    void *object; // callback argument
} MpvUserDataOutput;

// coefficient codes grouped by length
typedef struct MpvCodeTable {
    unsigned char *table;
    int shift; // right shift for a left-aligned code
} MpvCodeTable;

// MPV_Init places this structure after the handles, followed by the VLC work
// buffer and a copy of the clamp table
typedef struct MpvSharedWork {
    unsigned char unk_0[0x1100];
    // 16 masks of 16 bits, two to a word. mask n keeps the low 16 - n bits
    int dc_size_masks[8];
    signed char scan[MPV_COEFFICIENTS]; // backing storage for mpv_scan
    float scale[MPV_COEFFICIENTS]; // IDCT order
    int prefix_lengths[8]; // a copy of mpv_prefix_lengths
    MpvCodeTable codes[6]; // unused tables for 11- and 13- to 17-bit codes
} MpvSharedWork;

// prediction mode from the backward and forward flags
#define MPV_PREDICTED_INDEX(type) (((type) >> 2) & 3)

// byte offsets to subtract from the table pointers. valid indices start at 8
// for codes_11 and 16 for codes_13 and codes_14
#define MPV_CODES_11_BELOW 16
#define MPV_CODES_13_14_BELOW 32

// indices into MpvHandle.dc_predictors
#define MPV_COMPONENT_Y 0
#define MPV_COMPONENT_CB 1
#define MPV_COMPONENT_CR 2

// one handle per video stream
typedef struct MpvHandle {
    MpvBits bits; // macroblock bit reader
    // first_codes handles the initial non-intra coefficient. the remaining
    // tables use code length and the pointer offsets defined above
    union {
        struct {
            unsigned int *first_codes;
            short *codes_11;
            short *codes_13;
            short *codes_14;
            short *codes_15;
            short *codes_16;
            short *codes_17;
        };
        unsigned char *code_tables[7];
    };
    signed char *scan; // mpv_scan, or null before a sequence header is read
    short *dc_masks; // MpvSharedWork.dc_size_masks
    float *scale; // MpvSharedWork.scale
    int *prefix_lengths; // unused
    MpvCodeTable *shared_codes; // MpvSharedWork.codes
    unsigned char *clamp; // points to the entry for zero
    MpvBlockState block;
    MpvIdctWork idct;
    MpvPrediction prediction;
    int unk_f8[6];
    MpvReconstruction reconstruct;
    MpvMacroblockOutput blocks; // current macroblock in the frame
    MpvMacroblockOutput prediction_blocks; // unused
    int state; // an MPV_STAT_ state
    int unk_18c; // unused, initialized to zero
    // indexed by MPV_COND_
    union {
        int params[MPV_CONDITIONS];
        struct {
            int params_before_countdown[MPV_COND_COUNTDOWN];
            int countdown_start;
            void (*countdown_func)(void *object);
            void *countdown_object;
        };
    };
    MpvPicture picture; // latest picture headers
    SfdErrorInfo error;
    MpvDecodeRequest request;
    MpvFrame current; // backed by request.output
    int aspect_ratio_code;
    int bit_rate_code; // units of 400 bit/s
    int vbv_size_code; // units of 2048 bytes
    int constrained_code;
    int closed_gop;
    int broken_link;
    int vbv_delay; // ticks of a 90 kHz clock
    MpvSliceFunc decode_slice; // selected by picture type
    // reconstruct skipped macroblocks. the dispatch table stores this function
    // as an MpvMacroblockFunc
    union {
        void (*skip)(struct MpvHandle *mpv, int increment);
        MpvMacroblockFunc reconstruct_skipped;
    };
    // intra and predicted decoders
    MpvMacroblockFunc decode[2];
    MpvMacroblockFunc reconstruct_intra;
    // slots 1, 2 and 3 predict backward, forward and in both directions.
    // skipped B macroblocks use slot 0, which starts with forward prediction
    // and tracks the last mode used
    MpvMacroblockFunc reconstruct_predicted[4];
    MpvIdctFunc idct_all;
    MpvIdctFunc idct_coded;
    int quantizer; // the current slice's or macroblock's scale
    MpvMotion motion[2]; // forward, then backward
    // each slice starts one macroblock before the row, at x = -1
    int macroblock;
    int y;
    int x;
    int last_macroblock; // last macroblock address in this picture
    int type; // the current macroblock's MPVVLC_MB_ flags
    // bits 31..26 select blocks in output order and bits 29..24 in stream
    // order. both layouts share the four Y bits
    int pattern;
    int dc_predictors[3]; // by MPV_COMPONENT_ index
    // the start code after the first sequence header identifies the MPEG
    // version. zero until then
    int mpeg;
    // version tag from sequence user data
    int code_tag[3];
    // pointers into residual in stream order
    short *block_samples[MPV_BLOCKS];
    int unk_384[7];
    // IDCT output in frame order
    short residual[MPV_BLOCKS][MPV_BLOCK_SAMPLES];
    // blocks in stream order, coefficients in IDCT order
    float coefficients[MPV_BLOCKS][MPV_COEFFICIENTS];
    // quantizer matrices in IDCT order
    unsigned char intra_matrix[MPV_COEFFICIENTS];
    unsigned char matrix[MPV_COEFFICIENTS];
    // forward and backward prediction reuse the IDCT scratch buffer. blocks are
    // in output order
    union {
        unsigned char predictions[2][MPV_BLOCKS * MPV_BLOCK_SAMPLES];
        float idct_scratch[MPV_COEFFICIENTS];
    };
    unsigned char unk_1020[768];
    // always zero. a nonzero value would record a fault at the next search
    int missed_delimiter;
    int missed_delimiters; // missed start code count
    SJCK chunk; // current chunk from the SJ data line
    // bits consumed in the last byte of the slice header
    int start_bit;
    // 3 for full-precision intra DC, 0 otherwise
    int dc_precise;
    MpvBlockDecodeFunc decode_intra_block;
    MpvBlockDecodeFunc decode_block; // non-intra
    int unk_1340; // unused, initialized to zero
    int countdown; // macroblocks until the next callback
    unsigned char *dc_table_luma; // intra Y
    unsigned char *dc_table_chroma; // intra Cb and Cr
    int create_hook_result; // 0 in this build
    // last header level. MPV_Create preserves it
    int user_data_level;
    MpvUserDataOutput user_data[MPV_LEVELS]; // by MPV_LEVEL_
    // picture user data buffer and capacity in bytes
    unsigned char *buffer;
    int buffer_size;
    int buffer_used; // bytes copied by MPV_DecodePicAtr
    int unk_1394;
    // the I and P pictures read since the last sequence or group header
    int reference_pictures;
    // count non-reference pictures since the last I picture, P picture,
    // sequence header or group header
    int other_pictures;
    int slice_faults; // always zero
    int stop; // 1 from mpv_request_stop to the next MPV_Create
    int pad_13a8[6];
} MpvHandle;

// MPV_Init needs one aligned page per handle plus a page for shared tables
#define MPV_WORK_PAGE 0x2000
#define MPV_WORK_ALIGNMENT 32
// caller-owned work must outlive all handles. MPV_Init resets library options
// and errors, initializes count handles and returns zero
int MPV_Init(int count, unsigned char *work);
// the caller owns the work buffer
void MPV_Finish(void);
// acquire a free handle with the library defaults, or return null if all
// handles are busy
MpvHandle *MPV_Create(void);
// zero for an active handle, -1 otherwise
int MPVLIB_CheckHn(MpvHandle *mpv);

// functions with an MPV_ERR_ code report invalid handles to the library error
// handler and return the code if they have a return value. successful calls
// return zero unless noted

int MPV_Destroy(MpvHandle *mpv);
// id must be below MPV_CONDITIONS. a null handle updates both the library
// default and all active handles
int MPV_SetCond(MpvHandle *mpv, int id, int value);
// a null handle reads the library default
int mpv_get_cond(MpvHandle *mpv, int id, int *value);
// reset the library error handler, object, code and counters
void MPVERR_Init(void);
// record and return code, calling the error handler for nonzero errors. a null
// handle selects the library
int MPVERR_SetCode(MpvHandle *mpv, int code);
// pass null for func to disable the error callback
int MPV_SetErrFunc(MpvHandle *mpv, MPV_ERRFN func, void *object);
// check the version string, MPV_OBJECT_SIZE and MPV_PICTURE_SIZE. return -1 on
// any mismatch
int mpv_check_version(const char *version, int object_size, int picture_size);
// table size check disabled in this build. always returns zero
int MPVVLC_IsVlcSizErr(void);

// hooks are inactive in this build

void mpv_init_enter(void);
void mpv_init_leave(void);
void mpv_finish_enter(void);
void mpv_finish_leave(void);
int mpv_create_hook(MpvHandle *mpv);
void mpv_destroy_hook(MpvHandle *mpv);
// a null handle selects the library
void mpv_param_hook(MpvHandle *mpv, int id, int value);
void mpv_picture_done_hook(MpvHandle *mpv);
void mpv_callback_default(void);

// start at the first slice after MPV_DecodePicAtr. a missing sequence header
// can leave the decoder in an infinite loop. check coding_type before decoding.
// values outside SFD_PICTURE_I through SFD_PICTURE_D can select an invalid
// function pointer
//
// a truncated picture still returns zero. request->faults counts early exits
// except explicit stops. missing start codes return MPV_END_OF_INPUT or
// MPV_MISSED_DELIMITER. MPEG-2 returns -1 without changing decoder state
int MPV_DecodeFrm(MpvHandle *handle, SJ_OBJ *sj, MpvDecodeRequest *request);
// skip to the next picture, group, sequence or sequence end. return
// MPV_ERR_NO_DELIMITER if none remains. even a successful skip updates the
// handle error code
int MPV_SkipFrm(MpvHandle *mpv, SJ_OBJ *sj);
// stop after this macroblock. only MPV_Create clears the stop request
void mpv_request_stop(MpvHandle *mpv);
// MPEG-2 stubs return -1
int mpv_decode_mpeg2_header(MpvHandle *mpv, SJ_OBJ *sj);
int mpv_decode_mpeg2_picture(MpvHandle *mpv, SJ_OBJ *sj,
                             MpvDecodeRequest *request);
// return the MPV_DELIM_ flags for the next start code or zero if absent. the
// decoder expects an end-of-block code that D pictures omit
int mpv_decode_d_slice(MpvHandle *mpv, SJ_OBJ *sj);

int MPV_GetPicAtr(MpvHandle *mpv, MpvPicture *picture);

// MPV_Create preserves the next three results. they can describe an earlier
// stream until the new headers arrive

// units of 400 bit/s or MPV_BIT_RATE_VARIABLE
int MPV_GetBitRate(MpvHandle *mpv, int *rate);
#define MPV_VBV_BYTES_VARIABLE (-1)
// set *buffer to the VBV capacity in bytes and *vbv_delay to the delay in ticks
// at 90 kHz. *bytes gives the bytes received during that delay or
// MPV_VBV_BYTES_VARIABLE for variable bit rates. the calculation overflows if
// the delay times the bit rate code exceeds INT_MAX
int mpv_get_vbv(MpvHandle *mpv, int *buffer, int *vbv_delay, int *bytes);
// flags from the last group header
int MPV_GetLinkFlg(MpvHandle *mpv, int *closed_gop, int *broken_link);

// both counters stay at zero. the handle is unchecked
void MPV_GetDctCnt(MpvHandle *mpv, int *first, int *second);

// return 1 if the first slice copies the first and last macroblocks from
// references and skips everything between. the reader can access eight bytes
// past the slice regardless of size
int MPV_IsEmptyBpic(unsigned char *data, int size, int macroblocks);
// a droppable P picture also needs a sequence end or closed group within size
// bytes, with only B pictures between. the type check uses the wrong bits for
// intervening pictures. reads can extend eight bytes past the slice and four
// bytes past size
int mpv_is_droppable_p_picture(unsigned char *data, int size, int macroblocks);

// build the VLC tables. a non-null work buffer holds copies of selected tables
// for the decoder. shared is unused
void mpv_tables_init(unsigned char *work, unsigned char *shared);
// increment entries pack length in bits 0..3, increment in 4..9 and optional
// macroblock flags from bit 10 up
#define MPV_INCREMENT_LENGTH(entry) ((entry) & 0xf)
#define MPV_INCREMENT(entry) ((unsigned char)((entry) >> 2) >> 2)
#define MPV_INCREMENT_FLAGS(entry) ((entry) >> 10)
// values above 33 represent special codes
#define MPV_INCREMENT_STUFFING 0x22
#define MPV_INCREMENT_ESCAPE 0x23
#define MPV_INCREMENT_NONE 0x24 // invalid prefix
#define MPV_ESCAPE_INCREMENT 33
// use the long table directly for values below 1 << LONG_BITS. otherwise use
// the value shifted right by SHORT_SHIFT to index the short table
#define MPV_INCREMENT_SHORT_SHIFT 6
#define MPV_INCREMENT_PEEK_BITS 12 // I or D pictures
#define MPV_INCREMENT_LONG_BITS 8
#define MPV_PREDICTED_INCREMENT_PEEK_BITS 11 // P or B pictures
#define MPV_PREDICTED_INCREMENT_LONG_BITS 7
// five bits identify every P-picture type because only the six-bit code starts
// with five zeros
#define MPV_PREDICTED_TYPE_BITS 5
#define MPV_BIDIRECTIONAL_TYPE_BITS 6
#define MPV_PATTERN_BITS 9
// escape marker for both run and level. their actual values follow in the
// bitstream
#define MPV_FIRST_CODE_ESCAPE 64
// motion codes use the same two-table lookup as increments
#define MPV_MOTION_PEEK_BITS 11
#define MPV_MOTION_LONG_BITS 7
#define MPV_MOTION_SHORT_SHIFT 6
#define MPV_MOTION_NONE 0x7f
// DC size in the high nibble and code length in the low nibble
#define MPV_DC_SIZE(entry) ((entry) >> 4)
#define MPV_DC_SIZE_LENGTH(entry) ((entry) & 0xf)
#define MPV_DC_INDEX_BITS 7
#define MPV_DC_PRECISE_INDEX_BITS 10
extern unsigned char *mpv_first_coefficient_codes;
extern unsigned char *mpv_coefficient_codes_11;
extern unsigned char *mpv_coefficient_codes_13;
extern unsigned char *mpv_coefficient_codes_14;
extern unsigned char *mpv_coefficient_codes_15;
extern unsigned char *mpv_coefficient_codes_16;
extern unsigned char *mpv_coefficient_codes_17;
extern unsigned char *mpv_dc_size_luminance;
extern unsigned char *mpv_dc_size_luminance_precise;
extern unsigned char *mpv_dc_size_chrominance;
extern unsigned char *mpv_dc_size_chrominance_precise;
extern short *mpv_coded_block_pattern;
extern short *mpv_motion_code_short;
extern short *mpv_motion_code_long;
extern short *mpv_intra_increment_short;
extern short *mpv_intra_increment_long;
extern short *mpv_predicted_increment_short;
extern short *mpv_predicted_increment_long;
extern short *mpv_predicted_type;
extern short *mpv_bidirectional_increment_short;
extern short *mpv_bidirectional_increment_long;
extern short *mpv_bidirectional_type;

#ifdef __cplusplus
}
#endif

#endif
