// the church's key puzzles: sequences of turns to enter on a wheel, each with a
// direction and the position to stop at

#include <stddef.h>
#include "game/boot.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/node_light.h"
#include "map/request.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "sound/play.h"
#include "stage/set/church.h"
#include "stage/stage.h"
#include "ui/text_box.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/church_keys/text.inc"

#define KEY_SEQUENCES 3
#define KEY_STEPS 4

// the keys that turn the wheel up a position, and those that turn it down
#define KEYS_LEFT (PAD_LEFT_TRIGGER | PAD_LEFT_STICK_LEFT)
#define KEYS_RIGHT (PAD_RIGHT_TRIGGER | PAD_LEFT_STICK_RIGHT)
// horizontal threshold for left and right input on the left stick
#define STICK_LEAN 80

#define WHEEL_POSITIONS 10
#define POSITION_ANGLE (ANGLE_TURN / WHEEL_POSITIONS)
#define TURN_STEPS 20 // from one position to the next

struct KeyWheel {
    int turn_angle; // added to key_wheel_angle at each step of a turn
    unsigned int turn_steps; // the steps left of the turn, 0 at rest
    int position; // 0 to WHEEL_POSITIONS - 1
    unsigned int entered; // the steps of the sequence entered so far
    int turned; // 1 once the wheel has turned since the last step entered
};
// a step of a sequence: turn the wheel until it stands at position
struct KeyStep {
    int direction; // KEYS_LEFT or KEYS_RIGHT
    int position;
};
// what has been entered for a step
struct EnteredKey {
    // cleared by a turn the wrong way or on past the step's position. the step
    // can't be entered then
    int valid;
    int position; // where the wheel stands, or stood as the step was entered
};

void church_keys_start(void);
unsigned char church_keys_input(void);
unsigned char church_keys_check(void);
int church_keys_repeat(void);
void key_wheel_turn(KeyWheel *wheel, int keys);
void key_wheel_spin(int *angle, KeyWheel *wheel);
int church_keys_pressed(void);
void church_keys_draw(void);

inline int keys_left(void)
{
    return KEYS_LEFT;
}
inline int keys_right(void)
{
    return KEYS_RIGHT;
}

char *church_keys_help[LANGUAGES] = {
    CHURCH_KEYS_HELP_0_TEXT, CHURCH_KEYS_HELP_1_TEXT, CHURCH_KEYS_HELP_2_TEXT,
    CHURCH_KEYS_HELP_3_TEXT, CHURCH_KEYS_HELP_4_TEXT, CHURCH_KEYS_HELP_5_TEXT,
};

// sound position when the wheel stops
Vector key_wheel_sound_point = {
#include "stage/set/church_keys/key_wheel_sound_point.inc"
};

// the world position that every part of SOBJ_CH_KINKO is drawn at
float church_keys_place[3] = {
#include "stage/set/church_keys/church_keys_place.inc"
};

Vector unread_43ce20[8] = {
#include "stage/set/church_keys/unread_43ce20.inc"
};

// church_keys_step returns PUZZLE_RUNNING until fade-out finishes, then this
// result
unsigned char church_keys_result;

int church_keys_repeat_wait; // the steps before church_keys_held repeats

KeyWheel key_wheel;

int church_keys_held; // the key that repeats while it is held, or 0

// the index of church_keys_unit. it keeps its value while there is none
int church_keys_unit_index;

// the steps of the fade. it counts up to FADE_STEPS as the puzzle starts, and
// back to 0 once it ends
unsigned int church_keys_fade_steps;

EnteredKey church_keys_entered[KEY_STEPS];

int church_keys_sequence; // an index in church_key_sequences

// the steps to wait before the fade out. nothing sets it above 0
unsigned int church_keys_wait;

// the angle the wheel is drawn turned by, about x
int key_wheel_angle;

// the SOBJ_CH_KINKO whose parts the screen draws, or null
Unit *church_keys_unit = NULL;

KeyStep church_key_sequences[KEY_SEQUENCES][KEY_STEPS] = {
    {{keys_left(), 2}, {keys_right(), 7}, {keys_right(), 1}, {keys_left(), 2}},
    {{keys_right(), 1}, {keys_left(), 4}, {keys_right(), 1}, {keys_left(), 0}},
    {{keys_left(), 1}, {keys_left(), 2}, {keys_right(), 2}, {keys_left(), 3}},
};

