#include <math.h>
#include "character/file.h"
#include "character/input.h"
#include "character/state.h"
#include "game/pads.h"
#include "input/pad.h"
#include "input/pad_queue.h"
#include "math/angle.h"
#include "math/float.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "unit/unit.h"

int pad_key_withheld(int pad, int key);
void pad_queue_advance(int pad);

// null if the player file has no mash table
static inline MashRate *player_mash_rates(void)
{
    void **tables = (void **)unit_section(&units[0], UNIT_TABLES);
    if (!tables) {
        return 0;
    }
    return (MashRate *)tables[MASH_RATES_TABLE];
}

static inline void pad_queue_restart(int pad)
{
    if (pad < 0 || pad >= PAD_PORTS) {
        return;
    }
    PadQueue *queue = &play_pads[pad].queue;
    queue->head = queue->tail;
    queue->events[queue->tail].key = 0;
    queue->events[queue->tail].steps = 1;
    queue->events[queue->tail].stick_length = 0;
    queue->events[queue->tail].stick_angle = 0;
}

static inline void pad_history_restart(int pad)
{
    if (pad < 0 || pad >= PAD_PORTS) {
        return;
    }
    play_pads[pad].history_count = 0;
}

// one PAD_ bit per slot, or a PLAY_PAD_ bit for a pair
unsigned int button_bits[BUTTON_SLOTS] = {
#include "game/pads/button_bits.inc"
};

struct PadActions pad_actions[PAD_PORTS];

// steps after the player is enabled during which attacks, projectiles and Ninpo
// bound to A or X stay ignored
int player_withhold_steps;

#define PLAYER_WITHHOLD_STEPS 13

void play_pads_init(void)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        pad_action_enable(i, PAD_ACTIONS_ALL, 1);
        PadActions *actions = &pad_actions[i];
        actions->slots[0] = 0;
        actions->slots[1] = 1;
        actions->slots[2] = 2;
        actions->buttons_high[PAD_KEY_ATTACK - PAD_KEYS_LOW] =
            action_buttons(PAD_ACTION_ATTACK);
        actions->buttons_high[PAD_KEY_PROJECTILE - PAD_KEYS_LOW] =
            action_buttons(PAD_ACTION_PROJECTILE);
        actions->buttons_high[PAD_KEY_NINPO - PAD_KEYS_LOW] =
            action_buttons(PAD_ACTION_NINPO);
        actions->buttons[PAD_KEY_SPECIAL_ATTACK] =
            action_buttons(PAD_ACTION_SPECIAL_ATTACK);
        actions->buttons[PAD_KEY_JUMP] = action_buttons(PAD_ACTION_JUMP);
        actions->buttons[PAD_KEY_GUARD] = action_buttons(PAD_ACTION_GUARD);
        actions->buttons[PAD_KEY_WIND_RUN] =
            action_buttons(PAD_ACTION_WIND_RUN);
        // @hack spelling: unroll the loop that clears keys 5 through 11
        actions->buttons[PAD_KEY_WITHHELD] = 0;
        actions->buttons[6] = 0;
        actions->buttons[7] = 0;
        actions->buttons[8] = 0;
        actions->buttons[9] = 0;
        actions->buttons[10] = 0;
        actions->buttons[11] = 0;
        actions->toggle_buttons = PAD_RIGHT_THUMB;
        actions->camera_action_buttons = action_buttons(PAD_ACTION_CAMERA);
        actions->foe_buttons = 0;
        play_pad_reset(i);
    }
    player_withhold_steps = PLAYER_WITHHOLD_STEPS;
}

void play_pads_reset(void)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        play_pad_reset(i);
    }
}

unsigned int action_buttons(int action)
{
    unsigned int buttons = 0;
    for (int i = 0; i < BUTTON_SLOTS; i++) {
        if (action == system_save.button_actions[i]) {
            buttons |= button_bits[i];
        }
    }
    return buttons;
}

