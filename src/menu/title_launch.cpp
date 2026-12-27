// the launch screen opens and closes on an empty panel. pressing A or Start on
// the settings panel launches another title with both settings after the fade

#include <d3d8types.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/mode.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/vector.h"
#include "menu/banner.h"
#include "menu/front_end.h"
#include "menu/launch.h"
#include "menu/level.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/tint.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/main.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/title_launch/text.inc"
#include "menu/title_launch/values.inc"

// the group of the screen's texts
#define LAUNCH_TEXT_GROUP 0xa

// a row's setting, which the pad steps between low and high
struct BoundedValue {
    unsigned int value;
    unsigned int low;
    unsigned int high;
};

// what the screen shows at a phase. a plain LaunchPart shows nothing and stays
// at LAUNCH_PHASE_EMPTY
class LaunchPart
{
  public:
    virtual void draw(float alpha);
    // handle presses on pads[pad]. return the next phase or the current phase
    // to stay here
    virtual int input(int pad);
    virtual void reset();
};

#define LAUNCH_PANEL_ROWS 2

class LaunchPanel : public LaunchPart
{
  public:
    LaunchPanel()
    {
        rows[0].low = 1;
        rows[0].high = 4;
        rows[1].low = 2;
        rows[1].high = 5;
    }

    virtual void draw(float alpha);
    virtual int input(int pad);
    virtual void reset();

    unsigned int selected; // the row the cursor is on
    unsigned int steps_left; // until the launch, or 0 with none due
    BoundedValue rows[LAUNCH_PANEL_ROWS];
};

// the screen's phases, each the index of its part in title_launch_parts
#define LAUNCH_PHASE_EMPTY 0
#define LAUNCH_PHASE_PANEL 1
#define LAUNCH_PHASES 2

// the steps of the fade out after a start, before the launch
#define LAUNCH_FADE_STEPS 30

#define LAUNCH_ORDER 0x1cc

struct LaunchPhase {
    int current; // a LAUNCH_PHASE_
    int next; // the phase it heads for, or current at rest
    unsigned int wait; // the steps left before it takes next
};

struct LaunchBlockEntry {
    int on;
    float color[3];
    int tilt;
    int turn;
};

struct LaunchBlock {
    float ambient[3];
    LaunchBlockEntry lights[3];
    float *sets; // points to ambient in title_launch_lighting
    int sets_second_half;
    float *unit_sets; // also points to ambient in title_launch_lighting
    int unit_sets_second_half;
};

// the steps from phase current to next, launch_phase_waits[current][next].
// nothing reads the third row
extern const unsigned int launch_phase_waits[3][LAUNCH_PHASES] = {
#include "menu/title_launch/launch_phase_waits.inc"
};

unsigned short title_launch_banner_inset = TITLE_LAUNCH_BANNER_INSET_INITIAL;

// the prompt's second image pulses from low to high and back, each a share of
// the prompt's alpha, over period frames
float title_launch_prompt_low = TITLE_LAUNCH_PROMPT_LOW_INITIAL;
float title_launch_prompt_high = TITLE_LAUNCH_PROMPT_HIGH_INITIAL;
int title_launch_prompt_period = TITLE_LAUNCH_PROMPT_PERIOD_INITIAL;

// each dx is added to the right edge of the screen to place the start of the
// text. the heading and lines scale independently by language
short title_launch_heading_y = TITLE_LAUNCH_HEADING_Y_INITIAL;
float title_launch_heading_scale = TITLE_LAUNCH_HEADING_SCALE_INITIAL;
short title_launch_heading_dx = TITLE_LAUNCH_HEADING_DX_INITIAL;
short title_launch_lines_top = TITLE_LAUNCH_LINES_TOP_INITIAL;
short title_launch_lines_step = TITLE_LAUNCH_LINES_STEP_INITIAL;
float title_launch_lines_scale = TITLE_LAUNCH_LINES_SCALE_INITIAL;
short title_launch_lines_dx = TITLE_LAUNCH_LINES_DX_INITIAL;

float title_launch_prompt_scale = TITLE_LAUNCH_PROMPT_SCALE_INITIAL;
short title_launch_prompt_y = TITLE_LAUNCH_PROMPT_Y_INITIAL;

short title_launch_title_y = TITLE_LAUNCH_TITLE_Y_INITIAL;

