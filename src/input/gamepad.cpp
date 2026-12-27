#include <limits.h>
#include <string.h>
#include <winerror.h>
#include <xinput.h>
#include "input/gamepad.h"
#include "input/pad.h"
#include "input/gamepad/values.inc"
#include "math/float_word.h"

// PAD_ mask and PAD_INDEX_ for buttons that repeat
struct PadButton {
    unsigned int bit;
    int index;
};

// map XInput to PAD_ bits. a zero bit ends either table
struct PadDigitalBit {
    unsigned int mask; // in wButtons
    unsigned int bit;
};
struct PadAnalogBit {
    int index; // in bAnalogButtons or, for a direction, in Pad.sticks
    unsigned int bit;
};

void pad_repeats_update(Pad *pad);
void pad_presses_update(Pad *pad);

static inline void gamepad_stop_rumble(int port)
{
    if ((gamepads_connected & (1 << port)) &&
        gamepad_takes_rumble(&gamepads[port])) {
        gamepads[port].feedback.Rumble.wRightMotorSpeed = 0;
        gamepads[port].feedback.Rumble.wLeftMotorSpeed = 0;
        gamepads[port].rumble_steps = GAMEPAD_RUMBLE_STEPS;
    }
}

PadDigitalBit pad_digital_bits[9] = {
#include "input/gamepad/pad_digital_bits.inc"
};

// excludes triggers
PadAnalogBit pad_analog_bits[7] = {
#include "input/gamepad/pad_analog_bits.inc"
};

PadAnalogBit pad_trigger_bits[3] = {
#include "input/gamepad/pad_trigger_bits.inc"
};

// two entries per axis, positive then negative
PadAnalogBit pad_stick_bits[9] = {
#include "input/gamepad/pad_stick_bits.inc"
};

PadButton pad_button_bits[PAD_COUNTED_BUTTONS] = {
#include "input/gamepad/pad_button_bits.inc"
};

int unread_44ba08 = UNREAD_NUMBER;

unsigned long gamepads_inserted;
unsigned long gamepads_removed;
Gamepad gamepads[PAD_PORTS];
unsigned int gamepads_connected;

void gamepads_open(void)
{
    memset(gamepads, 0, sizeof(gamepads));
    memset(pads, 0, sizeof(pads));
    unsigned long connected = XGetDevices(XDEVICE_TYPE_GAMEPAD);
    for (int port = 0; port < PAD_PORTS; port++) {
        Pad *pad = &pads[port];
        // @hack redundant: memset already cleared the fields set to 0 here
        pad->repeated = 0;
        pad->repeat.delay = PAD_REPEAT_DELAY;
        pad->repeat.period = PAD_REPEAT_PERIOD;
        memset(pad->repeat.wait, 0, sizeof(pad->repeat.wait));
        pad->pressed_lately = 0;
        pad->press.clear = 0;
        pad->press.steps = PAD_PRESS_STEPS;
        memset(pad->press.steps_left, 0, sizeof(pad->press.steps_left));
        memset(pad->stick_offsets, 0, sizeof(pad->stick_offsets));
        unsigned long bit = 1 << port;
        if (connected & bit) {
            gamepads[port].handle =
                XInputOpen(XDEVICE_TYPE_GAMEPAD, port, XDEVICE_TOP_SLOT, NULL);
            if (!gamepads[port].handle) {
                connected &= ~bit;
            } else {
                XInputGetCapabilities(gamepads[port].handle,
                                      &gamepads[port].capabilities);
            }
        }
    }
    gamepads_connected = connected;
    gamepads_inserted = connected;
    gamepads_removed = 0;
}

void gamepads_poll(void)
{
    XGetDeviceChanges(XDEVICE_TYPE_GAMEPAD, &gamepads_inserted,
                      &gamepads_removed);
    unsigned int connected = 0;
    for (int port = 0; port < PAD_PORTS; port++) {
        unsigned int bit = 1 << port;
        if (gamepads_removed & bit) {
            if (gamepads[port].handle) {
                XInputClose(gamepads[port].handle);
            }
            gamepads[port].handle = NULL;
            if (gamepads_connected & bit) {
                pads[port].stick_offsets[PAD_LEFT_STICK_Y] = 0;
                pads[port].stick_offsets[PAD_LEFT_STICK_X] = 0;
                pads[port].stick_offsets[PAD_RIGHT_STICK_Y] = 0;
                pads[port].stick_offsets[PAD_RIGHT_STICK_X] = 0;
            }
        }
        if (gamepads_inserted & bit) {
            gamepads[port].handle =
                XInputOpen(XDEVICE_TYPE_GAMEPAD, port, XDEVICE_TOP_SLOT, NULL);
            if (gamepads[port].handle) {
                XInputGetCapabilities(gamepads[port].handle,
                                      &gamepads[port].capabilities);
            }
        }
        if (gamepads[port].handle) {
            connected |= bit;
            XInputGetState(gamepads[port].handle, &gamepads[port].state);
        }
    }
    gamepads_connected = connected;
}