void pad_action_enable(int pad, int action, int enabled)
{
    if (pad < 0 || pad >= PAD_PORTS) {
        return;
    }
    PadActions *actions = &pad_actions[pad];
    switch (action) {
    case PAD_ACTION_NINPO:
        actions->enabled_high[PAD_KEY_NINPO - PAD_KEYS_LOW] = enabled;
        break;
    case PAD_ACTION_WIND_RUN:
        actions->enabled[PAD_KEY_WIND_RUN] = enabled;
        break;
    case PAD_ACTION_JUMP:
        actions->enabled[PAD_KEY_JUMP] = enabled;
        break;
    case PAD_ACTION_PROJECTILE:
        actions->enabled_high[PAD_KEY_PROJECTILE - PAD_KEYS_LOW] = enabled;
        break;
    case PAD_ACTION_ATTACK:
        actions->enabled_high[PAD_KEY_ATTACK - PAD_KEYS_LOW] = enabled;
        break;
    case PAD_ACTION_SPECIAL_ATTACK:
        actions->enabled[PAD_KEY_SPECIAL_ATTACK] = enabled;
        break;
    case PAD_ACTION_GUARD:
        actions->enabled[PAD_KEY_GUARD] = enabled;
        break;
    case PAD_ACTION_CAMERA:
        actions->camera_action_enabled = enabled;
        break;
    case PAD_ACTIONS_ALL:
        for (int i = 0; i < PAD_KEYS_HIGH; i++) {
            actions->enabled_high[i] = enabled;
        }
        for (int i = 0; i < PAD_KEYS_LOW; i++) {
            actions->enabled[i] = enabled;
        }
        actions->camera_action_enabled = enabled;
        break;
    }
}

void play_pads_read(void)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        PlayPad *pad = &play_pads[i];
        float x = pads[i].sticks[PAD_LEFT_STICK_X];
        float y = pads[i].sticks[PAD_LEFT_STICK_Y];
        unsigned short length = float_to_int(sqrt(y * y + x * x));
        if (length > PAD_STICK_FULL) {
            length = PAD_STICK_FULL;
        }
        unsigned short angle;
        if (!length) {
            angle = 0;
        } else {
            angle = (int)(atan2(-x, y) * RADIANS_TO_ANGLE);
        }
        pad->stick_length = length;
        pad->stick_angle = angle;
        int recent = pad->pressed;
        pad->held_before = pad->held;
        pad->held = pads[i].held;
        pad->pressed = ~pad->held_before & pad->held;
        pad->released = ~pad->held & pad->held_before;
        // a pair can span two steps. Ninpo also accepts one button held
        // for any length of time before the other is pressed
        recent |= pad->pressed;
        if ((recent & PAD_A) && (recent & PAD_X)) {
            pad->pressed |= PLAY_PAD_A_AND_X;
        }
        if ((recent & PAD_B) && (recent & PAD_Y)) {
            pad->pressed |= PLAY_PAD_B_AND_Y;
        }
        PadActions *actions = &pad_actions[i];
        if (actions->buttons_high[PAD_KEY_NINPO - PAD_KEYS_LOW] ==
                PLAY_PAD_A_AND_X &&
            (((pad->held & PAD_A) && (pad->pressed & PAD_X)) ||
             ((pad->held & PAD_X) && (pad->pressed & PAD_A)))) {
            pad->pressed |= PLAY_PAD_A_AND_X;
        }
        if (actions->buttons_high[PAD_KEY_NINPO - PAD_KEYS_LOW] ==
                PLAY_PAD_B_AND_Y &&
            (((pad->held & PAD_B) && (pad->pressed & PAD_Y)) ||
             ((pad->held & PAD_Y) && (pad->pressed & PAD_B)))) {
            pad->pressed |= PLAY_PAD_B_AND_Y;
        }
        pad->drop_steps = 0;
        pad->drop_step = 0;
        pad->queue_restart = 0;
        pad->history_restart = 0;
    }
}

// oldest indices to test. each test also reads the next older sample at j + 1,
// which can fall outside history_count
#define SWING_OLDEST 22
#define PUSH_OLDEST 10
// minimum rotation in one direction
#define SWING_TURN (3 * ANGLE_TURN / 8)
// minimum increase in stick length in one step
#define PUSH_RISE 28
// adding an eighth turn centers the quadrants on the cardinal directions
#define QUARTER_BITS 0xc000

