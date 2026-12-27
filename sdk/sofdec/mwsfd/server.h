// server updates and synchronization with individual players
#ifndef SOFDEC_MWSFD_SERVER_H
#define SOFDEC_MWSFD_SERVER_H

#ifdef __cplusplus
extern "C" {
#endif

struct LSC_OBJ;
struct MwsfdHandle;

// the vertical blanks since set-up. nothing reads it
extern volatile int mwsfd_vsync_count;

// the procedures SVM runs. nothing reads their object

// move SFD's clocks on at each vertical blank. it returns 0
int MWSFSVR_VsyncThrdProc(void *object);
// the main callback runs the server when server_on_main is 1. otherwise the
// idle callback runs it. the inactive callback returns 0
//
// each pass decodes for active players and updates their state. return 0 if the
// library is busy or a pass is already running. otherwise return nonzero while
// any player has more to decode
int MWSFSVR_MainThrdProc(void *object);
int MWSFSVR_IdleThrdProc(void *object);

// set MwsfdLibrary's exec_lock and busy
void mwsfsvr_set_exec_lock(int value);
void mwsfsvr_set_busy(int busy);
// set MwsfdHandle's executing and decoding
void mwsfsvr_set_executing(struct MwsfdHandle *ply, int value);
void mwsfsvr_set_decoding(struct MwsfdHandle *ply, int value);
// wait for the idle thread to finish its pass, then wait up to ten vertical
// blanks for the server to finish running ply. ply may still be running on
// return. the server starts no player updates during the wait
void mwsfsvr_wait_idle(struct MwsfdHandle *ply);
// these do nothing. mwsfsvr_wait_idle calls the first two around its wait for
// the idle thread. the server calls the third for each player it moves on
void mwsfsvr_idle_enter(void);
void mwsfsvr_idle_leave(void);
void mwsfsvr_handle_hook(struct MwsfdHandle *ply);

// have ply play the files of its LSC as one movie while on is 1. at 0, the
// movie ends once the files queued are read. a ply not in use is reported
void mwPlyLinkStm(struct MwsfdHandle *ply, int on);
// set the flow limit of ply's LSC, where it has one
void mwsfd_set_flow_limit(struct MwsfdHandle *ply, int limit);
int mwsfsvr_lsc_failed(struct LSC_OBJ *lsc); // 1 for LSC_STAT_ERR, else 0

#ifdef __cplusplus
}
#endif

#endif
