// camera controls and stick coordinates for the character in view
#ifndef GAME_PAD_CONTROL_H
#define GAME_PAD_CONTROL_H

struct Matrix;

#define PAD_CONTROL_NONE 0
#define PAD_CONTROL_RECENTRE 1 // holding the camera button
// right stick control ends when the left stick first leaves neutral,
// the player presses an enabled action or the camera toggle, or a camera
// script runs
#define PAD_CONTROL_STICK 2
// no input selects these stick modes. both suppress the left stick.
// only KEEP_ORBIT prevents camera/target.cpp from leaving foe view
#define PAD_CONTROL_STICK_ALT 3
#define PAD_CONTROL_KEEP_ORBIT 4
#define PAD_CONTROL_FOE 5 // holding foe_buttons
// ACTION_PAD_MOVE_ZOOM or ACTION_PAD_MOVE
#define PAD_CONTROL_MOVE 6

struct PadControl {
    int action; // PAD_CONTROL_ code
    int action_before; // action before the last transition
    int action_last; // previous step's action
    // set after leaving stick control and on reset
    int from_stick;
    // controller port, PAD_STAND_IN for simulated input or -1 after reset
    int pad;
    int unit; // character's unit index
    // target unit for PAD_CONTROL_FOE, or 0
    int foe;
    unsigned short action_steps; // steps since the last transition
    // steps left using the old view after a camera cut. this keeps movement
    // steady until the player releases the stick or turns it by 45 degrees
    unsigned short view_hold;
    unsigned short view_hold_angle; // stick angle at the cut
    struct Matrix *view; // transforms stick input
};

extern struct PadControl pad_control;
// toggle_buttons switches right stick control off and back on
extern unsigned char pad_control_toggle;
// a unit requested a camera script this step
extern int sequence_started;

inline bool pad_control_in_move(void)
{
    return (pad_control.action_last == pad_control.action ||
            pad_control.action_last == PAD_CONTROL_NONE) &&
           pad_control.action == PAD_CONTROL_MOVE;
}

void pad_control_reset(void);
// call after sampling the pads. suppress left stick input during right stick
// control and on the first step out of it. first-person mode can turn the
// character with the view
void pad_control_step(void);
// after updating units, release control on a camera script request or menu
// exit. this also ends Ryu's ACTION_PAD_MOVE_ZOOM or ACTION_PAD_MOVE.
// disabling Ryu during either move has the same effect
void player_pad_control_drop(void);
// return 0 if the player is not a character
int player_camera_action_enabled(void);

#endif