// XInput pressures below PRESSURE_LOW count as 0. the rest are capped at
// PRESSURE_HIGH and scaled to 0 through 255
#define PRESSURE_LOW 0x20
#define PRESSURE_HIGH 0xdf
// 255.0 / (PRESSURE_HIGH - PRESSURE_LOW), to six places
#define PRESSURE_STRETCH 1.335079

// triggers count as held at TRIGGER_HELD after scaling (0x38 in XInput). other
// analog buttons use the raw PRESSURE_LOW threshold
#define TRIGGER_HELD 0x20

// XInput axis magnitudes at the edge of the dead zone and at full tilt
#define STICK_DEAD 0x3000
#define STICK_FULL 0x6fff
// 0x7fff / (STICK_FULL - STICK_DEAD), to six places
#define STICK_STRETCH 2.000061F

void pads_update(void)
{
    memset(&pads[PAD_ANY], 0, sizeof(pads[PAD_ANY]));
    for (int port = 0; port < PAD_PORTS; port++) {
        Pad *pad = &pads[port];
        Gamepad *gamepad = &gamepads[port];
        unsigned int bit = 1 << port;
        unsigned int previous;
        // @hack spelling: read both fields through Inputs. the local
        // reference named before aliases input.held
        struct Inputs {
            unsigned int held;
            unsigned int connected;
        };
        Inputs input;
        input.held = pad->held;
        const unsigned int &before = input.held;
        previous = before;
        input.connected = gamepads_connected;
        unsigned int held = 0;
        if (input.connected & bit) {
            for (PadDigitalBit *digital = pad_digital_bits; digital->bit != 0;
                 digital++) {
                if (digital->mask & gamepad->state.Gamepad.wButtons) {
                    held |= digital->bit;
                }
            }
            unsigned char *pressures = gamepad->state.Gamepad.bAnalogButtons;
            for (PadAnalogBit *analog = pad_analog_bits; analog->bit != 0;
                 analog++) {
                if (pressures[analog->index] < PRESSURE_LOW) {
                    pressures[analog->index] = 0;
                } else if (pressures[analog->index] > PRESSURE_HIGH) {
                    pressures[analog->index] = PRESSURE_HIGH;
                }
                if (pressures[analog->index] > 0) {
                    held |= analog->bit;
                    pressures[analog->index] -= PRESSURE_LOW;
                    pressures[analog->index] = (unsigned char)FLOAT_WORD(
                        (pressures[analog->index] * PRESSURE_STRETCH));
                }
            }
            for (PadAnalogBit *analog = pad_trigger_bits; analog->bit != 0;
                 analog++) {
                if (pressures[analog->index] < PRESSURE_LOW) {
                    pressures[analog->index] = 0;
                } else if (pressures[analog->index] > PRESSURE_HIGH) {
                    pressures[analog->index] = PRESSURE_HIGH;
                }
                if (pressures[analog->index] > 0) {
                    pressures[analog->index] -= PRESSURE_LOW;
                    pressures[analog->index] = (unsigned char)FLOAT_WORD(
                        (pressures[analog->index] * PRESSURE_STRETCH));
                }
                if (pressures[analog->index] >= TRIGGER_HELD) {
                    held |= analog->bit;
                }
            }
            for (int axis = 0; axis < PAD_AXES; axis++) {
                pad->sticks_before[axis] = pad->sticks[axis];
            }
            pad->sticks[PAD_LEFT_STICK_Y] = gamepad->state.Gamepad.sThumbLY;
            pad->sticks[PAD_LEFT_STICK_X] = gamepad->state.Gamepad.sThumbLX;
            pad->sticks[PAD_RIGHT_STICK_Y] = gamepad->state.Gamepad.sThumbRY;
            pad->sticks[PAD_RIGHT_STICK_X] = gamepad->state.Gamepad.sThumbRX;
            for (int axis = 0; axis < PAD_AXES; axis++) {
                short *stick = &pad->sticks[axis];
                if (*stick - pad->stick_offsets[axis] > SHRT_MAX) {
                    *stick = SHRT_MAX;
                } else if (*stick - pad->stick_offsets[axis] < -SHRT_MAX) {
                    *stick = -SHRT_MAX;
                } else {
                    *stick -= pad->stick_offsets[axis];
                }
                // @hack spelling: centred copies *stick instead of reading it
                // directly
                short centred = *stick;
                if (centred > -STICK_DEAD && centred < STICK_DEAD) {
                    *stick = 0;
                } else {
                    if (centred > STICK_FULL) {
                        *stick = STICK_FULL;
                    } else if (centred < -STICK_FULL) {
                        *stick = -STICK_FULL;
                    }
                    // @hack redundant: zero is inside the dead zone, so the
                    // remaining values are negative
                    if (*stick > 0) {
                        *stick -= STICK_DEAD;
                    } else if (*stick < 0) {
                        *stick += STICK_DEAD;
                    }
                }
                // the shift rounds down. just past STICK_DEAD an axis reads
                // -1 down or left, and still 0 up or right
                *stick = (short)(*stick * STICK_STRETCH) >> 8;
            }
            // @hack spelling: increment direction twice per iteration instead
            // of indexing direction[1] and advancing by two
            for (PadAnalogBit *direction = pad_stick_bits; direction->bit != 0;
                 direction++) {
                if (pad->sticks[direction->index] > 0) {
                    held |= direction->bit;
                }
                direction++;
                if (pad->sticks[direction->index] < 0) {
                    held |= direction->bit;
                }
            }
            for (int i = 0; i < PAD_ANALOG_BUTTONS; i++) {
                pad->analog_before[i] = pad->analog[i];
                pad->analog[i] = pressures[i];
            }
        } else {
            for (int axis = 0; axis < PAD_AXES; axis++) {
                pad->sticks[axis] = 0;
                pad->sticks_before[axis] = 0;
            }
            for (int i = 0; i < PAD_ANALOG_BUTTONS; i++) {
                pad->analog[i] = 0;
                pad->analog_before[i] = 0;
            }
        }
        pad->held = held;
        pad->held_before = previous;
        pad->pressed = held & ~previous;
        pad->released = previous & ~held;
        // @hack redundant: pad_repeats_update clears repeated again
        pad->repeated = 0;
        pad_repeats_update(pad);
        pad_presses_update(pad);
        pads[PAD_ANY].held |= pad->held;
        pads[PAD_ANY].held_before |= pad->held_before;
        pads[PAD_ANY].pressed |= pad->pressed;
        pads[PAD_ANY].released |= pad->released;
        pads[PAD_ANY].repeated |= pad->repeated;
        pads[PAD_ANY].pressed_lately |= pad->pressed_lately;
    }
}

