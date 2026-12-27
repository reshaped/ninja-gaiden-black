// the hori stages: water, swings, the player's light and the dial puzzle

#include <string.h>
#include "camera/view.h"
#include "character/info.h"
#include "effect/water.h"
#include "game/boot.h"
#include "game/play.h"
#include "input/pad.h"
#include "lighting/fog.h"
#include "lighting/node_light.h"
#include "map/frame.h"
#include "map/request.h"
#include "math/angle.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "model/node_slot.h"
#include "model/stage_mesh.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/mirror.h"
#include "render/reflector.h"
#include "sound/play.h"
#include "stage/block.h"
#include "stage/dispatch.h"
#include "stage/dock.h"
#include "stage/set/hori.h"
#include "stage/stage.h"
#include "ui/text_box.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/set/hori/values.inc"

// SOBJ_HR_DOOR01 has one dial per digit followed by the selector arrows
#define DIGIT_FIRST_PART 1
#define ARROW_FIRST_PART 5
#define DIAL_ARROWS 2
#define DIAL_DIGIT_VALUES 10
#define DIGIT_ANGLE (ANGLE_TURN / DIAL_DIGIT_VALUES)
#define TURN_STEPS 20 // of a dial, from one digit to the next
// hori_99_light_direction's values
#define LIGHT_STILL 0
#define LIGHT_RISING 1
#define LIGHT_FALLING 2

struct DialChoice {
    // angle increment per step. positive moves to the previous digit,
    // negative to the next
    int step_angle;
    int steps_left; // the steps left of the turn, 0 at rest
    int selected; // the chosen dial, from 0 to HORI_DIAL_DIGITS - 1
};

void hori_99_light_step(StageMessage *message);
int hori_dial_is_right(const unsigned char *digits);
void hori_dial_input(unsigned char *digits, DialChoice *choice);
void hori_dial_draw(int selected, unsigned int steps, int turn);
void hori_swings_draw(Stage *stage);

// an arrow grows by ARROW_GROWTH as the dial starts to turn its way, and
// shrinks back as the turn ends
#define ARROW_SCALE 0.05F
#define ARROW_GROWTH 0.02F
#define ARROW_GROW_STEPS 5

// scale the arrow pointing in the direction of the turn by steps remaining
static inline float hori_dial_arrow_scale(unsigned int steps)
{
    float scale;
    if (steps < ARROW_GROW_STEPS) {
        scale = ((float)steps * (1.0F / ARROW_GROW_STEPS)) * ARROW_GROWTH +
                ARROW_SCALE;
    } else if (steps < TURN_STEPS - ARROW_GROW_STEPS) {
        scale = ARROW_SCALE + ARROW_GROWTH;
    } else {
        scale = ((float)(TURN_STEPS - steps) * (1.0F / ARROW_GROW_STEPS)) *
                    ARROW_GROWTH +
                ARROW_SCALE;
    }
    return scale;
}

extern const int hori_dial_answer[HORI_DIAL_DIGITS] = {
#include "stage/set/hori/hori_dial_answer.inc"
};

// a float that nothing in the game reads
extern const float unread_arrow_scale = UNREAD_FLOAT;

// hori_dial.asm defines the help, by language, and the points, by part of
// SOBJ_HR_DOOR01 in its own space. an arrow stands at the x of the chosen dial.
// nothing reads a point's fourth float
extern char *hori_dial_help[LANGUAGES];
// @hack link: hori_dial_points starts 16 bytes into hori_dial_help. the
// unused first row keeps the indexing in hori_dial_draw
extern float hori_dial_points[ARROW_FIRST_PART + DIAL_ARROWS][4];

// check the declarations against the byte layout in hori_dial.asm. offsets
// start at hori_dial_help
#define HELP_SIZE 0x18

#define POINTS_OFFSET 0x10
#define FIRST_POINT_OFFSET 0x20
#define STORAGE_SIZE 0x80
#ifdef NGB_ARM64
typedef char HoriDialHelpAgrees
    [sizeof hori_dial_help / sizeof(char *) == HELP_SIZE / 4 ? 1 : -1];
