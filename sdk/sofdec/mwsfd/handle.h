// internal Sofdec player state and operations
#ifndef SOFDEC_MWSFD_HANDLE_H
#define SOFDEC_MWSFD_HANDLE_H
#include <cri_adxt.h>
#include <cri_lsc.h>
#include <cri_mwsfd.h>
#include <sj.h>

#include "sofdec/mwsfd/sound.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ADXSTM_OBJ;
struct SfdHandle;
struct SfxHandle;

#define MWSFD_HANDLES 8 // the players in use at once
#define MWSFD_HEADERS 8 // the movies of a linked run a player remembers
#define MWSFD_ALLOCS 32 // the blocks a player can hold

// the format of a picture, which SFX is told
typedef struct MwsfdPictureFormat {
    int pstruct; // SFD_TOP_FIELD, SFD_BOTTOM_FIELD or SFD_FRAME_PICTURE
    int chroma_format; // MPEG-2's, 1 to 3
    int progressive;
    int unk_c; // for SfxFrame.unk_6c
    int unk_10; // for SfxFrame.unk_70
    int chromapos[2]; // each 0 or 1
    int unk_1c; // set to 0. nothing reads it
} MwsfdPictureFormat;

// what a movie's Sofdec header says of its video
typedef struct MwsfdMovieHeader {
    int used;
    int movie; // from 0. nothing reads it
    // 1 selects SFX_TABLE_USER in SFX_COMPO_OPAQUE mode. a picture's SUDPS
    // block takes precedence
    int user_table;
    int max_frames; // or -1 for none. nothing reads it
    int compo_mode; // an SFX_COMPO_
} MwsfdMovieHeader;

// SFD stores picture user data in blocks. reserve at least
// MwsfdCrePrm.nfrm_pool_wk + SFD_USER_DATA_EXTRA_BLOCKS blocks
typedef struct MwsfdUserDataBuffer {
    unsigned char *data;
    int size;
    int block_size;
    int unk_c;
    int unk_10;
    int unk_14;
} MwsfdUserDataBuffer;

typedef struct MwsfdSubtitleState {
    int channel;
    int time_offset; // added to the subtitles' times. always 0
    unsigned char *last; // the subtitle last handed out, or null
} MwsfdSubtitleState;

