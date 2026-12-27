#include "input/pad.h"
#include "save/system_save.h"

bool pad_action_held(int action)
{
    unsigned char port = player_pads[0];
    bool held = false;
    for (int slot = 0; slot < BUTTON_SLOTS; slot++) {
        if (action != system_save.button_actions[slot]) {
            continue;
        }
        switch (slot) {
        case A_SLOT:
            if (pads[port].held & PAD_A) {
                held = true;
            }
            break;
        case B_SLOT:
            if (pads[port].held & PAD_B) {
                held = true;
            }
            break;
        case X_SLOT:
            if (pads[port].held & PAD_X) {
                held = true;
            }
            break;
        case Y_SLOT:
            if (pads[port].held & PAD_Y) {
                held = true;
            }
            break;
        case BLACK_SLOT:
            if (pads[port].held & PAD_BLACK) {
                held = true;
            }
            break;
        case WHITE_SLOT:
            if (pads[port].held & PAD_WHITE) {
                held = true;
            }
            break;
        case LEFT_TRIGGER_SLOT:
            if (pads[port].held & PAD_LEFT_TRIGGER) {
                held = true;
            }
            break;
        case RIGHT_TRIGGER_SLOT:
            if (pads[port].held & PAD_RIGHT_TRIGGER) {
                held = true;
            }
            break;
        case A_X_SLOT:
            if ((pads[port].held & PAD_A) && (pads[port].held & PAD_X)) {
                held = true;
            }
            break;
        case B_Y_SLOT:
            if ((pads[port].held & PAD_B) && (pads[port].held & PAD_Y)) {
                held = true;
            }
            break;
        }
    }
    return held;
}