#else
typedef char HoriDialHelpAgrees[sizeof hori_dial_help == HELP_SIZE ? 1 : -1];
#endif
typedef char HoriDialFirstPointAgrees
    [POINTS_OFFSET + sizeof hori_dial_points[0] == FIRST_POINT_OFFSET ? 1 : -1];
typedef char HoriDialEndAgrees
    [POINTS_OFFSET + sizeof hori_dial_points == STORAGE_SIZE ? 1 : -1];

MirrorDesc hori_99_mirror = {
#include "stage/set/hori/hori_99_mirror.inc"
};

int unread_43d270[18][2] = {
#include "stage/set/hori/unread_43d270.inc"
};

ReflectorDesc hori_99_reflector = {
#include "stage/set/hori/hori_99_reflector.inc"
};

WaterSurfaceDesc hori_99_water_first = {
#include "stage/set/hori/hori_99_water_first.inc"
};

TurnedBox hori_99_water_second_box = {
#include "stage/set/hori/hori_99_water_second_box.inc"
};

WaterSurfaceDesc hori_99_water_second = {
#include "stage/set/hori/hori_99_water_second.inc"
};

#define HORI_99_STENCIL_MESHES 18
int hori_99_stencil_meshes[HORI_99_STENCIL_MESHES] = {
#include "stage/set/hori/hori_99_stencil_meshes.inc"
};

int unread_43d468[9][7] = {
#include "stage/set/hori/unread_43d468.inc"
};

int unread_43d568[9][7] = {
#include "stage/set/hori/unread_43d568.inc"
};

// the light level where STG_HORI_99's light comes on, and the level's limit
unsigned int hori_99_light_threshold = HORI_99_LIGHT_THRESHOLD_INITIAL;

unsigned int hori_99_light_limit = HORI_99_LIGHT_LIMIT_INITIAL;

// the player's light at hori_99_light_limit. it falls off faster below that
UnitLight hori_99_light = {
#include "stage/set/hori/hori_99_light.inc"
};

UnitLight unread_43d6b0 = {
#include "stage/set/hori/unread_43d6b0.inc"
};

#define HORI_01_STENCIL_MESHES 13
int hori_01_stencil_meshes[HORI_01_STENCIL_MESHES] = {
#include "stage/set/hori/hori_01_stencil_meshes.inc"
};

#define HORI_02_STENCIL_MESHES 19
int hori_02_stencil_meshes[HORI_02_STENCIL_MESHES] = {
#include "stage/set/hori/hori_02_stencil_meshes.inc"
};

#define HORI_03_STENCIL_MESHES 14
int hori_03_stencil_meshes[HORI_03_STENCIL_MESHES] = {
#include "stage/set/hori/hori_03_stencil_meshes.inc"
};

MirrorDesc hori_04_mirror = {
#include "stage/set/hori/hori_04_mirror.inc"
};

ReflectorDesc hori_04_reflector = {
#include "stage/set/hori/hori_04_reflector.inc"
};

WaterSurfaceDesc hori_04_water = {
#include "stage/set/hori/hori_04_water.inc"
};

// swing anchors in the current MapFrame. w is unused
Vector hori_swing_places[HORI_SWINGS] = {
#include "stage/set/hori/hori_swing_places.inc"
};

// hori_dial_step returns PUZZLE_RUNNING until fade-out ends, then this result
unsigned char hori_dial_result;

// the steps of the fade. it counts up to FADE_STEPS as the puzzle starts, and
// back to 0 once it ends
unsigned int hori_dial_fade_steps;

DialChoice hori_dial_choice;

// the index of hori_dial_unit. it keeps its value while there is none
int hori_dial_unit_index;

int hori_dial_angles[HORI_DIAL_DIGITS];

// world position for sounds from the selected dial
Vector hori_dial_sound_point;

ModelNode *hori_swing_nodes[HORI_SWINGS];

unsigned int hori_swing_phases[HORI_SWINGS];

float hori_swing_angles[HORI_SWINGS];

int hori_99_light_direction = LIGHT_STILL;

// from 0 to hori_99_light_limit
unsigned int hori_99_light_level = 0;