static inline void pad_mash_raise(PlayPad *pad, const MashRate *rate,
                                  int amount)
{
    pad->mash += amount;
    if (rate->most < pad->mash) {
        pad->mash = rate->most;
    }
}

void play_pads_keep_history(void)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        PlayPad *pad = &play_pads[i];
        for (int j = PAD_HISTORY_STEPS - 1; j > 0; j--) {
            pad->lengths[j] = pad->lengths[j - 1];
            pad->angles[j] = pad->angles[j - 1];
        }
        pad->lengths[0] = pad->stick_length;
        pad->angles[0] = pad->stick_angle;
        if (pad->history_count < PAD_HISTORY_STEPS) {
            pad->history_count++;
        }
        int count = pad->history_count;
        pad->swing = 0;
        pad->swing_at = 0;
        pad->push = 0;
        pad->push_at = 0;
        pad->push_angle = 0;
        int total = 0;
        for (int j = 0; j <= SWING_OLDEST; j++) {
            if (count <= j) {
                break;
            }
            if (pad->lengths[j] >= PAD_STICK_PUSHED &&
                pad->lengths[j + 1] >= PAD_STICK_PUSHED) {
                int turn = (short)(pad->angles[j] - pad->angles[j + 1]);
                if (total > 0 && turn >= 0 || total < 0 && turn <= 0) {
                    total += turn;
                } else {
                    total = turn;
                }
            } else {
                total = 0;
            }
            if (total >= SWING_TURN || total <= -SWING_TURN) {
                pad->swing = 1;
                pad->swing_at = j;
                break;
            }
        }
        for (int j = 0; j <= PUSH_OLDEST; j++) {
            if (count <= j) {
                break;
            }
            if (pad->lengths[j] >= PAD_STICK_PUSHED &&
                pad->lengths[j + 1] < PAD_STICK_PUSHED &&
                pad->lengths[j] - pad->lengths[j + 1] >= PUSH_RISE) {
                pad->push = 1;
                pad->push_at = j;
                pad->push_angle = pad->angles[j];
                break;
            }
        }
        if (stick_band(pad->stick_length) == stick_band(pad->lengths[1])) {
            count_step(&pad->band_steps);
        } else {
            pad->band_steps = 1;
        }
        if (pad->mash) {
            pad->mash--;
        }
        if ((pad_actions[i].buttons_high[PAD_KEY_ATTACK - PAD_KEYS_LOW] &
             pad->pressed) ||
            (pad_actions[i].buttons[PAD_KEY_SPECIAL_ATTACK] & pad->pressed)) {
            MashRate *rates = player_mash_rates();
            if (rates) {
                MashRate *rate = &rates[saved_game.difficulty];
                pad_mash_raise(pad, rate, rate->rise);
            }
        }
        if (pad->lengths[0] >= PAD_STICK_PUSHED &&
            pad->lengths[1] < PAD_STICK_PUSHED) {
            MashRate *rates = player_mash_rates();
            if (rates) {
                MashRate *rate = &rates[saved_game.difficulty];
                pad_mash_raise(pad, rate, rate->rise / 6);
            }
        }
        if (pad->lengths[0] >= PAD_STICK_TILTED &&
            pad->lengths[1] >= PAD_STICK_TILTED &&
            (((pad->angles[1] + ANGLE_TURN / 8) ^
              (pad->angles[0] + ANGLE_TURN / 8)) &
             QUARTER_BITS)) {
            MashRate *rates = player_mash_rates();
            if (rates) {
                MashRate *rate = &rates[saved_game.difficulty];
                pad_mash_raise(pad, rate, rate->rise >> 2);
            }
        }
    }
}