void church_keys_0_start(Stage *stage)
{
    church_keys_sequence = 0;
    church_keys_start();
}

void church_keys_1_start(Stage *stage)
{
    church_keys_sequence = 1;
    church_keys_start();
}

void church_keys_2_start(Stage *stage)
{
    church_keys_sequence = 2;
    church_keys_start();
}

#define FADE_STEPS 20

unsigned char church_keys_step(Stage *stage)
{
    if (church_keys_result == PUZZLE_RUNNING) {
        if (church_keys_fade_steps < FADE_STEPS) {
            church_keys_fade_steps++;
        } else if (key_wheel.entered < KEY_STEPS) {
            church_keys_result = church_keys_input();
        } else {
            church_keys_result = church_keys_check();
        }
    } else if (church_keys_wait > 0) {
        church_keys_wait--;
    } else if (church_keys_fade_steps > 0) {
        if (church_keys_fade_steps == FADE_STEPS) {
            held_caption_fade_out();
        }
        church_keys_fade_steps--;
    }
    church_keys_draw();
    if (church_keys_fade_steps > 0) {
        return PUZZLE_RUNNING;
    }
    return church_keys_result;
}

#define HELP_X 360
#define HELP_Y 410

void church_keys_start(void)
{
    church_keys_result = PUZZLE_RUNNING;
    for (int step = 0; step < KEY_STEPS; step++) {
        church_keys_entered[step].valid = 1;
        church_keys_entered[step].position = 0;
    }
    key_wheel_angle = 0;
    key_wheel.turn_angle = 0;
    key_wheel.turn_steps = 0;
    key_wheel.position = 0;
    key_wheel.entered = 0;
    key_wheel.turned = 0;
    unsigned int i;
    for (church_keys_unit = units, i = 0; i < UNITS; i++, church_keys_unit++) {
        if (church_keys_unit->family == UNIT_OBJECT &&
            church_keys_unit->kind == SOBJ_CH_KINKO) {
            church_keys_unit_index = i;
            break;
        }
    }
    if (i == UNITS) {
        church_keys_unit = NULL;
    }
    church_keys_held = 0;
    church_keys_repeat_wait = 0;
    church_keys_wait = 0;
    church_keys_fade_steps = 0;
    held_caption_open(church_keys_help[language], HELP_X, HELP_Y);
}

#define KEYS_GIVE_UP (PAD_B | PAD_BACK)

#define STEP_ENTERED_SOUND 6
#define GIVE_UP_SOUND 3

// turn the wheel by the pad. a step is entered once its key is let go, with the
// wheel at rest on its position. it returns CHURCH_KEYS_GIVEN_UP for a press of
// KEYS_GIVE_UP at rest, and otherwise PUZZLE_RUNNING
unsigned char church_keys_input(void)
{
    int keys = church_keys_repeat();
    unsigned int index = key_wheel.entered;
    KeyStep *sequence = church_key_sequences[church_keys_sequence];
    KeyStep *step = &sequence[index];
    unsigned char result = PUZZLE_RUNNING;
    if (key_wheel.turn_steps == 0 && key_wheel.position == step->position &&
        key_wheel.turned && church_keys_entered[index].valid &&
        !(step->direction & pads[player_pads[0]].held)) {
        bank_sound_start(STEP_ENTERED_SOUND, SOUND_NO_UNIT);
        key_wheel.entered++;
        key_wheel.turned = 0;
    }
    if (keys) {
        // @bug memory: a key pressed as the last step is entered reads a
        // KeyStep past the sequence, then reads or clears an EnteredKey past
        // church_keys_entered. on the xbox that is one of
        // church_04_ring_mesh_1_nodes, which this stage never uses. the arm64
        // build has church_keys_sequence there, so it leaves the key alone
        //
        // @hack spelling: a second set of locals, where index and step could be
        // reused
        unsigned int current_index = key_wheel.entered;
        KeyStep *current_sequence = church_key_sequences[church_keys_sequence];
        KeyStep *current_step = &current_sequence[current_index];
#ifdef NGB_ARM64
        if (current_index < KEY_STEPS)
#endif
            if (!(current_step->direction & keys) ||
                (church_keys_entered[current_index].position ==
                     current_step->position &&
                 key_wheel.turned)) {
                church_keys_entered[current_index].valid = 0;
            }
        key_wheel_turn(&key_wheel, keys);
    } else if (key_wheel.turn_steps == 0 &&
               (pads[player_pads[0]].pressed & KEYS_GIVE_UP)) {
        result = CHURCH_KEYS_GIVEN_UP;
        bank_sound_start(GIVE_UP_SOUND, SOUND_NO_UNIT);
    }
    key_wheel_spin(&key_wheel_angle, &key_wheel);
    if (key_wheel.entered < KEY_STEPS) {
        church_keys_entered[key_wheel.entered].position = key_wheel.position;
    }
    return result;
}