// the SOBJ_HR_DOOR01 whose parts the puzzle draws, or null
Unit *hori_dial_unit = NULL;

unsigned char hori_dial_digits[HORI_DIAL_DIGITS] = {0};

// the value given as the dock's unk_1c, which nothing reads
#define HORI_99_DOCK_UNK_1C 0x16
// dock pass textures and scroll settings
#define HORI_99_PASS_SCROLLED_TEXTURE 45
#define HORI_99_PASS_TEXTURE 18
#define HORI_99_PASS_SCROLL_V 0.005F

int hori_99_start(Stage *stage, StageMessage *message)
{
    int index = message->index;
    hori_99_light_direction = LIGHT_STILL;
    hori_99_light_level = 0;
    dock_take(stage, index);
    dock_particles_set_inline(stage, 0x13, 0x14, 0x15, HORI_99_DOCK_UNK_1C);
    dock_pass_set_inline(
        stage, model_texture(stage->model, HORI_99_PASS_SCROLLED_TEXTURE),
        model_texture(stage->model, HORI_99_PASS_TEXTURE));
    dock_pass_scroll_set(stage, 0, 0.0F, HORI_99_PASS_SCROLL_V);
    mirror_add(stage->model->file, &hori_99_mirror);
    reflector_start(stage->model->file, &hori_99_reflector);
    water_surface_take(stage, &hori_99_water_first, index);
    water_surface_take(stage, &hori_99_water_second, index);
    hori_swings_take(stage->model, 9);
    stage_meshes_stencil_disable(stage, HORI_99_STENCIL_MESHES,
                                 hori_99_stencil_meshes);
    return 0;
}

int hori_99_end(Stage *stage)
{
    dock_release(stage);
    mirror_block_stop(stage, &hori_99_mirror);
    reflector_block_stop(stage, &hori_99_reflector);
    water_surface_drop(stage->model->file, hori_99_water_first.key);
    water_surface_drop(stage->model->file, hori_99_water_second.key);
    node_slots_release(stage->model);
    return 0;
}

int hori_99_step(Stage *stage, StageMessage *message)
{
    hori_99_light_step(message);
    fog_clear_asked = 1;
    fog_clear_wanted = 1;
    hori_swings_draw(stage);
    dock_step(stage, 0);
    return 0;
}

#define LIGHT_RISE_KEY 3

// clear this stage's signals. the last one found selects the light's direction.
// below hori_99_light_threshold the light switches off
void hori_99_light_step(StageMessage *message)
{
    int key = 0;
    int found = 0;
    // @hack type: the id and the key read as unsigned shorts although
    // StageSignal declares shorts
    for (int i = 0; i < STAGE_SIGNALS; i++) {
        if ((unsigned short)message->signals[i].id == message->id) {
            key = (unsigned short)message->signals[i].key;
            message->signals[i].id = stage_id_count();
            found = 1;
        }
    }
    if (found) {
        hori_99_light_direction =
            key == LIGHT_RISE_KEY ? LIGHT_RISING : LIGHT_FALLING;
    }
    if (!world_paused) {
        switch (hori_99_light_direction) {
        case LIGHT_RISING:
            if (hori_99_light_level < hori_99_light_limit) {
                hori_99_light_level++;
            }
            break;
        case LIGHT_FALLING:
            if (hori_99_light_level > 0) {
                hori_99_light_level--;
            }
            break;
        }
    }
    UnitLight *light = &units[0].light;
    if (hori_99_light_level < hori_99_light_threshold) {
        light->on = 0;
        return;
    }
    light->offset[0] = hori_99_light.offset[0];
    light->offset[1] = hori_99_light.offset[1];
    light->offset[2] = hori_99_light.offset[2];
    light->tilt = hori_99_light.tilt;
    light->turn = hori_99_light.turn;
    light->range = hori_99_light.range;
    light->falloff =
        (float)(hori_99_light_limit - hori_99_light_threshold + 1) /
        (float)(hori_99_light_level - hori_99_light_threshold + 1) *
        hori_99_light.falloff;
    light->color[0] = hori_99_light.color[0];
    light->color[1] = hori_99_light.color[1];
    light->color[2] = hori_99_light.color[2];
    light->on = hori_99_light.on;
    light->kind = hori_99_light.kind;
    light->part = hori_99_light.part;
}