int launch_panel_value_dy = LAUNCH_PANEL_VALUE_DY_INITIAL;
short launch_panel_top = LAUNCH_PANEL_TOP_INITIAL;
short launch_panel_row_step = LAUNCH_PANEL_ROW_STEP_INITIAL;
float launch_panel_arrow_scale = LAUNCH_PANEL_ARROW_SCALE_INITIAL;
float launch_panel_name_scale = LAUNCH_PANEL_NAME_SCALE_INITIAL;

// the cursor's alpha pulses from floor up to 1 and back over period frames
float launch_panel_cursor_floor = LAUNCH_PANEL_CURSOR_FLOOR_INITIAL;
int launch_panel_cursor_period = LAUNCH_PANEL_CURSOR_PERIOD_INITIAL;
float launch_panel_cursor_scale_y = LAUNCH_PANEL_CURSOR_SCALE_Y_INITIAL;
float launch_panel_cursor_scale_x = LAUNCH_PANEL_CURSOR_SCALE_X_INITIAL;

short launch_panel_value_x = LAUNCH_PANEL_VALUE_X_INITIAL;
short launch_panel_right_arrow_x = LAUNCH_PANEL_RIGHT_ARROW_X_INITIAL;
short launch_panel_left_arrow_x = LAUNCH_PANEL_LEFT_ARROW_X_INITIAL;
short launch_panel_name_x = LAUNCH_PANEL_NAME_X_INITIAL;

LaunchData launch_data;

LaunchPhase title_launch_phase;

unsigned int last_saved_slot;

LaunchPart launch_empty_part;

LaunchPanel launch_panel;

LaunchPart *title_launch_parts[LAUNCH_PHASES] = {
#include "menu/title_launch/title_launch_parts.inc"
};

// nothing reads it
LaunchBlock title_launch_lighting = {
#include "menu/title_launch/title_launch_lighting.inc"
};

void title_launch_start(LaunchPhase *phase);
void title_launch_draw(LaunchPhase *phase);
void launch_data_fill(LaunchPanel *panel, LaunchData *data);
void title_launch_title_queue(LaunchPhase *phase);
void title_launch_prompt_queue(LaunchPhase *phase);
void title_launch_lines_draw(LaunchPhase *phase);
void title_launch_heading_draw(LaunchPhase *phase);
void __stdcall title_launch_next_choose(LaunchPhase *phase, int pad);

// screen opacity falls to zero during the transition to LAUNCH_PHASE_EMPTY and
// rises to one for other transitions
static inline float title_launch_fade(const LaunchPhase *phase)
{
    float left = (float)phase->wait /
                 (float)launch_phase_waits[phase->current][phase->next];
    return phase->next == LAUNCH_PHASE_EMPTY ? left : 1.0F - left;
}

static inline void launch_settings_keep(const BoundedValue *rows)
{
    system_save.launch_settings[0] = rows[0].value;
    system_save.launch_settings[1] = rows[1].value;
    system_save_write();
}

void bounded_value_step(int pad, BoundedValue *setting)
{
    unsigned int repeated = pads[pad].repeated;
    if ((repeated & PAD_WAY_LEFT) && setting->value > setting->low) {
        setting->value--;
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
        return;
    }
    if ((repeated & PAD_WAY_RIGHT) && setting->value < setting->high) {
        setting->value++;
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    }
}

void LaunchPart::draw(float alpha)
{
}

int LaunchPart::input(int pad)
{
    return LAUNCH_PHASE_EMPTY;
}

void LaunchPart::reset()
{
}

void title_launch_task(void)
{
    title_launch_start(&title_launch_phase);
    while (title_launch_phase.current != LAUNCH_PHASE_EMPTY ||
           title_launch_phase.next != LAUNCH_PHASE_EMPTY ||
           title_launch_phase.wait != 0) {
        if (title_launch_phase.current == title_launch_phase.next) {
            title_launch_next_choose(&title_launch_phase, player_pads[0]);
        } else if (title_launch_phase.wait == 0) {
            title_launch_phase.current = title_launch_phase.next;
            if (title_launch_phase.next == LAUNCH_PHASE_EMPTY) {
                launch_settings_keep(launch_panel.rows);
            }
        } else {
            title_launch_phase.wait--;
        }
        title_launch_draw(&title_launch_phase);
        task_leave(1);
    }
    next_mode = MODE_MAIN_MENU;
    menu_done = 1;
    task_end_current_inline();
}

