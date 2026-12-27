// a cursor over a wheel of rows. a press turns the wheel a row, and a held key
// row after row, each over a count of steps
#ifndef MENU_WHEEL_CURSOR_H
#define MENU_WHEEL_CURSOR_H

struct Pad;

// a wheel cursor's motion_state
#define WHEEL_REST 0
#define WHEEL_ARRIVED 1 // a move has ended. a held key starts the next
#define WHEEL_PRESSED 2 // a press's move
#define WHEEL_REPEATING 3 // a held key's move
// a second press during WHEEL_PRESSED starts a new move from the current
// position. wrapping wheels ignore it
#define WHEEL_HURRIED 4

class WheelCursor
{
  public:
    // at rest on index 0. next_keys and previous_keys are PAD_ bits. with
    // wraps set, a move past either end goes round to the other. call set_last
    // before the first update
    WheelCursor(int next_keys, int previous_keys, unsigned char wraps,
                int press_steps, int hold_steps)
        : next_keys(next_keys), previous_keys(previous_keys), wraps(wraps),
          press_steps(press_steps), hold_steps(hold_steps),
          motion_state(WHEEL_REST), current_index(0), last_index(0), elapsed(0),
          length(0), from(0.0F), next_index(0), progress(0.0F), distance(0.0F)
    {
    }

    // put the cursor at rest on index 0, and make 0 the last index too
    virtual void clear();
    virtual int state(); // a WHEEL_ state
    virtual int current(); // the index the last move ended on
    // set both cursor indices immediately. a move in progress finishes at the
    // new index
    virtual void set(int to);
    // the index the cursor moves to, or current at rest. while it wraps round,
    // -1 or one past last
    virtual int next();
    // the wheel's turn from current, in rows, positive toward the next row
    virtual float offset();
    virtual void set_last(int to);
    virtual int last(); // the last index
    // start a move by pad's keys, and take a step of the move under way
    virtual void update(Pad *pad);

    int next_keys; // the PAD_ bits that move the cursor forward
    int previous_keys; // and those that move it back
    unsigned char wraps;
    char pad_d[3];
    int press_steps; // the steps of a press's move
    int hold_steps; // the steps of a held key's
    int motion_state; // a WHEEL_ state
    int current_index;
    int last_index;
    unsigned int elapsed; // the steps of the move taken
    unsigned int length; // the steps of the move, or 0 at rest
    float from; // where the move started, in rows from index 0
    int next_index; // what next returns
    // how far the move has come, 0 to 1. for a WHEEL_HURRIED move back to
    // current_index it goes from -1 to 0
    float progress;
    float distance; // next_index less from, in rows
};

// a wheel cursor that keeps the index it was on before each update
class WheelCursorKept : public WheelCursor
{
  public:
    WheelCursorKept(int next_keys, int previous_keys, unsigned char wraps,
                    int press_steps, int hold_steps)
        : WheelCursor(next_keys, previous_keys, wraps, press_steps, hold_steps)
    {
    }

    virtual void set(int to); // sets current_before too
    virtual void update(Pad *pad);

    int current_before; // current as the last update found it
};

#endif
