#include "actor/sequence.h"

void sequence_loop_end(Sequence *seq);
void sequence_skip_past(Sequence *seq, int code);

static inline bool sequence_op_is_control(const SequenceOp *op)
{
    return (op->code & SEQUENCE_CONTROL) != 0;
}

// each payload word occupies one SequenceOp. controls have no payload
static inline SequenceOp *sequence_item_after(SequenceOp *op)
{
    return op + 1 + op->count;
}

int sequence_step(Sequence *seq)
{
    if (seq->state != SEQUENCE_RUNNING) {
        return seq->state;
    }
    // @hack redundant: entering SEQUENCE_STEPPING after the wait would avoid
    // restoring SEQUENCE_RUNNING on every waiting step
    seq->state = SEQUENCE_STEPPING;
    if (seq->wait > 0) {
        seq->wait--;
    }
    if (seq->wait != 0) {
        seq->state = SEQUENCE_RUNNING;
    } else {
        while (seq->state == SEQUENCE_STEPPING) {
            SequenceOp *op = seq->at;
            if (sequence_op_is_control(op)) {
                switch (op->code) {
                case SEQUENCE_WAIT:
                    seq->wait = op->count;
                    seq->at = op + 1;
                    seq->state = SEQUENCE_RUNNING;
                    break;
                case SEQUENCE_LOOP:
                    seq->repeats = op->count;
                    seq->at = op + 1;
                    seq->loop = seq->at;
                    break;
                case SEQUENCE_LOOP_END:
                    sequence_loop_end(seq);
                    break;
                case SEQUENCE_MARK:
                    seq->at = op + 1;
                    break;
                // @hack redundant: identical to the default case
                case SEQUENCE_END:
                    seq->at = 0;
                    seq->state = SEQUENCE_ENDED;
                    break;
                default:
                    seq->at = 0;
                    seq->state = SEQUENCE_ENDED;
                    break;
                }
            } else {
                switch (seq->handler(seq->arg, op)) {
                // @hack redundant: identical to the default case
                case -1:
                    seq->at = 0;
                    seq->state = SEQUENCE_ENDED;
                    break;
                case SEQUENCE_NEXT:
                    // @hack spelling: reload seq->at after the handler instead
                    // of reusing op
                    seq->at = sequence_item_after(seq->at);
                    break;
                case SEQUENCE_BREAK:
                    sequence_skip_past(seq, SEQUENCE_LOOP_END);
                    seq->repeats = 0;
                    seq->loop = 0;
                    break;
                case SEQUENCE_SKIP_TO_MARK:
                    sequence_skip_past(seq, SEQUENCE_MARK);
                    break;
                default:
                    seq->at = 0;
                    seq->state = SEQUENCE_ENDED;
                    break;
                }
            }
        }
    }
    return seq->state;
}

// requires seq->at to point to SEQUENCE_LOOP_END
void sequence_loop_end(Sequence *seq)
{
    if (seq->repeats != 0) {
        if (seq->repeats != SEQUENCE_FOREVER) {
            seq->repeats--;
        }
        seq->at = seq->loop;
    } else {
        seq->loop = 0;
        seq->at++;
    }
}

// scan forward from the following command, skipping payload words
void sequence_skip_past(Sequence *seq, int code)
{
    bool control = sequence_op_is_control(seq->at);
    do {
        if (control) {
            seq->at++;
        } else {
            seq->at = sequence_item_after(seq->at);
        }
        control = sequence_op_is_control(seq->at);
    } while (!control || seq->at->code != code);
    seq->at++;
}