int hori_01_start(Stage *stage)
{
    stage_meshes_stencil_disable(stage, HORI_01_STENCIL_MESHES,
                                 hori_01_stencil_meshes);
    return 0;
}

int hori_02_start(Stage *stage)
{
    stage_meshes_stencil_disable(stage, HORI_02_STENCIL_MESHES,
                                 hori_02_stencil_meshes);
    return 0;
}

int hori_03_start(Stage *stage)
{
    stage_meshes_stencil_disable(stage, HORI_03_STENCIL_MESHES,
                                 hori_03_stencil_meshes);
    return 0;
}

int hori_04_start(Stage *stage, StageMessage *message)
{
    int index = message->index;
    dock_take(stage, index);
    mirror_add(stage->model->file, &hori_04_mirror);
    reflector_start(stage->model->file, &hori_04_reflector);
    water_surface_take(stage, &hori_04_water, index);
    hori_swings_take(stage->model, 10);
    return 0;
}

int hori_04_end(Stage *stage)
{
    dock_release(stage);
    mirror_block_stop(stage, &hori_04_mirror);
    reflector_block_stop(stage, &hori_04_reflector);
    water_surface_drop(stage->model->file, hori_04_water.key);
    node_slots_release(stage->model);
    return 0;
}

int hori_dock_step(Stage *stage)
{
    dock_step(stage, 0);
    return 0;
}

int rm_hori_01_step(Stage *stage)
{
    hori_swings_draw(stage);
    return 0;
}

int rm_hori_01_start(Stage *stage)
{
    hori_swings_take(stage->model, 7);
    return 0;
}

// in steps (PadRepeat, input/pad.h)
#define DIAL_REPEAT_DELAY 40
#define DIAL_REPEAT_PERIOD 25
#define HELP_X 360
#define HELP_Y 410

void hori_dial_start(Stage *stage)
{
    hori_dial_result = PUZZLE_RUNNING;
    for (int pad = 0; pad < PADS; pad++) {
        pads[pad].repeat.delay = DIAL_REPEAT_DELAY;
        pads[pad].repeat.period = DIAL_REPEAT_PERIOD;
    }
    memset(hori_dial_digits, 0, sizeof(hori_dial_digits));
    hori_dial_choice.steps_left = 0;
    hori_dial_choice.selected = 0;
    for (int dial = 0; dial < HORI_DIAL_DIGITS; dial++) {
        hori_dial_angles[dial] = 0;
    }
    unsigned int i;
    for (hori_dial_unit = units, i = 0; i < UNITS; i++, hori_dial_unit++) {
        if (hori_dial_unit->family == UNIT_OBJECT &&
            hori_dial_unit->kind == SOBJ_HR_DOOR01) {
            hori_dial_unit_index = i;
            break;
        }
    }
    if (i == UNITS) {
        hori_dial_unit = NULL;
    }
    held_caption_open(hori_dial_help[language], HELP_X, HELP_Y);
}

#define FADE_STEPS 20 // of the help, in and out
// these work only while the dials rest
#define ENTER_BUTTONS (PAD_A | PAD_X)
#define GIVE_UP_BUTTON PAD_B