typedef struct MwsfdHandle {
    int used;
    int stat; // an MWE_PLY_STAT_
    MwsfdCrePrm cprm;
    int unk_38; // set to 1. nothing reads it
    // null while SFD_Stop runs on the handle. it stays null where that fails in
    // MWSFCRE_ResetSfdHn
    struct SfdHandle *sfd;
    struct ADXSTM_OBJ *stm; // reads the movie's file into sj
    ADX_TALK *adxt; // plays the audio, or null for a player without any
    LSC_OBJ *lsc; // reads a queue of files through stm. nothing starts it
    int compo_mode; // an SFX_COMPO_
    // composition mode of the last conversion. SFX_COMPO_AUTO reads the mode
    // from the movie header
    int compo_mode_now;
    // always 1. at 0, mwPlyGetCurFrm would skip a due frame if the next frame
    // were also ready
    int no_frame_skip;
    int read_size; // the read ring's bytes. nothing reads it
    int waiting; // 1 while mwsfsvr_wait_idle waits. nothing reads it
    int executing; // 1 while the server runs the player
    int decoding; // 1 while it runs the player's sfd. nothing reads it
    int stat_ran; // 0 where the server found it stopped. nothing reads it
    int unk_6c; // set to 1. nothing reads it
    char linked; // 1 while mwPlyLinkStm joins its files
    char link_ended; // 1 from unlinking until SFD's supply is ended
    char paused;
    // set to 0. nothing reads these two
    char unk_73;
    int unk_74;
    SfdFrameInfo *frame; // SFD's, for the frame last handed out
    // counts since mwPlyStartFname. frames_got exceeds frames_released while a
    // frame is out. releasing it makes the counts equal
    int frames_got;
    int frames_released;
    int frames_skipped; // nothing reads it
    MwsfdPictureFormat format; // that of the frame last handed out
    struct SfxHandle *sfx;
    unsigned char *sfx_work;
    int sfx_work_size;
    int headers_seen; // since mwPlyStartFname, including rejections
    int last_movie; // that of the frame last handed out. nothing reads it
    int header_next; // the entry of headers to fill next
    // look up movie n at headers[n % MWSFD_HEADERS]. a rejected header counts
    // toward the movie number but takes no slot. each rejection shifts
    // subsequent lookups one slot ahead
    MwsfdMovieHeader headers[MWSFD_HEADERS];
    MwsfdUserDataBuffer own_user_buffer;
    // always points to own_user_buffer. SFD stores picture user data there but
    // mwPlyGetCurFrm returns none from that buffer
    MwsfdUserDataBuffer *user_buffer;
    // SFD ring for SFX data and subtitles. only SFX_COMPO_AUTO and
    // SFX_COMPO_UPPER_HALF use it
    SJ_OBJ *addinf_sj;
    unsigned char *addinf_buffer;
    int addinf_size;
    // always null, so the player reads the additional information in place. a
    // separate copy would let it empty the ring
    unsigned char *addinf_copy;
    int unk_18c;
    // movie number of the last frame handed out, or -1. a frame from a later
    // movie triggers a fresh read of the additional information
    int addinf_movie;
    int addinf_read; // nothing reads it
    // the information, once it is found. its data is null until then
    SJCK additional_info;
    int unk_1a0;
    char *file_name;
    int file_name_size;
    int stream_pending; // 1 until the server starts stm on file_name
    // the part of the file to read, as MWSTM_SetFileRange takes it. it is
    // always the whole file
    void *file_directory;
    int file_offset;
    int file_sectors;
    SJ_OBJ *supply_sj; // what SFD reads: sj, or null before the first movie
    SJ_OBJ *sj; // a ring over sj_buffer
    unsigned char *sj_buffer;
    int sj_size;
    int sj_extra; // the bytes past sj_size, which a read may run into
    // supply parameters for any supply_sj other than sj or memory_sj. this
    // build uses no other input
    int supply_kind;
    unsigned char *supply_data;
    int supply_size;
    int supply_extra;
    SJ_OBJ *memory_sj; // for a movie in memory, which nothing plays
    unsigned char *memory_data;
    int memory_size;
    unsigned char *work; // or null for MwsfdLibrary's allocator
    unsigned int work_size;
    unsigned char *work_next;
    unsigned int work_used;
    int unk_1fc;
    int alloc_count;
    // the blocks it holds, from work or from the allocator
    void *allocs[MWSFD_ALLOCS];
    MwsfdSound sounds[MWSFD_SOUNDS];
    MwsfdSubtitleState subtitle;
    // 1 once mwPlyGetCurFrm or mwPlyRelCurFrm has run since mwPlyStartFname
    int frame_api;
} MwsfdHandle;

// return 1 for a player in use, and 0 for a null or free one
int mwsfd_handle_used(MwsfdHandle *ply);

// ply must not be null for the calls below, unless one says otherwise

// set a condition of ply's SFD handle, and return what SFD_SetCond does. a null
// ply, or one whose sfd is null, sets it for the library and for every SFD
// handle in use
int mwsfd_set_cond(MwsfdHandle *ply, int id, int value);
// have ply's stream start a read whenever the ring holds fewer than buffer_min
// bytes, for up to read_max bytes. buffer_min becomes its LSC's flow limit
// too
void mwsfd_set_read_limits(MwsfdHandle *ply, int buffer_min, int read_max);
// request a refill when the read ring drops below 80% full. allow a read up to
// the size of the ring
void mwsfd_set_default_read_limits(MwsfdHandle *ply);
// report movie time in seconds as *time / *unit. set these to 0 and 1 before
// playback or if SFD can't supply the time. report an unused player
void mwPlyGetTime(MwsfdHandle *ply, int *time, int *unit);
// start ply's SFD handle and return 0, or report and return MWSFD_ERR_START
int mwPlySfdStart(MwsfdHandle *ply);
// do nothing if ply has no SFD handle. otherwise call mwsfsvr_wait_idle, stop
// playback, sounds and file reads and request file closure. an SFD failure is
// reported and cleanup continues
void mwsfd_stop_playback(MwsfdHandle *ply);
// tell SFD that no more is coming once the whole file is read
void mwsfd_end_supply_at_eof(MwsfdHandle *ply);
// set the volume, as ADXT_SetOutVol takes it
void mwsfd_set_out_vol(MwsfdHandle *ply, int volume);
// does nothing. mwsfd_start_fname calls it with its own last two arguments
void mwsfd_start_fname_hook(MwsfdHandle *ply, const char *a, int b);

#ifdef __cplusplus
}
#endif

#endif
