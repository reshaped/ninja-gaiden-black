// the wheel cursor's moves, and the offset its wheel is drawn at

#include "input/pad.h"
#include "menu/level.h"
#include "menu/wheel_cursor.h"
#include "sound/play.h"

void wheel_cursor_input(WheelCursor *cursor, Pad *pad);
void wheel_cursor_advance(WheelCursor *cursor);

int WheelCursor::state()
{
    return motion_state;
}

int WheelCursor::current()
{
    return current_index;
}

void WheelCursor::set(int to)
{
    next_index = to;
    current_index = to;
}

int WheelCursor::next()
{
    return next_index;
}

void WheelCursor::set_last(int to)
{
    last_index = to;
}

int WheelCursor::last()
{
    return last_index;
}

// how far cursor's move has come, 0 to 1, along EASE_OUT_SQUARE
float wheel_cursor_eased(WheelCursor *cursor)
{
    float left = 1.0F - (float)cursor->elapsed / (float)cursor->length;
    return 1.0F - left * left;
}

void WheelCursorKept::set(int to)
{
    next_index = to;
    current_index = to;
    current_before = to;
}

void WheelCursor::clear()
{
    motion_state = WHEEL_REST;
    current_index = 0;
    last_index = 0;
    elapsed = 0;
    length = 0;
    from = 0.0F;
    next_index = 0;
    progress = 0.0F;
    distance = 0.0F;
}

void WheelCursor::update(Pad *pad)
{
    wheel_cursor_input(this, pad);
    if (motion_state != WHEEL_REST) {
        wheel_cursor_advance(this);
    }
}

float WheelCursor::offset()
{
    if (motion_state == WHEEL_HURRIED && next_index != current()) {
        return from - (float)current() + distance * progress;
    }
    return distance * progress;
}

// step from the destination index. a wrapping cursor can target -1 or one past
// the last row until wheel_cursor_advance wraps it at the end of the move.
// other cursors stop at the ends
int wheel_cursor_neighbour(WheelCursor *cursor, int step)
{
    if (cursor->wraps) {
        return cursor->next_index + step;
    }
    int index = cursor->next_index + step;
    index = index < 0 ? 0 : index;
    return cursor->last_index < index ? cursor->last_index : index;
}

void __stdcall wheel_cursor_move_from_current(WheelCursor *cursor,
                                              unsigned int steps, int to)
{
    bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    cursor->from = (float)cursor->current_index;
    cursor->next_index = to;
    cursor->elapsed = 0;
    cursor->length = steps;
    cursor->distance = (float)to - cursor->from;
}

// redirect the wheel to the requested index without finishing the current move
void __stdcall wheel_cursor_move_from_here(WheelCursor *cursor,
                                           unsigned int steps, int to)
{
    if (to != cursor->current()) {
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    }
    cursor->from =
        (float)cursor->current() + (float)(cursor->next() - cursor->current()) *
                                       wheel_cursor_eased(cursor);
    cursor->next_index = to;
    cursor->elapsed = 0;
    cursor->length = steps;
    cursor->distance = (float)to - cursor->from;
}

void wheel_cursor_input(WheelCursor *cursor, Pad *pad)
{
    switch (cursor->motion_state) {
    case WHEEL_REST:
        if ((pad->pressed & cursor->next_keys) &&
            (cursor->wraps || cursor->current() < cursor->last_index)) {
            cursor->motion_state = WHEEL_PRESSED;
            wheel_cursor_move_from_current(cursor, cursor->press_steps,
                                           wheel_cursor_neighbour(cursor, 1));
        } else if ((pad->pressed & cursor->previous_keys) &&
                   (cursor->wraps || cursor->current() > 0)) {
            cursor->motion_state = WHEEL_PRESSED;
            wheel_cursor_move_from_current(cursor, cursor->press_steps,
                                           wheel_cursor_neighbour(cursor, -1));
        }
        break;
    case WHEEL_ARRIVED:
        if ((pad->held & cursor->next_keys) &&
            (cursor->wraps || cursor->current() < cursor->last_index)) {
            cursor->motion_state = WHEEL_REPEATING;
            wheel_cursor_move_from_current(cursor, cursor->hold_steps,
                                           wheel_cursor_neighbour(cursor, 1));
        } else if ((pad->held & cursor->previous_keys) &&
                   (cursor->wraps || cursor->current() > 0)) {
            cursor->motion_state = WHEEL_REPEATING;
            wheel_cursor_move_from_current(cursor, cursor->hold_steps,
                                           wheel_cursor_neighbour(cursor, -1));
        } else {
            cursor->motion_state = WHEEL_REST;
        }
        break;
    case WHEEL_PRESSED:
        if ((pad->pressed & cursor->next_keys) && !cursor->wraps &&
            cursor->next_index < cursor->last_index) {
            cursor->motion_state = WHEEL_HURRIED;
            wheel_cursor_move_from_here(cursor, cursor->press_steps,
                                        wheel_cursor_neighbour(cursor, 1));
        } else if ((pad->pressed & cursor->previous_keys) && !cursor->wraps &&
                   cursor->next_index > 0) {
            cursor->motion_state = WHEEL_HURRIED;
            wheel_cursor_move_from_here(cursor, cursor->press_steps,
                                        wheel_cursor_neighbour(cursor, -1));
        }
        break;
    }
}

void wheel_cursor_advance(WheelCursor *cursor)
{
    if (++cursor->elapsed >= cursor->length) {
        if (cursor->next_index > cursor->last_index) {
            cursor->next_index = cursor->next_index - cursor->last_index - 1;
        } else if (cursor->next_index < 0) {
            cursor->next_index = cursor->last_index + cursor->next_index + 1;
        }
        cursor->current_index = cursor->next_index;
        cursor->motion_state = WHEEL_ARRIVED;
        cursor->elapsed = 0;
        cursor->length = 0;
        cursor->progress = 0.0F;
        cursor->distance = 0.0F;
        return;
    }
    if (cursor->motion_state == WHEEL_HURRIED) {
        if (cursor->next_index == cursor->current()) {
            cursor->progress =
                (float)cursor->elapsed / (float)cursor->length - 1.0F;
        } else {
            cursor->progress = wheel_cursor_eased(cursor);
        }
    } else if (cursor->motion_state == WHEEL_PRESSED) {
        cursor->progress = wheel_cursor_eased(cursor);
    } else {
        cursor->progress = (float)cursor->elapsed / (float)cursor->length;
    }
}

void WheelCursorKept::update(Pad *pad)
{
    current_before = current();
    WheelCursor::update(pad);
}