unsigned char hori_dial_step(Stage *stage)
{
    if (hori_dial_result == PUZZLE_RUNNING) {
        // @hack spelling: after the fade, the unsigned health_total <= 0 test
        // is equivalent to health_total == 0
        if (hori_dial_fade_steps < FADE_STEPS) {
            hori_dial_fade_steps++;
        } else if (character_infos[units[0].record].health_total <= 0) {
            hori_dial_result = HORI_DIAL_FAILED;
        } else if (hori_dial_choice.steps_left == 0) {
            if (!(pads[player_pads[0]].pressed & ENTER_BUTTONS)) {
                if (pads[player_pads[0]].pressed & GIVE_UP_BUTTON) {
                    hori_dial_result = HORI_DIAL_FAILED;
                } else {
                    hori_dial_input(hori_dial_digits, &hori_dial_choice);
                }
            } else {
                hori_dial_result = hori_dial_is_right(hori_dial_digits)
                                       ? PUZZLE_SOLVED
                                       : HORI_DIAL_FAILED;
            }
        } else {
            int angle = hori_dial_angles[hori_dial_choice.selected] +
                        hori_dial_choice.step_angle;
            // @bug logic: wrapping by ANGLE_TURN - 1 leaves the dial off by
            // one unit until the turn ends
            if (angle < 0) {
                angle += ANGLE_TURN - 1;
            } else if (angle > ANGLE_TURN - 1) {
                angle -= ANGLE_TURN - 1;
            }
            hori_dial_angles[hori_dial_choice.selected] = angle;
            if (--hori_dial_choice.steps_left == 0) {
                hori_dial_angles[hori_dial_choice.selected] =
                    (DIAL_DIGIT_VALUES -
                     hori_dial_digits[hori_dial_choice.selected]) *
                    DIGIT_ANGLE;
            }
        }
    } else if (hori_dial_fade_steps > 0) {
        if (hori_dial_fade_steps == FADE_STEPS) {
            held_caption_fade_out();
        }
        hori_dial_fade_steps--;
    }
    hori_dial_draw(hori_dial_choice.selected, hori_dial_choice.steps_left,
                   hori_dial_choice.step_angle);
    if (hori_dial_fade_steps > 0) {
        return PUZZLE_RUNNING;
    }
    return hori_dial_result;
}

int hori_dial_is_right(const unsigned char *digits)
{
    int result = 1;
    for (unsigned int i = 0; i < HORI_DIAL_DIGITS; i++) {
        if (digits[i] != hori_dial_answer[i]) {
            result = 0;
            break;
        }
    }
    return result;
}

#define CHOOSE_SOUND (SOUND_BANK_OBJECT | SOBJ_HR_DOOR01 << 8 | 1)
#define TURN_SOUND (SOUND_BANK_OBJECT | SOBJ_HR_DOOR01 << 8 | 2)