void gamepads_send_rumble(void)
{
    // @hack spelling: advance a separate pointer instead of indexing
    // gamepads[port]
    Gamepad *gamepad = gamepads;
    for (int port = 0; port < PAD_PORTS; port++, gamepad++) {
        if (gamepad->rumble_steps > 0) {
            gamepad->rumble_steps--;
            if (gamepad->rumble_steps == 0) {
                gamepad->feedback.Rumble.wRightMotorSpeed = 0;
                gamepad->feedback.Rumble.wLeftMotorSpeed = 0;
            }
        }
        if (gamepad->handle &&
            gamepad->feedback.Header.dwStatus != ERROR_IO_PENDING) {
            gamepad->feedback.Header.dwStatus = 0;
            XInputSetState(gamepad->handle, &gamepad->feedback);
        }
    }
}

void gamepads_stop_rumble(void)
{
    gamepad_stop_rumble(0);
    gamepad_stop_rumble(1);
    gamepad_stop_rumble(2);
    gamepad_stop_rumble(3);
}

void pad_repeats_update(Pad *pad)
{
    // @hack spelling: copy the pad pointer for the repeat loop
    Pad *copy = pad;
    copy->repeated = 0;
    unsigned char *waits = copy->repeat.wait;
    // @hack spelling: test the button count at the end of the repeat loop
    int i = 0;
    do {
        if (!(copy->held & pad_button_bits[i].bit)) {
            waits[pad_button_bits[i].index] = copy->repeat.delay;
        } else if (copy->pressed & pad_button_bits[i].bit) {
            waits[pad_button_bits[i].index] = copy->repeat.delay;
            copy->repeated |= pad_button_bits[i].bit;
        } else {
            if (waits[pad_button_bits[i].index] > 0) {
                waits[pad_button_bits[i].index]--;
            }
            if (waits[pad_button_bits[i].index] == 0) {
                copy->repeated |= pad_button_bits[i].bit;
                waits[pad_button_bits[i].index] = copy->repeat.period;
            }
        }
        i++;
    } while (i < PAD_COUNTED_BUTTONS);
}

void pad_presses_update(Pad *pad)
{
    pad->pressed_lately = 0;
    if (pad->press.clear) {
        for (int button = 0; button < PAD_COUNTED_BUTTONS; button++) {
            pad->press.steps_left[button] = 0;
        }
    }
    pad->press.clear = 0;
    // @hack spelling: test the button count after updating pressed_lately
    int i = 0;
    do {
        if (pad->pressed & pad_button_bits[i].bit) {
            pad->press.steps_left[pad_button_bits[i].index] = pad->press.steps;
        }
        if (pad->press.steps_left[pad_button_bits[i].index] != 0) {
            pad->press.steps_left[pad_button_bits[i].index]--;
            pad->pressed_lately |= pad_button_bits[i].bit;
        }
        i++;
    } while (i < PAD_COUNTED_BUTTONS);
}
