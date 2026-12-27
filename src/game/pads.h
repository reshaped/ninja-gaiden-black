#ifndef GAME_PADS_H
#define GAME_PADS_H
#include "character/input.h"
#include "input/pad.h"
#include "input/pad_queue.h"

// SystemSave.button_actions maps each button slot to an action, or 0 if unused
#define PAD_ACTION_NINPO 1
#define PAD_ACTION_WIND_RUN 2
#define PAD_ACTION_JUMP 3
#define PAD_ACTION_PROJECTILE 4
#define PAD_ACTION_ATTACK 5
#define PAD_ACTION_SPECIAL_ATTACK 6
#define PAD_ACTION_GUARD 7
#define PAD_ACTION_CAMERA 8 // camera, map and stats have no queue keys
#define PAD_ACTION_MAP 9 // toggle the map
#define PAD_ACTION_LEVEL_STATS 10 // toggle level statistics

// the queue records keys by action, independent of button assignments
#define PAD_KEY_SPECIAL_ATTACK 1
#define PAD_KEY_JUMP 2
#define PAD_KEY_GUARD 3
#define PAD_KEY_WIND_RUN 4
// keys 5 through 11 have no buttons. pad_key_withheld always blocks key 5
// on the player's pad, even after the initial lockout expires
#define PAD_KEY_WITHHELD 5
#define PAD_KEY_ATTACK 12
#define PAD_KEY_PROJECTILE 13
#define PAD_KEY_NINPO 14
#define PAD_KEYS_LOW 12 // keys 0 to 11, with 0 reserved for no key
#define PAD_KEYS_HIGH 3 // keys 12 to 14
#define PAD_HISTORY_STEPS 30
#define PAD_STICK_FULL 127 // maximum stick length
// inclusive thresholds for STICK_TILTED and STICK_PUSHED
#define PAD_STICK_TILTED 8
#define PAD_STICK_PUSHED 100

// PlayPad.pressed reserves two bits for button pairs
#define PLAY_PAD_A_AND_X 0x40000000
#define PLAY_PAD_B_AND_Y 0x80000000

// table index in the player's UNIT_TABLES section. one MashRate per difficulty
#define MASH_RATES_TABLE 3

struct MashRate {
    unsigned char most; // cap on PlayPad.mash
    unsigned char rise; // gain on an attack press
    // mash thresholds for the pushed and tilted bands in unit_mash_band
    unsigned char band_pushed;
    unsigned char band_tilted;
};

// stick history starts at index 0 with the current step
struct PlayPad {
    unsigned short stick_length; // 0 to PAD_STICK_FULL
    // one turn is 0x10000. up is 0 and left is 0x4000
    int stick_angle;
    int held;
    int held_before; // held on the previous step
    // new presses this step. a pair counts if both buttons went down within the
    // last two steps. for Ninpo, holding one and pressing the other also counts
    int pressed;
    int released; // buttons released this step
    // service one queue request per step. queue_restart takes priority over
    // drop_steps, then drop_step
    unsigned short drop_steps; // limit for pad_queue_drop, or 0 to skip
    unsigned char drop_step; // 1 for pad_queue_drop_step
    unsigned char queue_restart; // 1 to empty the queue
    unsigned char history_restart; // 1 to empty the history
    char pad_1d[3];
    unsigned char history_count; // valid samples in lengths and angles
    unsigned short lengths[PAD_HISTORY_STEPS];
    int angles[PAD_HISTORY_STEPS];
    // a pushed stick turned at least 135 degrees in one direction
    unsigned char swing;
    unsigned char swing_at; // history index where the swing was detected
    unsigned char push; // rapid push past the threshold in one step
    unsigned char push_at; // history index of the push
    int push_angle; // angle at the push
    // consecutive steps in the current STICK_ band
    unsigned short band_steps;
    // attacks, pushes and turns raise this gauge. it falls by one per step and
    // cannot exceed MashRate.most. without a MashRate it stays at zero
    unsigned short mash;
    struct PadQueue queue; // keys in press order
    // steps held, indexed by key or split across the two ranges. button pairs
    // only register presses, so their hold counts stay zero
    union {
        struct {
            unsigned short held_steps[PAD_KEYS_LOW];
            unsigned short held_steps_high[PAD_KEYS_HIGH];
        };
        unsigned short key_held_steps[PAD_KEYS_LOW + PAD_KEYS_HIGH];
    };
};

// enabled_high and buttons_high start at key 12
struct PadActions {
    char enabled_high[PAD_KEYS_HIGH];
    char enabled[PAD_KEYS_LOW];
    unsigned char camera_action_enabled;
    // key for pad slot i = PAD_KEYS_LOW + slots[i]
    unsigned short slots[4];
    int buttons_high[PAD_KEYS_HIGH];
    int buttons[PAD_KEYS_LOW];
    int toggle_buttons; // mask for pad_control_toggle
    unsigned int camera_action_buttons;
    int foe_buttons; // PAD_CONTROL_FOE, initially unbound
};

// indexed by controller port
extern struct PadActions pad_actions[PAD_PORTS];
extern struct PlayPad play_pads[PAD_PORTS];

inline int stick_band(unsigned short length)
{
    int band = STICK_REST;
    if (length >= PAD_STICK_PUSHED) {
        band = STICK_PUSHED;
    } else if (length >= PAD_STICK_TILTED) {
        band = STICK_TILTED;
    }
    return band;
}

// reset all pads and enable all actions. button assignments are a snapshot of
// system_save at initialization
void play_pads_init(void);
void play_pads_reset(void);
// clear input history without treating held buttons as new presses.
// this and pad_action_enable ignore ports outside 0 to 3
void play_pad_reset(int pad);
// return the button mask for a PAD_ACTION_, or 0 if unbound. button pairs use a
// single PLAY_PAD_ bit
unsigned int action_buttons(int action);
#define PAD_ACTIONS_ALL 11
// enable or disable one action from PAD_ACTION_NINPO through PAD_ACTION_CAMERA,
// or pass PAD_ACTIONS_ALL for the whole range
void pad_action_enable(int pad, int action, int enabled);

// play_task updates units after queuing keys and before applying requests

// sample the left stick and buttons and clear pending requests
void play_pads_read(void);
// record the stick and update gestures, band duration and mash
void play_pads_keep_history(void);
// queue presses and count held steps. ignore attacks, projectiles and Ninpo
// until the player is enabled. A and X bindings wait player_withhold_steps
// longer
void play_pads_queue_keys(void);
// apply queue and history requests from the unit updates
void play_pads_queue_requests(void);

#endif
