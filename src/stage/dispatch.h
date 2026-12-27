// dispatch active stages by ID. handlers share a StageMessage carrying the
// current call, per-stage counters and signals
#ifndef STAGE_DISPATCH_H
#define STAGE_DISPATCH_H
#include "file/rows.h"
#include "stage/ids.h"

struct ModelFile;
struct Stage;

// STAGE_IDS rounded up to a multiple of 4
#define STAGE_RUN_IDS ((STAGE_IDS + 3) / 4 * 4)
#define STAGE_SIGNALS 10

// events delivered to stage handlers
enum StageCall {
    STAGE_RESET, // asked of every id once, as the dispatch's task starts
    // before update if no stage with this ID ran STAGE_STEP last time
    STAGE_ENTER,
    // a stage still in use gets STAGE_LEAVE if its ID ran STAGE_STEP last time
    // but skipped this step. unloading alone skips STAGE_LEAVE
    STAGE_LEAVE,
    STAGE_UPDATE, // each step, before any stage's blocks step
    STAGE_STEP, // each step, after every stage's blocks
    STAGE_AFTER_STEP, // each step, after every stage's step
    STAGE_DRAW, // each frame, after every stage's blocks are queued
    STAGE_LOADED, // as one of the id's files is loaded
    STAGE_START, // as a stage is built
    STAGE_END, // as a stage, or one of the id's files, is unloaded
    STAGE_NO_CALL = 0xb
};

// a signal, known by a stage's id and a key
struct StageSignal {
    short id; // stage_id_count() while the signal is free
    short key;
    // the steps since it was raised. steps with the world paused don't count
    int steps;
    int raised; // scene_clock as it was raised
};

// what every handler is handed. outside a call, id is stage_id_count() and
// index STAGE_NONE
struct StageMessage {
    unsigned short id;
    // the index in stages, or STAGE_NONE for reset, loaded and released
    unsigned short index;
    StageCall call;
    // completed callbacks per ID. reset before each update and step pass
    unsigned char runs[STAGE_RUN_IDS];
    // zero-based count per ID. the first update advances -1 to 0. pausing
    // freezes the count. STAGE_LEAVE resets it to -1, but unloading alone
    // preserves it across rebuilds. free slots also reset ID 0
    int steps[STAGE_IDS];
    unsigned char runs_before[STAGE_RUN_IDS]; // runs of the step before
    StageSignal signals[STAGE_SIGNALS];
};

// dispatch ignores handler results. file handlers receive
// MODEL_FILE_STAGE_HANDLED files
typedef int (*StageIdHandler)(StageMessage *message);
typedef int (*StageHandler)(Stage *stage, StageMessage *message);
typedef int (*StageFileHandler)(ModelFile *file, StageMessage *message);

// one id's handler for each call. a null one becomes one that does nothing
struct StageHandlers {
    StageIdHandler reset;
    StageHandler enter;
    StageIdHandler leave;
    StageHandler update;
    StageHandler step;
    StageIdHandler after_step;
    StageHandler draw;
    StageFileHandler loaded;
    StageHandler start;
    StageHandler end;
    StageFileHandler released; // its message's call is STAGE_END too
};

extern StageMessage stage_message;

// the data file can add IDs beyond STAGE_IDS. dispatch iterates over the
// full count even though those IDs overrun StageMessage.steps and the handler
// table
inline unsigned int stage_id_count(void)
{
    return stage_rows_added() + STAGE_IDS;
}

// the dispatch's task. it resets the dispatch and the scroll slots, then makes
// each step's calls. it never returns
void stage_dispatch_task(void);
// queue the blocks of every stage in use, then draw each stage
void stage_dispatch_draw(void);

// the next four do nothing for an id of stage_id_count() or more

// call id's loaded handler for file
void stage_dispatch_loaded(ModelFile *file, unsigned short id);
// call id's start handler for stage, then start its blocks. its pieces take
// their shadow receivers
void stage_dispatch_start(Stage *stage, unsigned short id);
// stop the blocks, run the end handler and release the piece shadow receivers
void stage_dispatch_end(Stage *stage, unsigned short id);
// call id's released handler for file, before file goes
void stage_dispatch_released(ModelFile *file, unsigned short id);

// raise the signal of id and key. one that is up already keeps its steps. it
// returns 1, or 0 when the signal isn't up and none is free
int stage_signal_raise(short id, short key);
// free the signal of id and key. it returns 1, or 0 when it wasn't up
int stage_signal_clear(short id, short key);
// free every signal whose id no stage in use has. it returns how many
int stage_signals_clear_unloaded(void);
// return the signal of id and key, or null when it isn't up
StageSignal *stage_signal_find(short id, short key);

#endif