// church_keys_input enters only a valid step at its position, so this always
// returns PUZZLE_SOLVED
unsigned char church_keys_check(void)
{
    KeyStep *sequence = church_key_sequences[church_keys_sequence];
    for (unsigned int i = 0; i < KEY_STEPS; i++) {
        if (!church_keys_entered[i].valid ||
            church_keys_entered[i].position != sequence[i].position) {
            return CHURCH_KEYS_GIVEN_UP;
        }
    }
    return PUZZLE_SOLVED;
}

// the first repeat takes REPEAT_DELAY + 1 steps. subsequent repeats take
// REPEAT_RATE + 1 steps
#define REPEAT_DELAY 39
#define REPEAT_RATE 27

// return the key pressed or repeated in this step, or 0. a press is missed
// while the wheel turns
int church_keys_repeat(void)
{
    church_keys_held &= pads[player_pads[0]].held;
    if (pads[player_pads[0]].sticks[PAD_LEFT_STICK_X] > -STICK_LEAN) {
        church_keys_held &= ~PAD_LEFT_STICK_LEFT;
    }
    if (pads[player_pads[0]].sticks[PAD_LEFT_STICK_X] < STICK_LEAN) {
        church_keys_held &= ~PAD_LEFT_STICK_RIGHT;
    }
    if (church_keys_held == 0) {
        if (key_wheel.turn_steps != 0) {
            return 0;
        }
        church_keys_held = church_keys_pressed();
        church_keys_repeat_wait = REPEAT_DELAY;
        return church_keys_held;
    }
    if (church_keys_repeat_wait == 0) {
        church_keys_repeat_wait = REPEAT_RATE;
        return church_keys_held;
    }
    church_keys_repeat_wait--;
    return 0;
}

#define TURN_RUMBLE 0x177

// start wheel's turn by one position, up for a key of KEYS_LEFT or else down
void key_wheel_turn(KeyWheel *wheel, int keys)
{
    if (keys & KEYS_LEFT) {
        wheel->turn_angle = POSITION_ANGLE / TURN_STEPS;
        if (wheel->position == WHEEL_POSITIONS - 1) {
            wheel->position = 0;
        } else {
            wheel->position++;
        }
    } else {
        wheel->turn_angle = -(POSITION_ANGLE / TURN_STEPS);
        if (wheel->position == 0) {
            wheel->position = WHEEL_POSITIONS - 1;
        } else {
            wheel->position--;
        }
    }
    rumble_request_set(player_pads[0], TURN_RUMBLE, RUMBLE_PRIORITY_HIGHEST,
                       RUMBLE_NO_OWNER, NULL);
    // @hack redundant: turn_steps taken off, which is 0 here, since a key comes
    // only with the wheel at rest
    wheel->turn_steps = TURN_STEPS - wheel->turn_steps;
    wheel->turned = 1;
}

#define WHEEL_REST_SOUND (SOUND_BANK_OBJECT | SOBJ_CH_KINKO << 8)

// step wheel's turn, which turns *angle. the last step puts *angle at the
// wheel's position and plays WHEEL_REST_SOUND
void key_wheel_spin(int *angle, KeyWheel *wheel)
{
    if (wheel->turn_steps > 0) {
        *angle += wheel->turn_angle;
        // @bug logic: wrapping at ANGLE_TURN - 1 leaves the angle one unit off
        // when turning down from position 0, until the turn ends
        if (*angle < 0) {
            *angle += ANGLE_TURN - 1;
        } else if (*angle > ANGLE_TURN - 1) {
            *angle -= ANGLE_TURN - 1;
        }
        wheel->turn_steps--;
        if (wheel->turn_steps == 0) {
            sound_start(WHEEL_REST_SOUND, church_keys_unit_index, 0,
                        &key_wheel_sound_point);
            *angle = wheel->position * POSITION_ANGLE;
        }
    }
}