// a press left or right chooses the dial beside. a press or repeat up or down
// turns the chosen one a digit. a diagonal does nothing
void hori_dial_input(unsigned char *digits, DialChoice *choice)
{
    matrix_push_base();
    float z = hori_dial_unit->position[2];
    float y = hori_dial_unit->position[1];
    float x = hori_dial_unit->position[0];
    float a, b, c;
    a = (((matrix_current.m[0] * x)));
    b = matrix_current.m[4] * y;
    c = matrix_current.m[8] * z;
    matrix_current.m[12] = a + b + c + matrix_current.m[12];
    a = matrix_current.m[1] * x;
    b = matrix_current.m[5] * y;
    c = matrix_current.m[9] * z;
    matrix_current.m[13] = a + b + c + matrix_current.m[13];
    b = matrix_current.m[6] * y;
    a = matrix_current.m[2] * x;
    c = matrix_current.m[10] * z;
    matrix_current.m[14] = a + b + c + matrix_current.m[14];
    matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                             hori_dial_unit->matrices[0].m);
    bool left = (pads[player_pads[0]].pressed & PAD_LEFT_STICK_LEFT &&
                 !(pads[player_pads[0]].held & PAD_LEFT_STICK_UP) &&
                 !(pads[player_pads[0]].held & PAD_LEFT_STICK_DOWN)) ||
                (pads[player_pads[0]].pressed & PAD_LEFT &&
                 !(pads[player_pads[0]].held & PAD_UP) &&
                 !(pads[player_pads[0]].held & PAD_DOWN));
    if (left) {
        // @hack type: here and below, the chosen dial is read into a byte,
        // changed and stored back, not changed in place in choice->selected
        unsigned char selected = choice->selected;
        if (selected == 0) {
            selected = HORI_DIAL_DIGITS - 1;
        } else {
            selected--;
        }
        choice->selected = selected;
        matrix_current_transform_point(
            &hori_dial_sound_point.x,
            hori_dial_points[choice->selected + DIGIT_FIRST_PART]);
        sound_start(CHOOSE_SOUND, hori_dial_unit_index, 0,
                    &hori_dial_sound_point);
    } else if ((pads[player_pads[0]].pressed & PAD_LEFT_STICK_RIGHT &&
                !(pads[player_pads[0]].held & PAD_LEFT_STICK_UP) &&
                !(pads[player_pads[0]].held & PAD_LEFT_STICK_DOWN)) ||
               (pads[player_pads[0]].pressed & PAD_RIGHT &&
                !(pads[player_pads[0]].held & PAD_UP) &&
                !(pads[player_pads[0]].held & PAD_DOWN))) {
        unsigned char selected = choice->selected;
        if (selected == HORI_DIAL_DIGITS - 1) {
            selected = 0;
        } else {
            selected++;
        }
        choice->selected = selected;
        matrix_current_transform_point(
            &hori_dial_sound_point.x,
            hori_dial_points[choice->selected + DIGIT_FIRST_PART]);
        sound_start(CHOOSE_SOUND, hori_dial_unit_index, 0,
                    &hori_dial_sound_point);
    } else {
        bool down = ((pads[player_pads[0]].pressed & PAD_LEFT_STICK_DOWN ||
                      pads[player_pads[0]].repeated & PAD_LEFT_STICK_DOWN) &&
                     !(pads[player_pads[0]].held & PAD_LEFT_STICK_LEFT) &&
                     !(pads[player_pads[0]].held & PAD_LEFT_STICK_RIGHT)) ||
                    ((pads[player_pads[0]].pressed & PAD_DOWN ||
                      pads[player_pads[0]].repeated & PAD_DOWN) &&
                     !(pads[player_pads[0]].held & PAD_LEFT) &&
                     !(pads[player_pads[0]].held & PAD_RIGHT));
        if (down) {
            unsigned char digit = digits[choice->selected];
            if (digit == 0) {
                digit = DIAL_DIGIT_VALUES - 1;
            } else {
                digit--;
            }
            digits[choice->selected] = digit;
            choice->step_angle = DIGIT_ANGLE / TURN_STEPS;
            choice->steps_left = TURN_STEPS;
            matrix_current_transform_point(
                &hori_dial_sound_point.x,
                hori_dial_points[choice->selected + DIGIT_FIRST_PART]);
            sound_start(TURN_SOUND, hori_dial_unit_index, 0,
                        &hori_dial_sound_point);
        } else if (((pads[player_pads[0]].pressed & PAD_LEFT_STICK_UP ||
                     pads[player_pads[0]].repeated & PAD_LEFT_STICK_UP) &&
                    !(pads[player_pads[0]].held & PAD_LEFT_STICK_LEFT) &&
                    !(pads[player_pads[0]].held & PAD_LEFT_STICK_RIGHT)) ||
                   ((pads[player_pads[0]].pressed & PAD_UP ||
                     pads[player_pads[0]].repeated & PAD_UP) &&
                    !(pads[player_pads[0]].held & PAD_LEFT) &&
                    !(pads[player_pads[0]].held & PAD_RIGHT))) {
            unsigned char digit = digits[choice->selected];
            if (digit == DIAL_DIGIT_VALUES - 1) {
                digit = 0;
            } else {
                digit++;
            }
            digits[choice->selected] = digit;
            choice->step_angle = -(DIGIT_ANGLE / TURN_STEPS);
            choice->steps_left = TURN_STEPS;
            matrix_current_transform_point(
                &hori_dial_sound_point.x,
                hori_dial_points[choice->selected + DIGIT_FIRST_PART]);
            sound_start(TURN_SOUND, hori_dial_unit_index, 0,
                        &hori_dial_sound_point);
        }
    }
    matrix_pop(1);
}

static inline void hori_dial_translate(float x, float y, float z)
{
    float *m = matrix_current.m;
    m[12] = (((m[0] * x) + (m[4] * y)) + (m[8] * z)) + m[12];
    m++;
    m[12] = (((m[0] * x) + (m[4] * y)) + (m[8] * z)) + m[12];
    m[13] = (((m[1] * x) + (m[9] * z)) + (m[5] * y)) + m[13];
}

