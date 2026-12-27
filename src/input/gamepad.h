#ifndef INPUT_GAMEPAD_H
#define INPUT_GAMEPAD_H
#include <xinput.h>
#include "input/pad.h"

// motor timeout in steps since the last speed change
#define GAMEPAD_RUMBLE_STEPS 60

struct Gamepad {
    XINPUT_CAPABILITIES capabilities; // read on open
    // gamepads_poll reads raw input. pads_update rescales button pressures in
    // place to 0 through 255
    XINPUT_STATE state;
    // Header.dwStatus stays ERROR_IO_PENDING while XInput sends motor speeds
    XINPUT_FEEDBACK feedback;
    char pad_75[3];
    void *handle; // null if closed
    // gamepads_send_rumble stops both motors when this drops to zero
    unsigned int rumble_steps;
};

// indexed by port
extern Gamepad gamepads[PAD_PORTS];

// each port uses bit 1 << port
extern unsigned int gamepads_connected; // open gamepads
// changes since the last poll. reinsertion sets the port bit in both
// gamepads_inserted and gamepads_removed. gamepads_open counts all open
// gamepads as insertions
extern unsigned long gamepads_inserted;
extern unsigned long gamepads_removed;

inline bool gamepad_takes_rumble(const Gamepad *gamepad)
{
    return gamepad->handle &&
           (gamepad->capabilities.SubType == XINPUT_DEVSUBTYPE_GC_GAMEPAD ||
            gamepad->capabilities.SubType == XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT);
}

#define PAD_KIND_NONE 0
#define PAD_KIND_OTHER (-1) // unsupported subtype

// return the XInput subtype for a supported controller, PAD_KIND_NONE for a
// disconnected port or PAD_KIND_OTHER for an unsupported subtype
inline int player_pad_kind(void)
{
    int kind = PAD_KIND_NONE;
    if (gamepads_connected & (1 << player_pads[0])) {
        kind = PAD_KIND_OTHER;
        const Gamepad *pad = &gamepads[player_pads[0]];
        // @hack spelling: assign kind in each case instead of copying
        // pad->capabilities.SubType once after gamepad_takes_rumble(pad)
        if (pad->handle) {
            switch (pad->capabilities.SubType) {
            case XINPUT_DEVSUBTYPE_GC_GAMEPAD:
                kind = XINPUT_DEVSUBTYPE_GC_GAMEPAD;
                break;
            case XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT:
                kind = XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT;
                break;
            }
        }
    }
    return kind;
}

// call once after XInitDevices to reset input and open connected gamepads
void gamepads_open(void);

// call these in order once per step

// handle disconnects and insertions before reading each open gamepad
void gamepads_poll(void);
// fill pads from the last poll
void pads_update(void);
// update the rumble timers and send motor speeds. if a write is pending on a
// port, defer that port until the next call
void gamepads_send_rumble(void);

// request zero speed on all supported gamepads
void gamepads_stop_rumble(void);

#endif
