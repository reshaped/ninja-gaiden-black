// pad state after pads_update (input/gamepad.h)
#ifndef INPUT_PAD_H
#define INPUT_PAD_H

#define PAD_PORTS 4
#define PAD_ANY 4 // all four ports combined
#define PADS 5

// digital buttons use the same bits as XINPUT_GAMEPAD.wButtons
#define PAD_UP 0x1
#define PAD_DOWN 0x2
#define PAD_LEFT 0x4
#define PAD_RIGHT 0x8
#define PAD_START 0x10
#define PAD_BACK 0x20
#define PAD_LEFT_THUMB 0x40
#define PAD_RIGHT_THUMB 0x80
// analog buttons count as held at an XInput pressure of 0x20, triggers at 0x38
#define PAD_A 0x100
#define PAD_B 0x200
#define PAD_X 0x400
#define PAD_Y 0x800
#define PAD_BLACK 0x1000
#define PAD_WHITE 0x2000
#define PAD_LEFT_TRIGGER 0x4000
#define PAD_RIGHT_TRIGGER 0x8000
// each nonzero axis sets one direction bit
#define PAD_LEFT_STICK_UP 0x10000
#define PAD_LEFT_STICK_DOWN 0x20000
#define PAD_LEFT_STICK_LEFT 0x40000
#define PAD_LEFT_STICK_RIGHT 0x80000
#define PAD_RIGHT_STICK_UP 0x100000
#define PAD_RIGHT_STICK_DOWN 0x200000
#define PAD_RIGHT_STICK_LEFT 0x400000
#define PAD_RIGHT_STICK_RIGHT 0x800000
#define PAD_WAY_UP (PAD_UP | PAD_LEFT_STICK_UP)
#define PAD_WAY_DOWN (PAD_DOWN | PAD_LEFT_STICK_DOWN)
#define PAD_WAY_LEFT (PAD_LEFT | PAD_LEFT_STICK_LEFT)
#define PAD_WAY_RIGHT (PAD_RIGHT | PAD_LEFT_STICK_RIGHT)

#define PAD_ANALOG_BUTTONS 8

// indices into PadRepeat.wait and PadPress.steps_left. thumb clicks never
// repeat or appear in pressed_lately
#define PAD_INDEX_START 0
#define PAD_INDEX_BACK 1
#define PAD_INDEX_A 2
#define PAD_INDEX_B 3
#define PAD_INDEX_X 4
#define PAD_INDEX_Y 5
#define PAD_INDEX_BLACK 6
#define PAD_INDEX_WHITE 7
#define PAD_INDEX_LEFT_TRIGGER 8
#define PAD_INDEX_RIGHT_TRIGGER 9
#define PAD_INDEX_UP 10
#define PAD_INDEX_DOWN 11
#define PAD_INDEX_LEFT 12
#define PAD_INDEX_RIGHT 13
#define PAD_INDEX_LEFT_STICK_UP 14
#define PAD_INDEX_LEFT_STICK_DOWN 15
#define PAD_INDEX_LEFT_STICK_LEFT 16
#define PAD_INDEX_LEFT_STICK_RIGHT 17
#define PAD_INDEX_RIGHT_STICK_UP 18
#define PAD_INDEX_RIGHT_STICK_DOWN 19
#define PAD_INDEX_RIGHT_STICK_LEFT 20
#define PAD_INDEX_RIGHT_STICK_RIGHT 21
#define PAD_COUNTED_BUTTONS 22

// Pad.sticks ranges from -128 to 127 on each axis. up and right are positive.
// the dead zone reads as zero
#define PAD_LEFT_STICK_Y 0
#define PAD_LEFT_STICK_X 1
#define PAD_RIGHT_STICK_Y 2
#define PAD_RIGHT_STICK_X 3
#define PAD_AXES 4

// defaults in steps, set by gamepads_open
#define PAD_REPEAT_DELAY 30
#define PAD_REPEAT_PERIOD 5
#define PAD_PRESS_STEPS 12

// the initial press counts as a repeat. the next comes after delay steps, then
// every period steps
struct PadRepeat {
    // steps until the next repeat for each button
    unsigned char wait[PAD_COUNTED_BUTTONS];
    unsigned char delay;
    unsigned char period;
};

struct PadPress {
    // remaining steps per button, excluding this one
    unsigned char steps_left[PAD_COUNTED_BUTTONS];
    // set to discard earlier presses on the next update. pads_update clears it
    unsigned char clear;
    unsigned char steps; // includes the step of the press
};

// pads[PAD_ANY] combines each button mask across ports and leaves all other
// fields zero. a disconnected pad reports no held buttons and centered sticks
struct Pad {
    // masks of PAD_ bits
    int held;
    int held_before; // previous step
    int pressed; // newly held
    int released; // no longer held
    int repeated; // new press or repeat
    int pressed_lately; // pressed in the last press.steps updates
    // pressures from 0 to 255, in order from PAD_A to PAD_RIGHT_TRIGGER
    unsigned char analog[PAD_ANALOG_BUTTONS];
    unsigned char analog_before[PAD_ANALOG_BUTTONS];
    short sticks[PAD_AXES];
    short sticks_before[PAD_AXES];
    // XInput offsets before the dead zone. always zero
    short stick_offsets[PAD_AXES];
    char unk_40[8]; // unread
    struct PadRepeat repeat;
    struct PadPress press;
};

#ifdef __cplusplus
extern "C" {
#endif
extern struct Pad pads[PADS];
// [0] is the player's port. [1] is unused
extern unsigned char player_pads[2];
#ifdef __cplusplus
}

// true if the player holds any binding for action. a two-button binding
// requires both buttons
bool pad_action_held(int action);
#endif

#endif