// return the direction pressed in this step, or 0. the stick is pressed as it
// crosses STICK_LEAN
int church_keys_pressed(void)
{
    if (pads[player_pads[0]].pressed & PAD_LEFT_TRIGGER) {
        return PAD_LEFT_TRIGGER;
    }
    if (pads[player_pads[0]].pressed & PAD_RIGHT_TRIGGER) {
        return PAD_RIGHT_TRIGGER;
    }
    if (pads[player_pads[0]].sticks_before[PAD_LEFT_STICK_X] > -STICK_LEAN &&
        pads[player_pads[0]].sticks[PAD_LEFT_STICK_X] <= -STICK_LEAN) {
        return PAD_LEFT_STICK_LEFT;
    }
    if (pads[player_pads[0]].sticks_before[PAD_LEFT_STICK_X] < STICK_LEAN &&
        pads[player_pads[0]].sticks[PAD_LEFT_STICK_X] >= STICK_LEAN) {
        return PAD_LEFT_STICK_RIGHT;
    }
    return 0;
}

// the SOBJ_CH_KINKO's parts. each mark is the first of KEY_STEPS parts, one for
// each step. an entered step shows a lit and an unlit mark for its result, and
// a step yet to come its UNREACHED_MARK
#define FIXED_PART 0
#define WHEEL_PART 1
#define UNLIT_CORRECT_MARK 2
#define LIT_CORRECT_MARK 6
#define UNLIT_WRONG_MARK 10
#define UNREACHED_MARK 14
#define LIT_WRONG_MARK 18

void church_keys_draw(void)
{
    KeyStep *sequence = church_key_sequences[church_keys_sequence];
    Unit *unit = church_keys_unit;
    if (!unit) {
        return;
    }
    // @hack redundant: a statement that takes an address and does nothing
    (void)&church_keys_entered[0].position;
    matrix_stack_push();
    unsigned int i;
    for (i = FIXED_PART; i < WHEEL_PART + 1; i++) {
        ModelNode *node = unit->part_nodes[i];
        matrix_load(&matrix_base);
        matrix_translate(church_keys_place);
        if (i == WHEEL_PART) {
            matrix_rotate_x(key_wheel_angle);
        }
        // @bug memory: where matrix_pool is spent, the node keeps a null
        // matrix, here and in the loops below. model_node_light_at_mesh and
        // node_mesh_queue read through it
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = NULL;
        model_node_light_at_mesh(unit->model, node);
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
    for (i = UNLIT_CORRECT_MARK; i < key_wheel.entered + UNLIT_CORRECT_MARK;
         i++) {
        unsigned int step = i - UNLIT_CORRECT_MARK;
        ModelNode *node;
        if (church_keys_entered[step].valid &&
            church_keys_entered[step].position == sequence[step].position) {
            node = unit->part_nodes[i];
        } else {
            node = unit->part_nodes[i + UNLIT_WRONG_MARK - UNLIT_CORRECT_MARK];
        }
        matrix_load(&matrix_base);
        matrix_translate(church_keys_place);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = NULL;
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
    for (i = LIT_CORRECT_MARK; i < key_wheel.entered + LIT_CORRECT_MARK; i++) {
        unsigned int step = i - LIT_CORRECT_MARK;
        ModelNode *node;
        if (church_keys_entered[step].valid &&
            church_keys_entered[step].position == sequence[step].position) {
            node = unit->part_nodes[i];
        } else {
            node = unit->part_nodes[i + LIT_WRONG_MARK - LIT_CORRECT_MARK];
        }
        matrix_load(&matrix_base);
        matrix_translate(church_keys_place);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = NULL;
        model_node_light_at_mesh(unit->model, node);
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
    for (i = key_wheel.entered + UNREACHED_MARK; i < UNREACHED_MARK + KEY_STEPS;
         i++) {
        ModelNode *node = unit->part_nodes[i];
        matrix_load(&matrix_base);
        matrix_translate(church_keys_place);
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = NULL;
        model_node_light_at_mesh(unit->model, node);
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}