// @hack spelling: read play_pads[p] directly and test enabled separately
// for presses and holds
void play_pads_queue_keys(void)
{
    for (int p = 0; p < PAD_PORTS; p++) {
        PlayPad *pad = &play_pads[p];
        for (int key = 1; key < PAD_KEYS_LOW; key++) {
            if (!pad_key_withheld(p, key)) {
                if (pad_actions[p].enabled[key] &&
                    (play_pads[p].pressed & pad_actions[p].buttons[key])) {
                    PadQueue *queue = &pad->queue;
                    queue->events[queue->tail].key = key;
                    queue->events[queue->tail].stick_length = pad->stick_length;
                    queue->events[queue->tail].stick_angle = pad->stick_angle;
                    pad_queue_advance(p);
                }
                if (pad_actions[p].enabled[key] &&
                    (play_pads[p].held & pad_actions[p].buttons[key])) {
                    count_step(&pad->held_steps[key]);
                    continue;
                }
            }
            pad->held_steps[key] = 0;
        }
        for (int key = 0; key < PAD_KEYS_HIGH; key++) {
            if (!pad_key_withheld(p, key + PAD_KEYS_LOW)) {
                if (pad_actions[p].enabled_high[key] &&
                    (play_pads[p].pressed & pad_actions[p].buttons_high[key])) {
                    PadQueue *queue = &pad->queue;
                    queue->events[queue->tail].key = key + PAD_KEYS_LOW;
                    queue->events[queue->tail].stick_length = pad->stick_length;
                    queue->events[queue->tail].stick_angle = pad->stick_angle;
                    pad_queue_advance(p);
                }
                if (pad_actions[p].enabled_high[key] &&
                    (play_pads[p].held & pad_actions[p].buttons_high[key])) {
                    count_step(&pad->held_steps_high[key]);
                    continue;
                }
            }
            pad->held_steps_high[key] = 0;
        }
        // @hack spelling: inline the saturating increment from count_step
        if (pad->queue.events[pad->queue.tail].steps < 0xffff) {
            pad->queue.events[pad->queue.tail].steps++;
        }
    }
}

int pad_key_withheld(int pad, int key)
{
    int result = 0;
    CharacterState *state = &character_states[units[0].record];
    if (units[0].family != UNIT_CHARACTER || state->pad != pad) {
        return 0;
    }
    switch (key) {
    case PAD_KEY_SPECIAL_ATTACK:
    case PAD_KEY_ATTACK:
    case PAD_KEY_PROJECTILE:
    case PAD_KEY_NINPO:
        if (state->enabled) {
            if (player_withhold_steps <= state->enabled_steps) {
                break;
            }
            PadActions *actions = &pad_actions[pad];
            unsigned int buttons =
                key < PAD_KEYS_LOW ? actions->buttons[key]
                                   : actions->buttons_high[key - PAD_KEYS_LOW];
            if (!(buttons & (PAD_A | PAD_X))) {
                break;
            }
        }
        result = 1;
        break;
    case PAD_KEY_WITHHELD:
        result = 1;
        break;
    }
    return result;
}

// open a new event, discarding the oldest if the queue is full
void pad_queue_advance(int pad)
{
    if (pad < 0 || pad >= PAD_PORTS) {
        return;
    }
    PadQueue *queue = &play_pads[pad].queue;
    queue->tail++;
    if (queue->tail >= PAD_QUEUE_EVENTS) {
        queue->tail = 0;
    }
    if (queue->head == queue->tail) {
        queue->head++;
        if (queue->head >= PAD_QUEUE_EVENTS) {
            queue->head = 0;
        }
    }
    queue->events[queue->tail].key = 0;
    queue->events[queue->tail].steps = 0;
    queue->events[queue->tail].stick_length = 0;
    queue->events[queue->tail].stick_angle = 0;
}

void play_pads_queue_requests(void)
{
    for (int i = 0; i < PAD_PORTS; i++) {
        PlayPad *pad = &play_pads[i];
        if (pad->queue_restart) {
            pad_queue_restart(i);
        } else if (pad->drop_steps) {
            pad_queue_drop(i, pad->drop_steps);
        } else if (pad->drop_step) {
            pad_queue_drop_step(i);
        }
        if (pad->history_restart) {
            pad_history_restart(i);
        }
    }
}
