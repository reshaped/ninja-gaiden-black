// the player set select: a wheel of the player sets, and the set picked
#ifndef MENU_PLAYER_SET_SELECT_H
#define MENU_PLAYER_SET_SELECT_H

#include "input/pad.h"
#include "menu/tween.h"
#include "menu/wheel_cursor.h"

#define PLAYER_SET_PRESS_STEPS 20 // of the wheel's move after a press
#define PLAYER_SET_HOLD_STEPS 15 // of its move while a key is held

struct PlayerSetSelect {
    // closed, with a wheel that wraps
    PlayerSetSelect()
        : wheel(PAD_WAY_RIGHT, PAD_WAY_LEFT, 1, PLAYER_SET_PRESS_STEPS,
                PLAYER_SET_HOLD_STEPS)
    {
    }

    WheelCursor wheel;
    // 1 from a pick until a back, or until the main menu or the difficulty
    // select opens. while it is set, a mission or a loaded game plays with
    // chosen
    unsigned char picked;
    unsigned char chosen; // the set picked, or PLAYER_SET_NONE
    char pad_3e[2];
    ScreenPhase phase;
    Tween ramp; // the screen's alpha, 0 to 1
};
extern PlayerSetSelect player_set_select;

#endif