#define LAUNCH_ROW_NAME_TEXT_ID 7 // the first row's
#define LAUNCH_ARROW_IMAGE 0x764
#define LAUNCH_CURSOR_IMAGE 0xba

void LaunchPanel::draw(float alpha)
{
    for (unsigned int i = 0; i < LAUNCH_PANEL_ROWS; i++) {
        BoundedValue *row = &rows[i];
        int y = launch_panel_row_step * i + launch_panel_top;
        Label label;
        label_init_alpha_first(
            &label,
            text_for(TEXT_ID(LAUNCH_TEXT_GROUP, i + LAUNCH_ROW_NAME_TEXT_ID),
                     language),
            launch_panel_name_x, y, LAUNCH_ORDER, FONT_OTHER);
        label.alpha = alpha;
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        label.scale_y = launch_panel_name_scale;
        label.scale_x = launch_panel_name_scale;
        label_draw(&label);
        Sprite sprite;
        if (row->value > row->low) {
            sprite_init(&sprite, LAUNCH_ARROW_IMAGE, launch_panel_left_arrow_x,
                        y + launch_panel_value_dy, LAUNCH_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = alpha;
            sprite.angle = -QUARTER_TURN_RADIANS;
            sprite.scale_y = launch_panel_arrow_scale;
            sprite.scale_x = launch_panel_arrow_scale;
            sprite_queue(&sprite);
        }
        if (row->value < row->high) {
            sprite_init(&sprite, LAUNCH_ARROW_IMAGE, launch_panel_right_arrow_x,
                        y + launch_panel_value_dy, LAUNCH_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = alpha;
            sprite.angle = QUARTER_TURN_RADIANS;
            sprite.scale_y = launch_panel_arrow_scale;
            sprite.scale_x = launch_panel_arrow_scale;
            sprite_queue(&sprite);
        }
        char figures[0x100];
        sprintf(figures, LAUNCH_SETTING_FORMAT_TEXT, row->value);
        label_init_alpha_first(&label, figures, launch_panel_value_x,
                               y + launch_panel_value_dy, LAUNCH_ORDER,
                               FONT_OTHER);
        label.alpha = alpha;
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        label.scale_y = 1.0F;
        label.scale_x = 1.0F;
        label_draw(&label);
        if (i == selected) {
            float pulse = (sin((float)system_state.frame_count /
                               launch_panel_cursor_period * TURN_RADIANS) +
                           1.0F) *
                              (1.0F - launch_panel_cursor_floor) * 127.5F +
                          launch_panel_cursor_floor * 255.0F;
            sprite_init(&sprite, LAUNCH_CURSOR_IMAGE, launch_panel_value_x,
                        y + launch_panel_value_dy, LAUNCH_ORDER + 1);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.angle = 0.0F;
            sprite.scale_x = launch_panel_cursor_scale_x;
            sprite.scale_y = launch_panel_cursor_scale_y;
            Vector color = {129.0F, 129.0F, 255.0F, pulse};
            sprite.color = color_pack(&color.x);
            sprite.alpha = alpha;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
    }
}

int LaunchPanel::input(int pad)
{
    if (steps_left > 0) {
        if (--steps_left == 0) {
            LaunchData data;
            launch_settings_keep(rows);
            launch_data_fill(this, &data);
            sound_system_stop();
            if (language != LANGUAGE_JAPANESE) {
                XLaunchNewImageA(LAUNCH_PATH_TEXT, &data);
            } else {
                XLaunchNewImageA(LAUNCH_JAPANESE_PATH_TEXT, &data);
            }
        }
        return LAUNCH_PHASE_PANEL;
    }
    int pressed = pads[pad].pressed;
    if (pressed & (PAD_BACK | PAD_B)) {
        return LAUNCH_PHASE_EMPTY;
    }
    if ((pressed & PAD_A) || (pressed & PAD_START)) {
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, LAUNCH_FADE_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        steps_left = LAUNCH_FADE_STEPS;
    } else if ((pressed & PAD_WAY_UP) && selected > 0) {
        selected--;
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    } else if ((pressed & PAD_WAY_DOWN) && selected < LAUNCH_PANEL_ROWS - 1) {
        selected++;
        bank_sound_start(MENU_MOVE_SOUND, SOUND_NO_UNIT);
    } else {
        bounded_value_step(pad, &rows[selected]);
    }
    return LAUNCH_PHASE_PANEL;
}

void LaunchPanel::reset()
{
    selected = 0;
    steps_left = 0;
    rows[0].value = system_save.launch_settings[0];
    rows[1].value = system_save.launch_settings[1];
}

// fill data with the hand-over to the title, which carries panel's settings
void launch_data_fill(LaunchPanel *panel, LaunchData *data)
{
    SettingsHandover handover;
    strcpy(handover.path, RETURN_PATH_TEXT);
    memmove(handover.ramp, gamma_ramp.red, sizeof(handover.ramp));
    handover.unk_100 = 0;
    handover.port = player_pads[0];
    handover.settings[0] = panel->rows[0].value;
    handover.settings[1] = panel->rows[1].value;
    handover.effects_attenuation =
        channel_attenuation((float)system_save.effects_level * 2.0F);
    unsigned int flags = (handover.port << LAUNCH_FLAGS_PORT_SHIFT) |
                         (language << LAUNCH_FLAGS_LANGUAGE_SHIFT);
    if (!saved_game.player_kept) {
        flags |= LAUNCH_FLAGS_NO_SLOT;
    } else {
        flags |= last_saved_slot;
    }
    handover.flags = flags;
    memset(data, 0, sizeof(LaunchData));
    data->payload.settings = handover;
    data->kind = LAUNCH_SETTINGS;
}

void title_launch_draw(LaunchPhase *phase)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    title_launch_title_queue(phase);
    title_launch_prompt_queue(phase);
    title_launch_heading_draw(phase);
    title_launch_lines_draw(phase);
    for (unsigned int i = 0; i < LAUNCH_PHASES; i++) {
        title_launch_parts[i]->draw(title_launch_fade(phase));
    }
}

// the opening fade starts at zero only if the initial wait matches
// launch_phase_waits[LAUNCH_PHASE_EMPTY][LAUNCH_PHASE_PANEL]
#define LAUNCH_OPEN_STEPS 20
#define LAUNCH_OPEN_MUSIC_FRAMES 10

// the banner's images, each for the field of BannerImages it names
#define LAUNCH_BANNER_IMAGE 0x75d
#define LAUNCH_BANNER_BACK_IMAGE 0x761
#define LAUNCH_BANNER_BESIDE_IMAGE 0x760
#define LAUNCH_BANNER_EDGE_IMAGE 0x763
#define LAUNCH_BANNER_INNER_EDGE_IMAGE 0x762

void title_launch_start(LaunchPhase *phase)
{
    phase->current = LAUNCH_PHASE_EMPTY;
    phase->wait = LAUNCH_OPEN_STEPS;
    phase->next = LAUNCH_PHASE_PANEL;
    BannerImages images = {LAUNCH_BANNER_IMAGE, LAUNCH_BANNER_BACK_IMAGE,
                           LAUNCH_BANNER_BESIDE_IMAGE, LAUNCH_BANNER_EDGE_IMAGE,
                           LAUNCH_BANNER_INNER_EDGE_IMAGE};
    menu_banner_start(&images, title_launch_banner_inset);
    for (unsigned int i = 0; i < LAUNCH_PHASES; i++) {
        title_launch_parts[i]->reset();
    }
    music_play_fading_in(TITLE_LAUNCH_MUSIC, 100, LAUNCH_OPEN_MUSIC_FRAMES);
    if (language == LANGUAGE_JAPANESE) {
        unsigned short keys[1] = {FRONT_END_KEY};
        key_slots_take(1, keys, KEY_SLOT_UNNAMED);
    }
}

// the title's image in Japanese. the other languages' is the next
#define LAUNCH_TITLE_IMAGE 0x75b

void title_launch_title_queue(LaunchPhase *phase)
{
    static short title_launch_title_x = present_parameters.BackBufferWidth / 2;
    Sprite sprite;
    sprite_init(&sprite, (language != LANGUAGE_JAPANESE) + LAUNCH_TITLE_IMAGE,
                title_launch_title_x, title_launch_title_y, LAUNCH_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = title_launch_fade(phase);
    sprite_queue(&sprite);
}

#define SQUARE(x) ((x) * (x))

#define LAUNCH_PROMPT_IMAGE 0x75e
#define LAUNCH_PROMPT_PULSE_IMAGE 0x75f

void title_launch_prompt_queue(LaunchPhase *phase)
{
    static short title_launch_prompt_x = present_parameters.BackBufferWidth / 2;
    float pulse = (sin((float)system_state.frame_count /
                       title_launch_prompt_period * TURN_RADIANS) +
                   1.0F) *
                      (title_launch_prompt_high - title_launch_prompt_low) *
                      0.5F +
                  title_launch_prompt_low;
    // @hack redundant: nested SQUARE evaluates the same fade four times
    float alpha = SQUARE(SQUARE(title_launch_fade(phase)));
    Sprite sprite;
    sprite_init(&sprite, LAUNCH_PROMPT_IMAGE, title_launch_prompt_x,
                title_launch_prompt_y, LAUNCH_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.scale_y = title_launch_prompt_scale;
    sprite.scale_x = title_launch_prompt_scale;
    sprite_queue(&sprite);
    sprite_init(&sprite, LAUNCH_PROMPT_PULSE_IMAGE, title_launch_prompt_x,
                title_launch_prompt_y, LAUNCH_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha * pulse;
    sprite.scale_y = title_launch_prompt_scale;
    sprite.scale_x = title_launch_prompt_scale;
    sprite_queue(&sprite);
}

#define TITLE_LAUNCH_LINES 5 // under the heading
#define LAUNCH_LINE_TEXT_ID 2 // the first line's

void title_launch_lines_draw(LaunchPhase *phase)
{
    Label label;
    title_launch_lines_scale = language == LANGUAGE_JAPANESE ? 1.0F : 0.95F;
    for (unsigned int i = 0; i < TITLE_LAUNCH_LINES; i++) {
        label_init(&label,
                   text_for(TEXT_ID(LAUNCH_TEXT_GROUP, i + LAUNCH_LINE_TEXT_ID),
                            language),
                   present_parameters.BackBufferWidth + title_launch_lines_dx,
                   title_launch_lines_step * i + title_launch_lines_top,
                   LAUNCH_ORDER,
                   (language != LANGUAGE_JAPANESE) + FONT_FULL_WIDTH);
        label.alpha = title_launch_fade(phase);
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        label.scale_y = title_launch_lines_scale;
        label.scale_x = title_launch_lines_scale;
        label_draw(&label);
    }
}

#define LAUNCH_HEADING_TEXT_ID 1

void title_launch_heading_draw(LaunchPhase *phase)
{
    Label label;
    title_launch_heading_scale = language == LANGUAGE_JAPANESE ? 1.2F : 1.0F;
    label_init(
        &label,
        text_for(TEXT_ID(LAUNCH_TEXT_GROUP, LAUNCH_HEADING_TEXT_ID), language),
        present_parameters.BackBufferWidth + title_launch_heading_dx,
        title_launch_heading_y, LAUNCH_ORDER,
        (language != LANGUAGE_JAPANESE) + FONT_FULL_WIDTH);
    label.alpha = title_launch_fade(phase);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    label.scale_y = title_launch_heading_scale;
    label.scale_x = title_launch_heading_scale;
    label_draw(&label);
}

// resume this music on close if a save during play gave saved_game a slot
#define LAUNCH_SLOT_CLOSE_MUSIC 0x25
#define LAUNCH_CLOSE_MUSIC_FRAMES 20

void __stdcall title_launch_next_choose(LaunchPhase *phase, int pad)
{
    phase->next = title_launch_parts[phase->current]->input(pad);
    if (phase->current != phase->next) {
        phase->wait = launch_phase_waits[phase->current][phase->next];
        if (phase->next == LAUNCH_PHASE_EMPTY) {
            if (saved_game.save_slot == SAVED_GAME_NO_SLOT) {
                music_play_fading_in(FRONT_END_MUSIC, 100,
                                     LAUNCH_CLOSE_MUSIC_FRAMES);
            } else {
                music_play_fading_in(LAUNCH_SLOT_CLOSE_MUSIC, 100,
                                     LAUNCH_CLOSE_MUSIC_FRAMES);
            }
            progress_state_fall(&menu_banner.progress.state);
        }
    }
}