// the dials are lit as the first is. turn is the choice's step_angle, whose
// sign picks the arrow that grows
void hori_dial_draw(int selected, unsigned int steps, int turn)
{
    // @bug memory: without a SOBJ_HR_DOOR01, hori_dial_start leaves
    // hori_dial_unit null. both the draw and hori_dial_input read through it
    Unit *unit = hori_dial_unit;
    const NodeLighting *lighting =
        &unit->part_nodes[DIGIT_FIRST_PART]->lighting;
    matrix_stack_push();
    unsigned int part;
    for (part = DIGIT_FIRST_PART; part < ARROW_FIRST_PART; part++) {
        ModelNode *node = unit->part_nodes[part];
        matrix_load_base();
        matrix_translate(unit->position);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        const float *point = hori_dial_points[part];
        matrix_translate_xyz(hori_dial_points[part][0], point[1], point[2]);
        matrix_rotate_x(hori_dial_angles[part - DIGIT_FIRST_PART]);
        // @bug memory: where matrix_pool is spent, the node is given a null
        // matrix, here and in the arrows' loop. model_node_light_at_mesh and
        // node_mesh_queue read through it
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = NULL;
        if (part == DIGIT_FIRST_PART) {
            model_node_light_at_mesh(unit->model, node);
        } else {
            node->lighting = *lighting;
        }
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
    for (part = ARROW_FIRST_PART; part < ARROW_FIRST_PART + DIAL_ARROWS;
         part++) {
        ModelNode *node = unit->part_nodes[part];
        float scale = ARROW_SCALE;
        if (part == ARROW_FIRST_PART) {
            if (turn > 0) {
                scale = hori_dial_arrow_scale(steps);
            }
        } else if (turn < 0) {
            scale = hori_dial_arrow_scale(steps);
        }
        matrix_load_base();
        hori_dial_translate(unit->position[0], unit->position[1],
                            unit->position[2]);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        // @hack spelling: the row is indexed by part's offset from
        // ARROW_FIRST_PART, widened to 64 bits, rather than as
        // hori_dial_points[part]
        matrix_translate_xyz(
            hori_dial_points[selected + DIGIT_FIRST_PART][0],
            (hori_dial_points + ARROW_FIRST_PART)[(
                unsigned __int64)((int)part - ARROW_FIRST_PART)][1],
            (hori_dial_points + ARROW_FIRST_PART)[(
                unsigned __int64)((int)part - ARROW_FIRST_PART)][2]);
        matrix_scale(scale, scale, scale);
        if (part == ARROW_FIRST_PART + 1) {
            matrix_rotate_z_radians(HALF_TURN_RADIANS);
        }
        node->matrix = matrix_pool_add(&matrix_current);
        node->alpha = 1.0F;
        node->states = NULL;
        node_mesh_queue(unit->model, node, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

// just below 1, so node_mesh_queue queues each swing whole, farthest first
#define SWING_ALPHA 0.999F

// a swing turns about y to face the camera
void hori_swings_draw(Stage *stage)
{
    Model *model = stage->model;
    // center angle of each swing in degrees about x
    float tilts[HORI_SWINGS] = {15.0F, -15.0F, 0.0F};
    for (unsigned int i = 0; i < HORI_SWINGS; i++) {
        hori_swing_angles[i] =
            ((hori_swing_degrees(hori_swing_phases[i]) + tilts[i]) *
             TURN_RADIANS) *
            (1.0F / TURN_DEGREES);
        if (!world_paused) {
            hori_swing_phases[i]++;
        }
    }
    for (unsigned int i = 0; i < HORI_SWINGS; i++) {
        matrix_push(&map_frames[map_frame_current].to_world);
        matrix_translate(&hori_swing_places[i].x);
        matrix_rotate_x_radians(hori_swing_angles[i]);
        matrix_rotate_y(camera.angle_y);
        // @bug memory: a failed allocation leaves a null node here. if the
        // matrix pool fills, node_mesh_queue dereferences a null matrix
        hori_swing_nodes[i]->matrix = matrix_pool_add(&matrix_current);
        hori_swing_nodes[i]->alpha = SWING_ALPHA;
        node_mesh_queue(model, hori_swing_nodes[i], DRAW_GROUP_FRAME);
        matrix_pop(1);
    }
}
