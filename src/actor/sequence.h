// actor scripts use a single loop slot. a nested loop replaces the outer loop
#ifndef ACTOR_SEQUENCE_H
#define ACTOR_SEQUENCE_H

enum SequenceState {
    SEQUENCE_RUNNING = 1,
    SEQUENCE_ENDED,
    SEQUENCE_STEPPING // executing commands
};

// sequence_step interprets codes with the high bit set. all other codes go to
// the handler
#define SEQUENCE_CONTROL 0x8000

enum SequenceControl {
    SEQUENCE_END = 0x8000, // unknown controls also stop execution
    // wait at least one step, even for a zero count
    SEQUENCE_WAIT = 0x8001,
    // run the body once plus count repeats
    SEQUENCE_LOOP = 0x8002,
    SEQUENCE_LOOP_END = 0x8003,
    SEQUENCE_MARK = 0x8004 // skip target
};

#define SEQUENCE_FOREVER 0xffff // unlimited repeats

// unknown handler results stop the sequence. BREAK and SKIP_TO_MARK require a
// matching control ahead. the search continues past SEQUENCE_END
enum SequenceResult {
    SEQUENCE_NEXT = 0,
    SEQUENCE_STOP,
    SEQUENCE_BREAK, // resume after SEQUENCE_LOOP_END
    SEQUENCE_SKIP_TO_MARK // resume after SEQUENCE_MARK
};

// control records consist of this header alone
struct SequenceOp {
    unsigned short code;
    // control count or number of 4-byte payload words
    unsigned short count;
};

struct Sequence {
    int state; // a SequenceState
    unsigned short wait; // steps remaining
    unsigned short repeats; // remaining repeats or SEQUENCE_FOREVER
    SequenceOp *loop; // first command in the loop, or null
    // returns a SequenceResult
    int (*handler)(void *arg, SequenceOp *op);
    void *arg;
    SequenceOp *start; // initial command, unused
    SequenceOp *at; // next command or null at end
};

// once the wait expires, run commands until the next wait or end. only a
// running sequence advances. return the resulting state
int sequence_step(Sequence *seq);

#endif
