// shared MWSFD player table, allocator, server settings, hooks and locks
#ifndef SOFDEC_MWSFD_LIBRARY_H
#define SOFDEC_MWSFD_LIBRARY_H

#include "adx/svm.h"
#include "sofdec/mwsfd/handle.h"

#ifdef __cplusplus
extern "C" {
#endif

// the values of MwsfdLibrary.error_code. each names what failed
#define MWSFD_ERR_NO_HANDLE (-11) // every player is in use
#define MWSFD_ERR_UNUSED_HANDLE (-12) // a null player, or one not in use
#define MWSFD_ERR_GSC_INIT (-101) // adx_gsc_init
#define MWSFD_ERR_GSC_OPEN (-102) // MWSTM_ReqStart
// the calls of SFD's that failed
#define MWSFD_ERR_INIT (-301)
#define MWSFD_ERR_ERROR_FN (-303)
#define MWSFD_ERR_CREATE (-305)
#define MWSFD_ERR_DESTROY (-306)
#define MWSFD_ERR_START (-307)
#define MWSFD_ERR_STOP (-308)
#define MWSFD_ERR_TIME (-309)
#define MWSFD_ERR_PAUSE (-310)
#define MWSFD_ERR_STANDBY (-311)
#define MWSFD_ERR_SUPPLY (-312)

typedef void *(*MwsfdMallocFunc)(void *object, int size);
typedef void (*MwsfdFreeFunc)(void *object, void *block);
typedef void (*MwsfsvrCallback)(void *object);

// what mwPlyInitSfdFx was given
typedef struct MwsfsvrParam {
    float vhz; // the vertical blanks a second
    // a picture is shown vsyncs * latency blanks late
    int vsyncs;
    int latency; // supplied latency minus 2, with a minimum of 0
    // 1 runs the server from SVM_SVTYPE_MAIN, and 0 from SVM_SVTYPE_MWIDLE
    int server_on_main;
} MwsfsvrParam;

typedef struct MwsfdLibrary {
    int unk_0;
    MwsfsvrParam prm;
    int unk_14[4];
    // 1 while mwsfsvr_wait_idle waits. the server then takes up no player
    int waiting;
    // allocator callbacks for players without work buffers. both remain unset,
    // so mwPlyCreateSofdec rejects such players
    MwsfdMallocFunc malloc_func;
    MwsfdFreeFunc free_func;
    void *malloc_object;
    int unk_34;
    int picture_user_data; // 1 has SFD keep the pictures' user data
    // 1 would have mwPlyPause wait for the server where the movie's audio
    // plays. it is always 0
    int pause_waits;
    // the server's hooks, each null: before it runs the players, after, and
    // once it has nothing left to do
    MwsfsvrCallback before_func;
    void *before_object;
    MwsfsvrCallback after_func;
    void *after_object;
    MwsfsvrCallback idle_func;
    void *idle_object;
    int exec_lock; // held while the server runs the players
    int vsync_lock; // held while SFD_VbIn runs
    int unk_60[2];
    int error_code; // an MWSFD_ERR_, or 0. nothing reads it
    MwsfdHandle handles[MWSFD_HANDLES];
    int busy; // 1 has the server run no player
} MwsfdLibrary;

// mwPlyInitSfdFx sets this to 1 even if SFD initialization fails. the server
// skips player updates while it is 0
extern int mwsfd_sfd_ready;

MwsfdLibrary *mwsfd_get_library(void);
int mwsfd_picture_user_data_enabled(void); // MwsfdLibrary.picture_user_data
int mwsfd_pause_waits(void); // MwsfdLibrary.pause_waits

// set MwsfdLibrary.error_code to an MWSFD_ERR_
void mwsfd_set_error_code(int code);
// SFD's error function, with ply as its object, or null for an error of no
// player. it reports what the code means
void mwsfd_sfd_error(MwsfdHandle *ply, int code);
// report an error through SVM_CallErr1, formatted as printf does it. the text
// must stay under 256 characters, and SVM cuts it to 127
void mwsfd_error(const char *format, ...);

// set SVM up, which the calls below need
void mwsfd_svr_init(void);
// register proc and object with SVM. id selects the SVM_SVTYPE_VSYNC slot. SVM
// picks the SVM_SVTYPE_MWIDLE and SVM_SVTYPE_MAIN slots
void mwsfd_svr_set_vsync_proc(int id, SvmServerFunc proc, void *object,
                              const char *name);
void mwsfd_svr_set_idle_proc(SvmServerFunc proc, void *object,
                             const char *name);
void mwsfd_svr_set_main_proc(SvmServerFunc proc, void *object,
                             const char *name);
// wait for the idle thread to end its pass of its servers
void mwsfd_svr_goto_idle_border(void);

#ifdef __cplusplus
}
#endif

#endif
