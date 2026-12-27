// draw code for the caption and every options page except the top one

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <xbox.h>
#include <xinput.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_quotient.h"
#include "math/float_word.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "menu/band.h"
#include "menu/message_bar.h"
#include "menu/options.h"
#ifdef NGB_ARM64
#include "flash_step_hooks.h"
#endif
#include "menu/style.h"
#include "menu/transition.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/system_save.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/side_banner.h"
#include "ui/sprite.h"
#include "menu/options_pages/text.inc"
#include "menu/options_pages/values.inc"

#define OPTIONS_TEXTS (2 << TEXT_GROUP_SHIFT)
#define RESET_ROW_TEXT_ID 0x20004
#define LEAVE_ROW_TEXT_ID 0x20005
// a row's help is a text of OPTIONS_TEXTS
#define RESET_HELP_TEXT_ID 0x3a
#define LEAVE_HELP_TEXT_ID 0x3b

// the settings rows. a row's parts are placed from its top left, in pixels
#define FIRST_ROW_Y 112
#define ROW_X 278 // before the row's slide
#define ROW_IMAGE 0x246
#define ROW_SCALE 1.6344538F
#define ROW_RIGHT_IMAGE 0x247
#define ROW_RIGHT_X 389
#define NAME_X 35
#define NAME_Y 19 // the middle of the name and of the value
#define ROW_ORDER 0x1c2
#define NAME_ORDER 0x1c3
// the mark over the cursor's row, stretched to the row's name. its alpha pulses
// between MARK_PULSE_LOW and MARK_PULSE_HIGH, of 255
#define MARK_IMAGE 0xba
#define MARK_WIDTH 90.0F
#define MARK_HEIGHT 32.0F
#define MARK_Y 17
#define MARK_ORDER 0x1c4
#define MARK_PULSE_LOW 128
#define MARK_PULSE_HIGH 255

#define BANNER_IMAGE 0x25b // and its second part, the image after it
#define BANNER_ORDER 0x1b8

#define STREAM_LEVEL_HINT_TEXT_ID 0x44

// how far left the settings rows slide during an INNER_ transition, in pixels
float options_inner_slide_distance = OPTIONS_INNER_SLIDE_DISTANCE_INITIAL;

// a value's x, before its row's slide, in pixels
int options_value_x = OPTIONS_VALUE_X_INITIAL;

int options_row_spacing = OPTIONS_ROW_SPACING_INITIAL; // in pixels

// the widest a row's name and a button slot's action are drawn, in pixels
unsigned short options_name_width = OPTIONS_NAME_WIDTH_INITIAL;

unsigned short options_action_width = OPTIONS_ACTION_WIDTH_INITIAL;

PageRequest options_controller_request;

// subtype of the last controller with a diagram. an unsupported pad reuses that
// diagram. stays zero until a supported pad is replaced
int options_pad_last_subtype = 0;

int options_pad_kind = 0;

void options_controller_lines_draw(Transition *transition,
                                   const PageRequest *request, int subtype);
void options_help_text_id(unsigned short *id);

// options_row_slide for a page of settings, whose rows come in from the left
void options_page_row_slide(Transition *transition, short *offset, float *fade,
                            unsigned int index)
{
    switch (transition->kind) {
    case OPTIONS_TRANSITION_PAGE_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed >= index * OPTIONS_ROW_STAGGER) {
            float left =
                level_clamp(1.0F - (elapsed - index * OPTIONS_ROW_STAGGER) *
                                       (1.0F / OPTIONS_ROW_SLIDE_STEPS));
            *fade = 1.0F - left;
            // @hack redundant: the cast to short before the negation
            *offset = -(short)(options_slide_distance * (left * left));
        } else {
            *offset = -options_slide_distance;
            *fade = 0.0F;
        }
        break;
    }
    case OPTIONS_TRANSITION_INNER_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed >= index * OPTIONS_ROW_STAGGER) {
            float left =
                level_clamp(1.0F - (elapsed - index * OPTIONS_ROW_STAGGER) *
                                       (1.0F / OPTIONS_ROW_SLIDE_STEPS));
            *fade = 1.0F - left;
            *offset =
                -float_to_int(options_inner_slide_distance * (left * left));
        } else {
            *offset = -float_to_int(options_inner_slide_distance);
            *fade = 0.0F;
        }
        break;
    }
    case TRANSITION_LEAVE:
    case OPTIONS_TRANSITION_PAGE_CLOSE: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed >= index * OPTIONS_ROW_STAGGER) {
            float gone = level_clamp((elapsed - index * OPTIONS_ROW_STAGGER) *
                                     (1.0F / OPTIONS_ROW_SLIDE_STEPS));
            *fade = 1.0F - gone;
            // @hack redundant: the cast to short before the negation
            *offset = -(short)(options_slide_distance * (gone * gone));
        } else {
            *offset = 0;
            *fade = 1.0F;
        }
        break;
    }
    case OPTIONS_TRANSITION_INNER_OPEN: {
        unsigned int elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed >= index * OPTIONS_ROW_STAGGER) {
            float gone = level_clamp((elapsed - index * OPTIONS_ROW_STAGGER) *
                                     (1.0F / OPTIONS_ROW_SLIDE_STEPS));
            *fade = 1.0F - gone;
            *offset =
                -float_to_int(options_inner_slide_distance * (gone * gone));
        } else {
            *offset = 0;
            *fade = 1.0F;
        }
        break;
    }
    default:
        *offset = transition->offset;
        *fade = transition->fade_other;
        return;
    }
    if (!options_slide_on) {
        *offset = 0;
    }
}

#ifdef NGB_ARM64
#define LANGUAGE_RESET_ROW (FLASH_STEP_ROW + 1)
#define FLASH_STEP_HELP_TEXT_ID 0x7fff
#else
#define LANGUAGE_RESET_ROW 5
#endif
#define LANGUAGE_MARK_PULSE_LOW 0 // this page's mark pulses down to clear
#define MS_PER_HOUR 3600000
#define MS_PER_MINUTE 60000
#define PLAY_HOURS_MOST 999
#define PLAY_MINUTES_MOST 59
#define EMBLEM_IMAGE 0x25e // plus the emblem
#define EMBLEM_NAME_TEXT_ID (0x14 << TEXT_GROUP_SHIFT) // plus the emblem
#define EMBLEM_Y 18
#define EMBLEM_WIDTH 40 // added to the value's x after the image, in pixels
// how far this page's values stand left of the others', and the widest they are
// drawn, in pixels
#define LANGUAGE_PAGE_VALUE_LEFT 4
#define LANGUAGE_PAGE_VALUE_WIDTH 134.0F

int options_language_step_draw(const PageRequest *request)
{
    unsigned int names[LANGUAGE_PAGE_ROWS] = {
        0x20006, 0x20001, 0x20002,           0x20003,
#ifdef NGB_ARM64
        0x20007, 0,       RESET_ROW_TEXT_ID, LEAVE_ROW_TEXT_ID};
#else
        0x20007, RESET_ROW_TEXT_ID, LEAVE_ROW_TEXT_ID};
#endif
    // by LANGUAGE_
    unsigned int language_names[LANGUAGES] = {0x2001c, 0x2001b, 0x2001d,
                                              0x2001e, 0x2001f, 0x20020};
    unsigned int subtitles_names[] = {0x20017, 0x20016, 0x20017};
    char played[256];
    int result =
        options_page_transition_step(&options_page_transition, request);
    float pulse_level = pulse(options_pulse_steps, MARK_PULSE_HIGH,
                              LANGUAGE_MARK_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    Vector mark_color;
    vector_copy(&mark_color, &menu_base_color);
    mark_color.w = pulse_level * 255.0F;
    options_hint_shown = 1;
    short y = FIRST_ROW_Y;
    Sprite sprite;
    int font = OPTIONS_FONT;
    for (unsigned int i = 0; i < LANGUAGE_PAGE_ROWS; i++) {
        options_hint_pick = request->index >= LANGUAGE_RESET_ROW;
        float alpha;
        short offset;
        options_page_row_slide(&options_page_transition, &offset, &alpha, i);
        short x = offset + ROW_X;
        sprite_init(&sprite, ROW_IMAGE, x, y, ROW_ORDER);
        sprite.scale_x = ROW_SCALE;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, ROW_RIGHT_IMAGE, x + ROW_RIGHT_X, y, ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        int name_y = y + NAME_Y;
        Label label;
#ifdef NGB_ARM64
        const char *name = i == FLASH_STEP_ROW
                               ? "Flash Step"
                               : text_for(names[i], options_text_language);
        label_init(&label, name, x + NAME_X, name_y, NAME_ORDER, font);
#else
        label_init(&label, text_for(names[i], options_text_language),
                   x + NAME_X, name_y, NAME_ORDER, font);
#endif
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        Vector box;
        label_measure(&box, &label);
        if (box.z > options_name_width) {
            label.scale_x = options_name_width / box.z * label.scale_x;
        }
        label.alpha = alpha;
        label_draw(&label);
        if (request->index == i) {
            float width = label.scale_x * box.z;
            sprite.image = MARK_IMAGE;
            sprite.y = y + MARK_Y;
            sprite.order = MARK_ORDER;
            sprite.x = float_to_int(width * 0.5F + box.x);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = width * (1.0F / MARK_WIDTH);
            sprite.scale_y = box.w * (1.0F / MARK_HEIGHT);
            sprite.color = color_pack(&mark_color.x);
            sprite.alpha = alpha;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
        short value_x = offset + options_value_x;
        const char *value;
        switch (i) {
        case PLAY_TIME_ROW: {
            unsigned int time = play_time_total();
            // @hack type: parts[2] holds the hours and minutes as an array,
            // though each can have its own variable
            unsigned short parts[2];
            parts[0] = time / MS_PER_HOUR;
            time -= parts[0] * MS_PER_HOUR;
            parts[1] = time / MS_PER_MINUTE;
            if (parts[0] > PLAY_HOURS_MOST) {
                parts[0] = PLAY_HOURS_MOST;
                parts[1] = PLAY_MINUTES_MOST;
            }
            // @hack redundant: both time fields clamped again
            parts[0] = parts[0] > PLAY_HOURS_MOST ? PLAY_HOURS_MOST : parts[0];
            parts[1] =
                parts[1] > PLAY_MINUTES_MOST ? PLAY_MINUTES_MOST : parts[1];
            sprintf(played, PLAY_TIME_FORMAT_TEXT, parts[0], parts[1]);
            value = played;
            break;
        }
        case LANGUAGE_ROW:
            value = text_for(language_names[options_language],
                             options_text_language);
            break;
        case VOICE_ROW:
            value = text_for(language_names[options_edited.voice_language],
                             options_text_language);
            break;
        case SUBTITLES_ROW:
            value = text_for(subtitles_names[options_edited.subtitles],
                             options_text_language);
            break;
#ifdef NGB_ARM64
        case FLASH_STEP_ROW:
            value = text_for(subtitles_names[ngb::flash_step_edited],
                             options_text_language);
            break;
#endif
        case EMBLEM_ROW: {
            unsigned short emblem = options_edited.emblem;
            value =
                text_for(EMBLEM_NAME_TEXT_ID | emblem, options_text_language);
            if (emblem < EMBLEMS) {
                sprite_init(&sprite, EMBLEM_IMAGE + emblem, value_x,
                            y + EMBLEM_Y, ROW_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
                sprite.alpha = alpha;
                sprite_queue(&sprite);
                value_x += EMBLEM_WIDTH;
            }
            break;
        }
        default:
            value = 0;
            break;
        }
        if (value) {
            label_init(&label, value, value_x - LANGUAGE_PAGE_VALUE_LEFT,
                       name_y, ROW_ORDER, font);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label_measure(&box, &label);
            if (box.z > LANGUAGE_PAGE_VALUE_WIDTH) {
                label.scale_x =
                    (LANGUAGE_PAGE_VALUE_WIDTH / box.z) * label.scale_x;
            }
            label.alpha = alpha;
            label_draw(&label);
        }
#ifdef NGB_ARM64
        // fit eight rows above the caption in the space of seven
        y += options_row_spacing * 7 / LANGUAGE_PAGE_ROWS;
#else
        y += options_row_spacing;
#endif
    }
    return result;
}

#define MUSIC_NAME_TEXT_ID (0x13 << TEXT_GROUP_SHIFT) // plus the music
#define MUSIC_NAME_WIDTH 150.0F
// a gauge's place, from the value's x and the row's top, in pixels
#define GAUGE_X 5
#define GAUGE_Y 6
#define GAUGE_SCALE 0.8F
#define LEVEL_LOW 0.0F
#define LEVEL_HIGH 100.0F

int options_sound_step_draw(const PageRequest *request)
{
    unsigned int names[SOUND_PAGE_ROWS] = {
        0x20008, 0x20009,           0x2000a,
        0x2000b, RESET_ROW_TEXT_ID, LEAVE_ROW_TEXT_ID};
    int result =
        options_page_transition_step(&options_page_transition, request);
    float pulse_level = pulse(options_pulse_steps, MARK_PULSE_HIGH,
                              MARK_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    Vector mark_color;
    vector_copy(&mark_color, &menu_base_color);
    mark_color.w = pulse_level * 255.0F;
    options_hint_shown = 1;
    options_hint_stream_level = request->index == STREAM_LEVEL_ROW;
    short y = FIRST_ROW_Y;
    Sprite sprite;
    int font = OPTIONS_FONT;
    for (unsigned int i = 0; i < SOUND_PAGE_ROWS; i++) {
        options_hint_pick = request->index >= MUSIC_ROW;
        float alpha;
        short offset;
        options_page_row_slide(&options_page_transition, &offset, &alpha, i);
        short x = offset + ROW_X;
        sprite_init(&sprite, ROW_IMAGE, x, y, ROW_ORDER);
        sprite.scale_x = ROW_SCALE;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, ROW_RIGHT_IMAGE, x + ROW_RIGHT_X, y, ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        Label label;
        label_init(&label, text_for(names[i], options_text_language),
                   x + NAME_X, y + NAME_Y, NAME_ORDER, font);
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        Vector box;
        label_measure(&box, &label);
        if (box.z > options_name_width) {
            label.scale_x = options_name_width / box.z * label.scale_x;
        }
        label.alpha = alpha;
        label_draw(&label);
        if (request->index == i) {
            float width = label.scale_x * box.z;
            sprite.image = MARK_IMAGE;
            sprite.y = y + MARK_Y;
            sprite.order = MARK_ORDER;
            sprite.x = float_to_int(width * 0.5F + box.x);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = width * (1.0F / MARK_WIDTH);
            sprite.scale_y = box.w * (1.0F / MARK_HEIGHT);
            sprite.color = color_pack(&mark_color.x);
            sprite.alpha = alpha;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
        short value_x = offset + options_value_x;
        sprite_init(&sprite, OPTIONS_GAUGE_IMAGE, value_x + GAUGE_X,
                    y + GAUGE_Y, NAME_ORDER);
        sprite.alpha = alpha;
        switch (i) {
        case MUSIC_LEVEL_ROW:
            options_gauge_draw(&sprite, LEVEL_LOW, LEVEL_HIGH,
                               options_edited.music_level,
                               SOUND_LEVEL_FORMAT_TEXT, GAUGE_SCALE);
            break;
        case EFFECTS_LEVEL_ROW:
            options_gauge_draw(&sprite, LEVEL_LOW, LEVEL_HIGH,
                               options_edited.effects_level,
                               SOUND_LEVEL_FORMAT_TEXT, GAUGE_SCALE);
            break;
        case STREAM_LEVEL_ROW:
            options_gauge_draw(&sprite, LEVEL_LOW, LEVEL_HIGH,
                               options_edited.stream_sound_level,
                               SOUND_LEVEL_FORMAT_TEXT, GAUGE_SCALE);
            break;
        case MUSIC_ROW:
            // request->ids holds only the music number
            //
            // @hack redundant: cast y + NAME_Y to short before passing it
            label_init(&label,
                       text_for(MUSIC_NAME_TEXT_ID | *request->ids,
                                options_text_language),
                       value_x, (short)(y + NAME_Y), NAME_ORDER, font);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label_measure(&box, &label);
            if (box.z > MUSIC_NAME_WIDTH) {
                label.scale_x = (MUSIC_NAME_WIDTH / box.z) * label.scale_x;
            }
            label.alpha = alpha;
            label_draw(&label);
            break;
        }
        y += options_row_spacing;
    }
    return result;
}

int options_controls_step_draw(const PageRequest *request)
{
    unsigned int names[CONTROLS_PAGE_ROWS] = {
        0x2000c, 0x2000d,           0x2000e,
        0x2000f, RESET_ROW_TEXT_ID, LEAVE_ROW_TEXT_ID};
    unsigned int vibration_names[] = {0x20017, 0x20016};
    unsigned int tilt_names[] = {0x20021, 0x20022};
    unsigned int underwater_stick_names[] = {0x20021, 0x20022};
    int result =
        options_page_transition_step(&options_page_transition, request);
    float pulse_level = pulse(options_pulse_steps, MARK_PULSE_HIGH,
                              MARK_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    Vector mark_color;
    vector_copy(&mark_color, &menu_base_color);
    mark_color.w = pulse_level * 255.0F;
    options_hint_shown = 1;
    short y = FIRST_ROW_Y;
    Sprite sprite;
    int font = OPTIONS_FONT;
    for (unsigned int i = 0; i < CONTROLS_PAGE_ROWS; i++) {
        unsigned int index = request->index;
        if (index >= VIBRATION_ROW && index <= UNDERWATER_STICK_ROW) {
            options_hint_pick = 0;
        } else {
            options_hint_pick = 1;
        }
        float alpha;
        short offset;
        options_page_row_slide(&options_page_transition, &offset, &alpha, i);
        short x = offset + ROW_X;
        sprite_init(&sprite, ROW_IMAGE, x, y, ROW_ORDER);
        sprite.scale_x = ROW_SCALE;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, ROW_RIGHT_IMAGE, x + ROW_RIGHT_X, y, ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        Label label;
        label_init(&label, text_for(names[i], options_text_language),
                   x + NAME_X, y + NAME_Y, NAME_ORDER, font);
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        Vector box;
        label_measure(&box, &label);
        if (box.z > options_name_width) {
            label.scale_x = options_name_width / box.z * label.scale_x;
        }
        label.alpha = alpha;
        label_draw(&label);
        if (request->index == i) {
            float width = label.scale_x * box.z;
            sprite.image = MARK_IMAGE;
            sprite.y = y + MARK_Y;
            sprite.order = MARK_ORDER;
            sprite.x = float_to_int(width * 0.5F + box.x);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = width * (1.0F / MARK_WIDTH);
            sprite.scale_y = box.w * (1.0F / MARK_HEIGHT);
            sprite.color = color_pack(&mark_color.x);
            sprite.alpha = alpha;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
        short value_x = offset + options_value_x;
        const char *value;
        switch (i) {
        case VIBRATION_ROW:
            value = text_for(vibration_names[options_edited.vibration],
                             options_text_language);
            break;
        case TILT_ROW:
            value =
                text_for(tilt_names[options_edited.first_person_tilt_inverted],
                         options_text_language);
            break;
        case UNDERWATER_STICK_ROW:
            value =
                text_for(underwater_stick_names[options_edited
                                                    .underwater_stick_inverted],
                         options_text_language);
            break;
        default:
            value = 0;
            break;
        }
        if (value) {
            label_init(&label, value, value_x, y + NAME_Y, ROW_ORDER, font);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
            label.alpha = alpha;
            label_draw(&label);
        }
        y += options_row_spacing;
    }
    return result;
}

// the controller's page: a frame, the pad's picture, and a row for each button
// slot. places are in pixels, before the page or its rows slide
#define FRAME_X 74
#define FRAME_TOP 90
#define FRAME_BOTTOM 383
#define FRAME_ORDER 0x1c2
#define FRAME_TOP_IMAGE 0x254
#define FRAME_BOTTOM_IMAGE 0x253
#define FRAME_SCALE 1.578125F
#define FRAME_LEFT_IMAGE 0x255
#define FRAME_LEFT_X 24
// the white behind the picture, which fades to clear at its right
#define BACKING_X 66
#define BACKING_WIDTH 311
#define FADING_X 377
#define FADING_WIDTH 93
#define BACKING_HEIGHT 295
#define BACKING_ALPHA 51.0F // of 255
#define BACKING_ORDER 0x1c1
#define CLEAR_WHITE 0x00ffffff // white at an alpha of 0, ARGB
// the pad diagram uses two images. the alternate pad uses a third on Japanese
// consoles
#define PICTURE_X 240
#define PICTURE_TOP_Y 184
#define PICTURE_ORDER 0x1c3
#define WIDE_PICTURE_SCALE 0.8F
#define PICTURE_TOP_IMAGE 0x256
#define PICTURE_BOTTOM_IMAGE 0x257
#define PICTURE_BOTTOM_Y 317
#define ALT_PICTURE_TOP_IMAGE 0x258
#define ALT_PICTURE_BOTTOM_IMAGE 0x259
#define ALT_PICTURE_BOTTOM_Y 318
#define ALT_JAPAN_IMAGE 0x25a
#define ALT_JAPAN_X 27
#define ALT_JAPAN_WIDE_X 22
#define ALT_JAPAN_Y 131
#define ALT_JAPAN_ORDER 0x1c4
// the FIRST_ places are the first row's: the top of its frame, and the middles
// of its action and its buttons. the cursor's row shifts left
#define CONTROLLER_ROW_SPACING 27
#define ROW_FRAME_IMAGE 0x251
#define ROW_FRAME_X 435
#define FIRST_ROW_FRAME_Y 89
#define ROW_FRAME_ORDER 0x1cc
#define ACTION_LABEL_X 493
#define FIRST_ACTION_Y 104
#define ACTION_ORDER 0x1cd
#define ACTION_SCALE 0.9F
#define BUTTONS_X 473
#define FIRST_BUTTONS_Y 103
#define BUTTONS_ORDER 0x1cf
#define BUTTON_SPREAD 9 // from BUTTONS_X to either button of a pair
#define PICKED_SHIFT 15
#define HIGHLIGHT_IMAGE 0x252
#define HIGHLIGHT_X 423
#define HIGHLIGHT_RISE 18
#define HIGHLIGHT_ORDER 0x1ce
#define DOT_IMAGE 0xb8
#define DOT_X 438
#define DOT_Y 12
#define DOT_ORDER 0x1cf
// the dot and the highlight pulse between these alphas, of 255
#define DOT_PULSE_LOW 50
#define DOT_PULSE_HIGH 200

int options_controller_step_draw(const PageRequest *request)
{
    int action_names[BUTTON_ACTIONS] = {0x2002d, 0x20029, 0x2002a, 0x20028,
                                        0x20027, 0x20025, 0x20026, 0x2002b,
                                        0x2002c, 0x2002e, 0x2002f};
    // by row, as button_images is. a pair's image isn't read
    int slots[BUTTON_SLOTS] = {X_SLOT,
                               Y_SLOT,
                               B_SLOT,
                               A_SLOT,
                               B_Y_SLOT,
                               A_X_SLOT,
                               LEFT_TRIGGER_SLOT,
                               RIGHT_TRIGGER_SLOT,
                               BLACK_SLOT,
                               WHITE_SLOT};
    int button_images[BUTTON_SLOTS] = {
        BUTTON_X_IMAGE,     BUTTON_Y_IMAGE,    BUTTON_B_IMAGE, BUTTON_A_IMAGE,
        BUTTON_Y_IMAGE,     BUTTON_X_IMAGE,    BUTTON_L_IMAGE, BUTTON_R_IMAGE,
        BUTTON_BLACK_IMAGE, BUTTON_WHITE_IMAGE};
    int kind = player_pad_kind();
    int result = options_controller_transition_step(
        &options_controller_transition, request);
    options_controller_request = *request;
    float alpha = options_controller_transition.fade_other;
    options_help_mode = OPTIONS_HELP_INNER;
    float pulse_level = pulse(options_pulse_steps, DOT_PULSE_HIGH,
                              DOT_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    Vector backing = {255.0F, 255.0F, 255.0F,
                      options_controller_transition.fade_other * BACKING_ALPHA};
    Vector highlight;
    vector_copy(&highlight, &menu_base_color);
    highlight.w = pulse_level * alpha * 255.0F;
    float picture_scale = system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN
                              ? WIDE_PICTURE_SCALE
                              : 1.0F;
    short frame_x = options_controller_transition.offset + FRAME_X;
    Sprite sprite;
    sprite_init(&sprite, FRAME_TOP_IMAGE, frame_x, FRAME_TOP, FRAME_ORDER);
    sprite.scale_x = FRAME_SCALE;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_BOTTOM_IMAGE, frame_x, FRAME_BOTTOM,
                FRAME_ORDER);
    sprite.scale_x = FRAME_SCALE;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    sprite_init(&sprite, FRAME_LEFT_IMAGE, frame_x - FRAME_LEFT_X, FRAME_TOP,
                FRAME_ORDER);
    sprite.alpha = alpha;
    sprite_queue(&sprite);

    Panel panel;
    panel_init(&panel, options_controller_transition.offset + BACKING_X,
               FRAME_TOP, BACKING_WIDTH, BACKING_HEIGHT);
    unsigned int white = color_pack(&backing.x);
    panel.color = white;
    panel.order = BACKING_ORDER;
    panel_queue(&panel);
    panel_init(&panel, options_controller_transition.offset + FADING_X,
               FRAME_TOP, FADING_WIDTH, BACKING_HEIGHT);
    panel.color_top_right = CLEAR_WHITE;
    panel.color_bottom_left = white;
    panel.color_bottom_right = CLEAR_WHITE;
    panel.blended = 1;
    panel.color = white;
    panel.order = BACKING_ORDER;
    panel_queue(&panel);

    short x = options_controller_transition.offset + PICTURE_X;
    if (kind != options_pad_kind) {
        if (options_pad_kind == XINPUT_DEVSUBTYPE_GC_GAMEPAD ||
            options_pad_kind == XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT) {
            options_pad_last_subtype = options_pad_kind;
        }
        options_pad_kind = kind;
    }
    int subtype;
    if (options_pad_kind != XINPUT_DEVSUBTYPE_GC_GAMEPAD &&
        options_pad_kind != XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT) {
        subtype = options_pad_last_subtype;
    } else {
        subtype = options_pad_kind;
    }
    switch (subtype) {
    case XINPUT_DEVSUBTYPE_GC_GAMEPAD_ALT:
        sprite_init(&sprite, ALT_PICTURE_TOP_IMAGE, x, PICTURE_TOP_Y,
                    PICTURE_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = picture_scale;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, ALT_PICTURE_BOTTOM_IMAGE, x, ALT_PICTURE_BOTTOM_Y,
                    PICTURE_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = picture_scale;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        if (XGetGameRegion() == XC_GAME_REGION_JAPAN) {
            if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
                sprite_init(&sprite, ALT_JAPAN_IMAGE, x - ALT_JAPAN_WIDE_X,
                            ALT_JAPAN_Y, ALT_JAPAN_ORDER);
            } else {
                sprite_init(&sprite, ALT_JAPAN_IMAGE, x - ALT_JAPAN_X,
                            ALT_JAPAN_Y, ALT_JAPAN_ORDER);
            }
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.scale_x = picture_scale;
            sprite.alpha = alpha;
            sprite_queue(&sprite);
        }
        break;
    default:
        sprite_init(&sprite, PICTURE_TOP_IMAGE, x, PICTURE_TOP_Y,
                    PICTURE_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = picture_scale;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, PICTURE_BOTTOM_IMAGE, x, PICTURE_BOTTOM_Y,
                    PICTURE_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = picture_scale;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        break;
    }
    short label_y = FIRST_ACTION_Y;
    int buttons_y = FIRST_BUTTONS_Y;
    short y = FIRST_ROW_FRAME_Y;
    for (int i = 0; i < CONTROLLER_ROWS; i++) {
        short offset;
        float fade;
        options_row_slide(&options_controller_transition, &offset, &fade, i);
        if (request->index == i) {
            offset -= PICKED_SHIFT;
            sprite_init(&sprite, HIGHLIGHT_IMAGE, offset + HIGHLIGHT_X,
                        y - HIGHLIGHT_RISE, HIGHLIGHT_ORDER);
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.color = color_pack(&highlight.x);
            sprite.alpha = fade;
            sprite_queue(&sprite);
            if (i < BUTTON_SLOTS) {
                sprite_init(&sprite, DOT_IMAGE, offset + DOT_X, y + DOT_Y,
                            DOT_ORDER);
                sprite.blend = QUAD_BLEND_ADD_ALPHA;
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.alpha = fade * pulse_level;
                sprite_queue(&sprite);
            }
        }
        sprite_init(&sprite, ROW_FRAME_IMAGE, offset + ROW_FRAME_X, y,
                    ROW_FRAME_ORDER);
        sprite.alpha = fade;
        sprite_queue(&sprite);

        y += CONTROLLER_ROW_SPACING;

        const char *text;
        if (i < BUTTON_SLOTS) {
            text =
                text_for(action_names[options_edited.button_actions[slots[i]]],
                         options_text_language);
        } else {
            text = text_for(RESET_ROW_TEXT_ID, options_text_language);
        }
        Label label;
        if (i != BUTTON_SLOTS) {
            int font = menu_caption_font;
            label_init(&label, text, offset + ACTION_LABEL_X, label_y,
                       ACTION_ORDER, font);
            if (font == FONT_FULL_WIDTH) {
                label.place.y--;
            }
        } else {
            label_init(&label, text, offset + ACTION_LABEL_X, label_y,
                       ACTION_ORDER, OPTIONS_FONT);
        }
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        label.scale_x = label.scale_y = ACTION_SCALE;
        Vector box;
        label_measure(&box, &label);
        if (box.z > options_action_width) {
            label.scale_x *= options_action_width / box.z;
        }
        label.alpha = fade;
        label_draw(&label);
        label_color_reset();
        // @hack redundant: a second measure, into a Vector nothing reads
        Vector drawn;
        label_measure(&drawn, &label);
        label_y += CONTROLLER_ROW_SPACING;
        if (i < BUTTON_SLOTS) {
            if (slots[i] != B_Y_SLOT && slots[i] != A_X_SLOT) {
                sprite_init(&sprite, button_images[i], offset + BUTTONS_X,
                            buttons_y, BUTTONS_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = sprite.scale_y = ACTION_SCALE;
                sprite.alpha = fade;
                sprite_queue(&sprite);
            } else if (slots[i] != B_Y_SLOT) {
                sprite_init(&sprite, BUTTON_X_IMAGE,
                            offset + BUTTONS_X - BUTTON_SPREAD, buttons_y,
                            BUTTONS_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = sprite.scale_y = ACTION_SCALE;
                sprite.alpha = fade;
                sprite_queue(&sprite);
                sprite_init(&sprite, BUTTON_A_IMAGE,
                            offset + BUTTONS_X + BUTTON_SPREAD, buttons_y,
                            BUTTONS_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = sprite.scale_y = ACTION_SCALE;
                sprite.alpha = fade;
                sprite_queue(&sprite);
            } else {
                sprite_init(&sprite, BUTTON_Y_IMAGE,
                            offset + BUTTONS_X - BUTTON_SPREAD, buttons_y,
                            BUTTONS_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = sprite.scale_y = ACTION_SCALE;
                sprite.alpha = fade;
                sprite_queue(&sprite);
                sprite_init(&sprite, BUTTON_B_IMAGE,
                            offset + BUTTONS_X + BUTTON_SPREAD, buttons_y,
                            BUTTONS_ORDER);
                sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
                sprite.scale_x = sprite.scale_y = ACTION_SCALE;
                sprite.alpha = fade;
                sprite_queue(&sprite);
            }
        }
        buttons_y += CONTROLLER_ROW_SPACING;
    }
    options_hint_pick = 1;
    if (request->index < BUTTON_SLOTS) {
        options_controller_lines_draw(&options_controller_transition,
                                      &options_controller_request, subtype);
        options_hint_pick = 0;
    }
    return result;
}

// the white line from the cursor's row to its button on the picture, with a dot
// at the tip. a pair's line forks. two fainter lines cross it, each a pixel off
// at either end
#define LINE_X 423
#define LINE_ORDER 0x1cb
#define GLOW_ALPHA 80.0F // opacity of the fainter lines, out of 255
#define LINES_FADE_STEPS 3
#define LINE_WIDTH 1
#define BRANCH_WIDTH 2
#define BRANCHES 4 // two of B_Y_ROW, then two of A_X_ROW
#define LINE_DOT_ORDER 0x1cc
#define LINE_DOT_SCALE 0.7F

void options_controller_lines_draw(Transition *transition,
                                   const PageRequest *request, int subtype)
{
    // the x and y of each row's button on the picture, and of each branch's
    // start. alt_ is for the alternate pad's picture, and wide_ for a
    // widescreen
    short line_ends[2 * BUTTON_SLOTS] = {296, 164, 296, 147, 318, 154, 318,
                                         172, 343, 147, 343, 164, 158, 292,
                                         320, 292, 326, 137, 309, 130};
    short branches[2 * BRANCHES] = {343, 147, 352, 154, 343, 164, 352, 172};
    short wide_line_ends[2 * BUTTON_SLOTS] = {285, 164, 285, 147, 302, 154, 301,
                                              172, 320, 147, 320, 164, 176, 291,
                                              304, 291, 309, 136, 294, 128};
    // @hack type: wide_branches holds the gamepad and alt tables in one struct,
    // filled entry by entry. each can be its own initialised table
    struct {
        short gamepad[2 * BRANCHES];
        short alt[2 * BRANCHES];
    } wide_branches;
    wide_branches.gamepad[0] = 320;
    wide_branches.gamepad[1] = 147;
    wide_branches.gamepad[2] = 329;
    wide_branches.gamepad[3] = 154;
    wide_branches.gamepad[4] = 320;
    wide_branches.gamepad[5] = 164;
    wide_branches.gamepad[6] = 330;
    wide_branches.gamepad[7] = 172;
    short alt_line_ends[2 * BUTTON_SLOTS] = {289, 154, 308, 139, 327, 154, 308,
                                             168, 349, 139, 349, 154, 163, 290,
                                             318, 290, 330, 180, 313, 193};
    short alt_branches[2 * BRANCHES] = {349, 139, 365, 154, 349, 154, 361, 168};
    short wide_alt_line_ends[2 * BUTTON_SLOTS] = {
        278, 154, 295, 139, 311, 154, 295, 168, 339, 139,
        340, 154, 178, 290, 301, 290, 312, 182, 298, 195};
    wide_branches.alt[0] = 339;
    wide_branches.alt[1] = 139;
    wide_branches.alt[2] = 356;
    wide_branches.alt[3] = 154;
    wide_branches.alt[4] = 339;
    wide_branches.alt[5] = 154;
    wide_branches.alt[6] = 353;
    wide_branches.alt[7] = 168;
    // @hack type: drawing bundles alpha, line and the branch table pointer. all
    // three can be separate locals
    struct {
        float alpha;
        ScreenLine line;
        short *branches;
    } drawing;
    ScreenLine &line = drawing.line;
    Sprite sprite;
    Vector color;
    // the lines come in at the end of an open, and are gone early in a close
    if (transition->kind == OPTIONS_TRANSITION_INNER_OPEN) {
        if (transition->remaining <= LINES_FADE_STEPS) {
            drawing.alpha = 1.0F - FLOAT_QUOTIENT(transition->remaining,
                                                  (float)LINES_FADE_STEPS);
        } else {
            drawing.alpha = 0.0F;
        }
    } else if (transition->kind == OPTIONS_TRANSITION_INNER_CLOSE ||
               transition->kind == TRANSITION_LEAVE) {
        short elapsed = TRANSITION_STEPS - transition->remaining;
        if (elapsed <= LINES_FADE_STEPS) {
            drawing.alpha =
                1.0F - FLOAT_QUOTIENT(elapsed, (float)LINES_FADE_STEPS);
        } else {
            drawing.alpha = 0.0F;
        }
    } else {
        drawing.alpha = 1.0F;
    }
    drawing.alpha *= transition->fade_other;
    color.x = 255.0F;
    color.y = 255.0F;
    color.z = 255.0F;
    color.w = drawing.alpha * 255.0F;
    Vector glow;
    glow.x = 255.0F;
    glow.y = 255.0F;
    glow.z = 255.0F;
    glow.w = drawing.alpha * GLOW_ALPHA;
    // pulse's level (ui/pulse.h) over 255, but with a division by 10.0F where
    // pulse multiplies by 0.1F
    int period = steps_per_second;
    int phase = options_pulse_steps % (period * 2);
    float rate = (float)(DOT_PULSE_HIGH - DOT_PULSE_LOW) / period;
    int distance = phase - period > 0 ? phase - period : -(phase - period);
    float pulse = FLOAT_QUOTIENT(
        (int)(FLOAT_QUOTIENT(((distance * rate + DOT_PULSE_LOW) * 10.0F + 5.0F),
                             10.0F)),
        255.0F);
    short *end;
    short *ends;
    // @bug logic: until a pad with a picture has been swapped out, subtype is
    // 0 for a pad without one. the page draws the usual pad's picture for it,
    // with lines to the alternate pad's buttons
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        switch (subtype) {
        case XINPUT_DEVSUBTYPE_GC_GAMEPAD:
            end = &wide_line_ends[request->index * 2];
            drawing.branches = wide_branches.gamepad;
            ends = wide_line_ends;
            break;
        default:
            end = &wide_alt_line_ends[request->index * 2];
            drawing.branches = wide_branches.alt;
            ends = wide_alt_line_ends;
            break;
        }
    } else {
        switch (subtype) {
        case XINPUT_DEVSUBTYPE_GC_GAMEPAD:
            end = &line_ends[request->index * 2];
            drawing.branches = branches;
            ends = line_ends;
            break;
        default:
            end = &alt_line_ends[request->index * 2];
            drawing.branches = alt_branches;
            ends = alt_line_ends;
            break;
        }
    }
    int white = (int)color.w << 24 | CLEAR_WHITE;
    line.color = line.color_end = white;
    line.x0 = LINE_X;
    line.y0 = request->index * CONTROLLER_ROW_SPACING + FIRST_BUTTONS_Y;
    line.x1 = end[0];
    line.y1 = end[1];
    line.blend = QUAD_BLEND_ALPHA;
    line.blended = 0;
    line.width = LINE_WIDTH;
    line.order = LINE_ORDER;
    quad_queue_line(&quad_queue, &line);
    line.y0--;
    line.y1++;
    line.color = line.color_end =
        (unsigned int)FLOAT_WORD(glow.w) << 24 | CLEAR_WHITE;
    quad_queue_line(&quad_queue, &line);
    line.y0 += 2;
    line.y1 -= 2;
    quad_queue_line(&quad_queue, &line);
    // @hack redundant: both branches set in full, though only the first
    // needs a width and colour. A_X_ROW packs white again
    if (request->index == B_Y_ROW) {
        line.color = line.color_end = white;
        line.x0 = drawing.branches[0];
        line.y0 = drawing.branches[1];
        line.x1 = ends[2 * Y_ROW];
        line.y1 = ends[2 * Y_ROW + 1];
        line.blend = QUAD_BLEND_ALPHA;
        line.blended = 0;
        line.width = BRANCH_WIDTH;
        line.order = LINE_ORDER;
        quad_queue_line(&quad_queue, &line);
        sprite_init(&sprite, DOT_IMAGE, ends[2 * Y_ROW], ends[2 * Y_ROW + 1],
                    LINE_DOT_ORDER);
        drawing.alpha *= pulse;
        sprite.alpha = drawing.alpha;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = LINE_DOT_SCALE;
        sprite_queue(&sprite);
        line.color = line.color_end = white;
        line.x0 = drawing.branches[2];
        line.y0 = drawing.branches[3];
        line.x1 = ends[2 * B_ROW];
        line.y1 = ends[2 * B_ROW + 1];
        line.blend = QUAD_BLEND_ALPHA;
        line.blended = 0;
        line.width = BRANCH_WIDTH;
        line.order = LINE_ORDER;
        quad_queue_line(&quad_queue, &line);
        sprite_init(&sprite, DOT_IMAGE, ends[2 * B_ROW], ends[2 * B_ROW + 1],
                    LINE_DOT_ORDER);
        sprite.alpha = drawing.alpha;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = LINE_DOT_SCALE;
        sprite_queue(&sprite);
    } else if (request->index == A_X_ROW) {
        line.color = line.color_end = color_pack(&color.x);
        line.x0 = drawing.branches[4];
        line.y0 = drawing.branches[5];
        line.x1 = ends[2 * X_ROW];
        line.y1 = ends[2 * X_ROW + 1];
        line.blend = QUAD_BLEND_ALPHA;
        line.blended = 0;
        line.width = BRANCH_WIDTH;
        line.order = LINE_ORDER;
        quad_queue_line(&quad_queue, &line);
        sprite_init(&sprite, DOT_IMAGE, ends[2 * X_ROW], ends[2 * X_ROW + 1],
                    LINE_DOT_ORDER);
        drawing.alpha *= pulse;
        sprite.alpha = drawing.alpha;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = LINE_DOT_SCALE;
        sprite_queue(&sprite);
        line.color = line.color_end = color_pack(&color.x);
        line.x0 = drawing.branches[6];
        line.y0 = drawing.branches[7];
        line.x1 = ends[2 * A_ROW];
        line.y1 = ends[2 * A_ROW + 1];
        line.blend = QUAD_BLEND_ALPHA;
        line.blended = 0;
        line.width = BRANCH_WIDTH;
        line.order = LINE_ORDER;
        quad_queue_line(&quad_queue, &line);
        sprite_init(&sprite, DOT_IMAGE, ends[2 * A_ROW], ends[2 * A_ROW + 1],
                    LINE_DOT_ORDER);
        sprite.alpha = drawing.alpha;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = LINE_DOT_SCALE;
        sprite_queue(&sprite);
    } else {
        sprite_init(&sprite, DOT_IMAGE, end[0], end[1], LINE_DOT_ORDER);
        drawing.alpha *= pulse;
        sprite.alpha = drawing.alpha;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = LINE_DOT_SCALE;
        sprite_queue(&sprite);
    }
}

int options_screen_page_step_draw(const PageRequest *request)
{
    unsigned int narrow_names[NARROW_SCREEN_PAGE_ROWS] = {0x20011,
                                                          LEAVE_ROW_TEXT_ID};
    unsigned int wide_names[WIDE_SCREEN_PAGE_ROWS] = {
        0x20011, 0x20015, RESET_ROW_TEXT_ID, LEAVE_ROW_TEXT_ID};
    unsigned int full_width_names[] = {0x20023, 0x20024};
    int result =
        options_page_transition_step(&options_page_transition, request);
    int rows;
    unsigned int *names;
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        rows = WIDE_SCREEN_PAGE_ROWS;
        names = wide_names;
    } else {
        rows = NARROW_SCREEN_PAGE_ROWS;
        names = narrow_names;
    }
    float pulse_level = pulse(options_pulse_steps, MARK_PULSE_HIGH,
                              MARK_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    Vector mark_color;
    vector_copy(&mark_color, &menu_base_color);
    mark_color.w = pulse_level * 255.0F;
    // @hack redundant: the loop stores options_hint_pick again for every row
    options_hint_pick = 1;
    options_hint_shown = 1;
    short y = FIRST_ROW_Y;
    Sprite sprite;
    int font = OPTIONS_FONT;
    for (int i = 0; i < rows; i++) {
        if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
            options_hint_pick = request->index != FULL_WIDTH_ROW;
        } else {
            options_hint_pick = 1;
        }
        float alpha;
        short offset;
        options_page_row_slide(&options_page_transition, &offset, &alpha, i);
        short x = offset + ROW_X;
        sprite_init(&sprite, ROW_IMAGE, x, y, ROW_ORDER);
        sprite.scale_x = ROW_SCALE;
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        sprite_init(&sprite, ROW_RIGHT_IMAGE, x + ROW_RIGHT_X, y, ROW_ORDER);
        sprite.alpha = alpha;
        sprite_queue(&sprite);
        Label label;
        label_init(&label, text_for(names[i], options_text_language),
                   x + NAME_X, y + NAME_Y, NAME_ORDER, font);
        label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        Vector box;
        label_measure(&box, &label);
        if (box.z > options_name_width) {
            label.scale_x = options_name_width / box.z * label.scale_x;
        }
        label.alpha = alpha;
        label_draw(&label);
        if (request->index == i) {
            float width = label.scale_x * box.z;
            sprite.image = MARK_IMAGE;
            sprite.y = y + MARK_Y;
            sprite.order = MARK_ORDER;
            sprite.x = float_to_int(width * 0.5F + box.x);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_x = width * (1.0F / MARK_WIDTH);
            sprite.scale_y = box.w * (1.0F / MARK_HEIGHT);
            sprite.color = color_pack(&mark_color.x);
            sprite.alpha = alpha;
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite_queue(&sprite);
        }
        if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
            short value_x = offset + options_value_x;
            const char *value;
            switch (i) {
            case FULL_WIDTH_ROW:
                value = text_for(full_width_names[options_edited.full_width],
                                 options_text_language);
                break;
            default:
                value = 0;
                break;
            }
            if (value) {
                label_init(&label, value, value_x, y + NAME_Y, ROW_ORDER, font);
                label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
                label.alpha = alpha;
                label_draw(&label);
            }
        }
        y += options_row_spacing;
    }
    return result;
}

// the second image stands turned a quarter round at the foot of the screen
#define BANNER_SCALE 1.174F
#define BANNER_SECOND_X 600
#define BANNER_SECOND_Y 480

int options_banner_draw(const PageRequest *request)
{
    options_help_mode = OPTIONS_HELP_INNER;
    options_hint_pick = 0;
    options_hint_shown = 0;
    Sprite sprite;
    sprite_init(&sprite, BANNER_IMAGE, 0, 0, BANNER_ORDER);
    sprite.scale_x = sprite.scale_y = BANNER_SCALE;
    sprite_queue(&sprite);
    sprite_init(&sprite, BANNER_IMAGE + 1, BANNER_SECOND_X, BANNER_SECOND_Y,
                BANNER_ORDER);
    sprite.scale_x = sprite.scale_y = BANNER_SCALE;
    sprite.angle = QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
    return 0;
}

// the gauges' page: each row on a black strip that fades out at both ends.
// places are in pixels
#define GAUGES 3 // the rows with a gauge, which come first
#define FIRST_STRIP_Y 326
#define STRIP_HEIGHT 24
#define STRIP_SPACING 25
#define STRIP_EDGE_WIDTH 184
#define STRIP_MIDDLE_WIDTH 352
#define STRIP_ORDER 0x1c2
#define STRIP_ALPHA 128.0F // of 255
#define GAUGES_NAME_RIGHT 310
#define GAUGES_NAME_Y 12
#define GAUGES_NAME_ORDER 0x1cc
#define GAUGES_NAME_WIDTH 240.0F
#define GAUGES_MARK_ORDER 0x1cd
#define GAUGES_GAUGE_X 377
#define GAUGES_GAUGE_RISE 11 // above the name's middle
#define GAUGES_GAUGE_ORDER 0x1cc
// the ends of the gauges. a gauge shows what settings_apply makes of its
// setting (save/system_save.h)
#define GAMMA_LOW 1.0F
#define GAMMA_HIGH 2.0F
#define BRIGHTNESS_LOW (-50.0F)
#define BRIGHTNESS_HIGH 50.0F
#define CONTRAST_LOW (-10.0F)
#define CONTRAST_HIGH 10.0F

int options_gauges_step_draw(const PageRequest *request)
{
    unsigned int names[GAUGES_ROWS] = {0x20012, 0x20013, 0x20014,
                                       RESET_ROW_TEXT_ID, LEAVE_ROW_TEXT_ID};
    int result =
        options_gauges_transition_step(&options_gauges_transition, request);
    float level = options_gauges_transition.fade_other;
    // this page has no header to advance the pulse
    float pulse_level = pulse(options_pulse_steps++, MARK_PULSE_HIGH,
                              MARK_PULSE_LOW, steps_per_second) *
                        (1.0F / 255.0F);
    Vector mark_color;
    vector_copy(&mark_color, &menu_base_color);
    mark_color.w = pulse_level * 255.0F;
    options_help_mode = OPTIONS_HELP_INNER;
    options_hint_pick = 0;
    options_hint_shown = 0;
    side_banner_queue(BANNER_IMAGE, level, BANNER_ORDER, 0);
    int y = FIRST_STRIP_Y;
    int i = 0;
    Panel panel;
    Sprite sprite;
    panel.width = STRIP_EDGE_WIDTH;
    panel.blended = 1;
    panel.height = STRIP_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.order = STRIP_ORDER;
    for (; i < sizeof names / sizeof names[0]; i++) {
        short offset;
        float fade;
        options_row_slide(&options_gauges_transition, &offset, &fade, i);
        Vector shade = {0.0F, 0.0F, 0.0F, fade * STRIP_ALPHA};
        panel.x = offset;
        panel.y = y;
        panel.color = 0;
        panel.color_top_right = color_pack(&shade.x);
        panel.color_bottom_left = 0;
        panel.color_bottom_right = color_pack(&shade.x);
        panel_queue(&panel);
        // @hack redundant: y stored again for the next two panels and the
        // colour repeated for the third
        panel.color_top_right = panel.color_bottom_left =
            panel.color_bottom_right = OPAQUE_BLACK;
        panel.x = offset + STRIP_EDGE_WIDTH;
        panel.y = y;
        panel.width = STRIP_MIDDLE_WIDTH;
        panel.blended = 0;
        panel.color = color_pack(&shade.x);
        panel_queue(&panel);
        panel.x = offset + STRIP_EDGE_WIDTH + STRIP_MIDDLE_WIDTH;
        panel.y = y;
        panel.width = STRIP_EDGE_WIDTH;
        panel.color = color_pack(&shade.x);
        panel.color_top_right = 0;
        panel.color_bottom_left = color_pack(&shade.x);
        panel.color_bottom_right = 0;
        panel.blended = 1;
        panel_queue(&panel);
        Label label;
        label_init_alpha_first(&label,
                               text_for(names[i], options_text_language),
                               offset + GAUGES_NAME_RIGHT, y + GAUGES_NAME_Y,
                               GAUGES_NAME_ORDER, OPTIONS_FONT);
        short name_y = y + GAUGES_NAME_Y;
        // @hack redundant: label_init_alpha_first already set scale_x to 1
        label.scale_x = 1.0F;
        label.anchor = ANCHOR(ANCHOR_END, ANCHOR_MIDDLE);
        label.alpha = fade;
        Vector box;
        label_measure(&box, &label);
        if (box.z > GAUGES_NAME_WIDTH) {
            label.scale_x = (GAUGES_NAME_WIDTH / box.z) * label.scale_x;
        }
        label_draw(&label);
        if (request->index == i) {
            // @bug logic: the box is measured at the label's scale, and is
            // then scaled by it again. a narrowed name's mark is too narrow,
            // and stands right of the name's middle
            label_measure(&box, &label);
            float width = box.z * label.scale_x;
            sprite.shade = 1.0F;
            sprite.angle = 0.0F;
            sprite.image = MARK_IMAGE;
            sprite.y = name_y;
            sprite.order = GAUGES_MARK_ORDER;
            sprite.flip_x = SPRITE_UNFLIPPED;
            sprite.flip_y = SPRITE_UNFLIPPED;
            sprite.x = float_to_int(box.x - width * 0.5F);
            sprite.scale_x = width * (1.0F / MARK_WIDTH);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_y = box.w * (1.0F / MARK_HEIGHT);
            sprite.color = color_pack(&mark_color.x);
            sprite.blend = QUAD_BLEND_ADD_ALPHA;
            sprite.alpha = fade;
            sprite_queue(&sprite);
        }
        if (i < GAUGES) {
            float value;
            float low;
            float high;
            const char *format;
            switch (i) {
            case GAMMA_ROW:
                value = options_edited.gamma_setting * 0.1F + 1.0F;
                low = GAMMA_LOW;
                high = GAMMA_HIGH;
                format = GAMMA_FORMAT_TEXT;
                break;
            case BRIGHTNESS_ROW:
                value = options_edited.brightness_setting * 5.0F - 50.0F;
                low = BRIGHTNESS_LOW;
                high = BRIGHTNESS_HIGH;
                format = OFFSET_FORMAT_TEXT;
                break;
            case CONTRAST_ROW:
                value = options_edited.contrast_setting * 0.5F - 10.0F;
                low = CONTRAST_LOW;
                high = CONTRAST_HIGH;
                format = OFFSET_FORMAT_TEXT;
                break;
            }
            sprite_init(&sprite, OPTIONS_GAUGE_IMAGE, offset + GAUGES_GAUGE_X,
                        name_y - GAUGES_GAUGE_RISE, GAUGES_GAUGE_ORDER);
            sprite.alpha = fade;
            options_gauge_draw(&sprite, low, high, value, format, 1.0F);
        }
        y += STRIP_SPACING;
    }
    return result;
}

// the text page. a text that isn't Japanese scrolls up a pixel every
// SCROLL_EVERY steps, and comes round again at SCROLL_START. it fades out over
// TEXT_FADE_SPAN pixels past TEXT_FADE_TOP and TEXT_FADE_BOTTOM
#define TEXT_PAGE_TEXT_ID 0x2004c
#define SCROLL_EVERY 3
#define SCROLL_WAIT 3 // in seconds, before the scroll starts
#define SCROLL_START 300
#define SCROLL_END (-840)
#define SCROLL_JAPANESE 30
#define TEXT_X 310
#define TEXT_Y 100
#define TEXT_FADE_TOP 100
#define TEXT_FADE_BOTTOM 360
#define JAPANESE_TEXT_Y 90
#define JAPANESE_FADE_TOP 60
#define JAPANESE_FADE_BOTTOM 420
#define TEXT_ORDER 0x1c2
#define TEXT_SCALE 0.8F
#define TEXT_WIDTH 360.0F
#define TEXT_FADE_SPAN 10
// the text is measured with fewer lines than it is drawn with
#define MEASURED_LINES 39
#define JAPANESE_MEASURED_LINES 15
#define TEXT_LINES 45
#define JAPANESE_TEXT_LINES 18
#define HEIGHT_PAST_LINES 15

int options_text_step_draw(const PageRequest *request)
{
    int result =
        options_page_transition_step(&options_page_transition, request);
    float level = options_page_transition.fade_other;
    unsigned short top;
    int fade_top;
    int fade_bottom;
    options_hint_pick = 0;
    options_hint_shown = 1;
    if (options_text_language != TEXT_JAPANESE) {
        if (options_text_steps++ > steps_per_second * SCROLL_WAIT &&
            options_text_steps % SCROLL_EVERY == 0) {
            if (--options_text_scroll < SCROLL_END) {
                options_text_scroll = SCROLL_START;
            }
        }
        top = TEXT_Y;
        fade_top = TEXT_FADE_TOP;
        fade_bottom = TEXT_FADE_BOTTOM;
    } else {
        top = JAPANESE_TEXT_Y;
        fade_top = JAPANESE_FADE_TOP;
        fade_bottom = JAPANESE_FADE_BOTTOM;
        options_text_scroll = SCROLL_JAPANESE;
    }
    const char *text = text_for(TEXT_PAGE_TEXT_ID, options_text_language);
    if (!text) {
        return result;
    }
    Label label;
    Vector box;
    label_init(&label, text, 0, 0, TEXT_ORDER, menu_caption_font);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_y = TEXT_SCALE;
    label.scale_x = TEXT_SCALE;
    label.line_limit = options_text_language != TEXT_JAPANESE
                           ? MEASURED_LINES
                           : JAPANESE_MEASURED_LINES;
    unsigned short lines = label_measure(&box, &label);
    // @hack redundant: discard the height of all lines after HEIGHT_PAST_LINES
    float_to_int(floor((double)(lines - HEIGHT_PAST_LINES) *
                       font_char_height(menu_caption_font)));
    label_init(&label, text, TEXT_X, options_text_scroll + top, TEXT_ORDER,
               menu_caption_font);
    label.alpha = level;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_y = TEXT_SCALE;
    label.scale_x = TEXT_SCALE;
    if (box.z > TEXT_WIDTH) {
        label.scale_x *= TEXT_WIDTH / box.z;
    }
    label.line_limit = options_text_language != TEXT_JAPANESE
                           ? TEXT_LINES
                           : JAPANESE_TEXT_LINES;
    label.more = 0;
    label.fades = 1;
    label.fade_top = fade_top;
    label.fade_bottom = fade_bottom;
    label.fade_span = TEXT_FADE_SPAN;
    label_draw(&label);
    return result;
}

// the caption: a band along the foot of the screen, with a tab at its left.
// places are in pixels, before the caption's drop. CAPTION_BAND_HEIGHT and
// TAB_LINE_RISE count up from the foot, and the rest down from the top
#define CAPTION_BAND_HEIGHT 64
#define BAND_LINE_X 164
#define BAND_LINE_WIDTH 557
#define CAPTION_LINE_HEIGHT 2
#define TAB_WIDTH 150
#define TAB_HEIGHT 22
#define TAB_LINE_RISE 87
#define TAB_TRIM_Y 393
#define CAPTION_ORDER 0x1c2
#define CAPTION_SHADE 0x7f000000
#define CAPTION_TRIM 0x7fbfa640
#define TAB_END_IMAGE 0x24e
#define TAB_END_COLOR 0xffbfa640
#define TAB_IMAGE 0x24f
#define TAB_IMAGE_X 44
#define TAB_IMAGE_Y 401
#define TAB_IMAGE_ORDER 0x1cc
#define TAB_IMAGE_COLOR 0x80bfa640
// the hint, by its bottom right corner
#define HINT_X 663
#define HINT_Y 415
#define HINT_ORDER 0x1cc
#define HINT_SCALE 0.75F
#define HINT_ALPHA 0.9F
// the message, by its top left corner
#define MESSAGE_X 90
#define MESSAGE_Y 420
#define MESSAGE_ORDER 0x1e0
// in Japanese, MESSAGE_PREFIX_TEXT replaces its own byte count at the start of
// the message. draw the prefix one pixel lower in OPTIONS_FONT
#define PREFIXED_MESSAGE_TEXT_ID 0x20035
// a message that shows for as long as it is asked for. no page asks for it
#define HELD_MESSAGE 1

int options_caption_step_draw(PromptRequest *request)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    int result =
        options_caption_transition_step(&options_caption_transition, request);
    Panel panel;
    Transition *caption = &options_caption_transition;
    short y = caption->drop + present_parameters.BackBufferHeight;
    panel_fill_queue(&panel, 0, y, present_parameters.BackBufferWidth,
                     CAPTION_BAND_HEIGHT, CAPTION_SHADE,
                     ANCHOR(ANCHOR_START, ANCHOR_END), CAPTION_ORDER);
    short band_top = y - CAPTION_BAND_HEIGHT;
    panel_fill_queue(&panel, BAND_LINE_X, band_top, BAND_LINE_WIDTH,
                     CAPTION_LINE_HEIGHT, CAPTION_TRIM,
                     ANCHOR(ANCHOR_START, ANCHOR_END), CAPTION_ORDER);
    panel_fill_queue(&panel, 0, band_top, TAB_WIDTH, TAB_HEIGHT, CAPTION_SHADE,
                     ANCHOR(ANCHOR_START, ANCHOR_END), CAPTION_ORDER);
    panel_fill_queue(&panel, 0, y - TAB_LINE_RISE, TAB_WIDTH,
                     CAPTION_LINE_HEIGHT, CAPTION_SHADE,
                     ANCHOR(ANCHOR_START, ANCHOR_END), CAPTION_ORDER);
    panel_fill_queue(&panel, 0, caption->drop + TAB_TRIM_Y, TAB_WIDTH,
                     CAPTION_LINE_HEIGHT, CAPTION_TRIM,
                     ANCHOR(ANCHOR_START, ANCHOR_START), CAPTION_ORDER);
    Sprite sprite;
    sprite_init(&sprite, TAB_END_IMAGE, TAB_WIDTH, caption->drop + TAB_TRIM_Y,
                CAPTION_ORDER);
    sprite.color = TAB_END_COLOR;
    sprite_queue(&sprite);
    sprite_init(&sprite, TAB_IMAGE, TAB_IMAGE_X, caption->drop + TAB_IMAGE_Y,
                TAB_IMAGE_ORDER);
    // @hack redundant: the alpha set again to the 1 sprite_init gave it
    sprite.alpha = 1.0F;
    sprite.color = TAB_IMAGE_COLOR;
    sprite_queue(&sprite);

    unsigned short id;
    if (request->message == 0 || request->message == HELD_MESSAGE) {
        options_help_text_id(&id);
    } else {
        options_caption_free = 0;
    }
    int help_shown;
    if (request->message == 0 && options_caption_free && options_page_still) {
        request->message = id;
        help_shown = 1;
    } else {
        help_shown = 0;
    }
    Label label;
    if (request->message != HELD_MESSAGE) {
        short hint_y = caption->drop + HINT_Y;
        const char *hint = 0;
        // with a reset row's help, the hint is PICK_PROMPT_TEXT_ID, whatever
        // options_hint_shown is
        //
        // @bug uninitialized: id is set only for a message of 0 or
        // HELD_MESSAGE. for any other, the hint can go by whatever the stack
        // held
        if (options_hint_stream_level) {
            hint = text_for(STREAM_LEVEL_HINT_TEXT_ID, options_text_language);
        } else if (id == RESET_HELP_TEXT_ID) {
            hint = text_for(PICK_PROMPT_TEXT_ID, options_text_language);
        } else if (options_hint_pick && options_hint_shown) {
            hint = text_for(PICK_PROMPT_TEXT_ID, options_text_language);
        } else if (!options_hint_pick && options_hint_shown) {
            hint = text_for(NO_PICK_PROMPT_TEXT_ID, options_text_language);
        }
        if (hint) {
            label_init(&label, hint, HINT_X, hint_y, HINT_ORDER, OPTIONS_FONT);
            label.scale_x = label.scale_y = HINT_SCALE;
            label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
            label.alpha = HINT_ALPHA;
#ifdef NGB_ARM64
            shape.about(ngb::KeptShape::right);
#endif
            label_draw(&label);
#ifdef NGB_ARM64
            shape.about(ngb::KeptShape::left);
#endif
        }
    }
    if (request->message || options_caption_message.id) {
        unsigned int message;
        if (request->message == HELD_MESSAGE || help_shown) {
            message_bar_show(&options_caption_message, request->message);
            if (help_shown) {
                message = options_caption_message.id | OPTIONS_TEXTS;
            } else {
                message = options_caption_message.id;
            }
        } else {
            if (options_caption_message.id == HELD_MESSAGE) {
                if (options_caption_message.steps) {
                    --options_caption_message.steps;
                    options_caption_message.fade =
                        options_caption_message.steps *
                        (1.0F / MESSAGE_BAR_FADE_STEPS);
                    if (!options_caption_message.steps) {
                        options_caption_message.id = 0;
                    }
                } else {
                    options_caption_message.steps = MESSAGE_BAR_FADE_STEPS;
                }
            } else {
                if (options_caption_message.steps) {
                    --options_caption_message.steps;
                    if (options_caption_message.steps <
                        MESSAGE_BAR_FADE_STEPS) {
                        options_caption_message.fade =
                            options_caption_message.steps *
                            (1.0F / MESSAGE_BAR_FADE_STEPS);
                    } else if (options_caption_message.steps >=
                               MESSAGE_BAR_SHOW_STEPS -
                                   MESSAGE_BAR_FADE_STEPS) {
                        // @hack redundant: (short) narrows the elapsed steps.
                        // fade can use the unsigned difference directly
                        options_caption_message.fade =
                            (short)(MESSAGE_BAR_SHOW_STEPS -
                                    options_caption_message.steps) *
                            (1.0F / MESSAGE_BAR_FADE_STEPS);
                    }
                    options_caption_free = 0;
                } else if (options_caption_message.id) {
                    options_caption_message.steps = 0;
                    options_caption_message.id = 0;
                    options_caption_free = 1;
                }
                unsigned short asked = request->message;
                if (asked && options_caption_message.id != asked) {
                    options_caption_message.steps = MESSAGE_BAR_SHOW_STEPS;
                    options_caption_message.fade = 0.0F;
                    options_caption_free = 0;
                    options_caption_message.id = asked;
                }
            }
            // @bug logic: the saved help ID lacks the OPTIONS_TEXTS group, so
            // it would select a message from group 0. sliding pages always
            // clear the ID before it is read here
            message = options_caption_message.id;
        }

        short x = MESSAGE_X;
        y = caption->drop + MESSAGE_Y;
#ifdef NGB_ARM64
        const char *text = (message & 0xffff) == FLASH_STEP_HELP_TEXT_ID
                               ? "Press RB or Left Shift to Flash Step."
                               : text_for(message, options_text_language);
#else
        const char *text = text_for(message, options_text_language);
#endif
        if (text) {
            Vector box;
            if (options_text_language == TEXT_JAPANESE &&
                message == PREFIXED_MESSAGE_TEXT_ID) {
                char prefix[] = MESSAGE_PREFIX_TEXT;
                label_init(&label, prefix, x, y + 1, MESSAGE_ORDER,
                           OPTIONS_FONT);
                label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
                label.alpha = options_caption_message.fade;
                label_measure(&box, &label);
                label_draw(&label);
                text += strlen(prefix);
                x += (int)box.z;
            }
            label_init(&label, text, x, y, MESSAGE_ORDER, menu_caption_font);
            label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            label.alpha = options_caption_message.fade;
            label_measure(&box, &label);
            if (box.z > MESSAGE_BAR_WIDTH_MOST) {
                label.scale_x =
                    (MESSAGE_BAR_WIDTH_MOST / box.z) * label.scale_x;
            }
            label_draw(&label);
        }
    }
    return result;
}

#define SETTINGS_PAGES 4 // the pages whose rows each have a help
#define SLOT_HELP_TEXT_ID 0x41
#define GAUGES_HELP_TEXT_ID 0x46
#define FULL_WIDTH_HELP_TEXT_ID 0x47

// help text for the highlighted row, or zero if the row has no help
void options_help_text_id(unsigned short *id)
{
    unsigned short top[TOP_ROWS] = {0x48, 0x32, 0x33, 0x34, 0x35, 0x36};
    unsigned short language_page[LANGUAGE_PAGE_ROWS] = {
#ifdef NGB_ARM64
        0x49,
        0x37,
        0x38,
        0x39,
        0x4a,
        FLASH_STEP_HELP_TEXT_ID,
        RESET_HELP_TEXT_ID,
        LEAVE_HELP_TEXT_ID};
#else
        0x49, 0x37, 0x38, 0x39, 0x4a, RESET_HELP_TEXT_ID, LEAVE_HELP_TEXT_ID};
#endif
    unsigned short sound_page[SOUND_PAGE_ROWS] = {
        0x3c, 0x3d, 0x3e, 0x3f, RESET_HELP_TEXT_ID, LEAVE_HELP_TEXT_ID};
    unsigned short controls_page[CONTROLS_PAGE_ROWS] = {
        0x40, 0x43, 0x44, 0x45, RESET_HELP_TEXT_ID, LEAVE_HELP_TEXT_ID};
    unsigned short wide_screen_page[WIDE_SCREEN_PAGE_ROWS] = {
        GAUGES_HELP_TEXT_ID, FULL_WIDTH_HELP_TEXT_ID, RESET_HELP_TEXT_ID,
        LEAVE_HELP_TEXT_ID};
    unsigned short narrow_screen_page[NARROW_SCREEN_PAGE_ROWS] = {
        GAUGES_HELP_TEXT_ID, LEAVE_HELP_TEXT_ID};
    unsigned short *wide_pages[SETTINGS_PAGES] = {
        language_page, sound_page, controls_page, wide_screen_page};
    unsigned short *narrow_pages[SETTINGS_PAGES] = {
        language_page, sound_page, controls_page, narrow_screen_page};
    *id = 0;
    switch (options_help_mode) {
    case OPTIONS_HELP_TOP:
        if (options_help_page < TOP_ROWS) {
            *id = top[options_help_page];
        }
        break;
    case OPTIONS_HELP_SETTINGS:
        if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
            if (options_help_page < SETTINGS_PAGES) {
                *id = wide_pages[options_help_page][options_help_index];
            }
        } else {
            if (options_help_page < SETTINGS_PAGES) {
                *id = narrow_pages[options_help_page][options_help_index];
            }
        }
        break;
    case OPTIONS_HELP_INNER:
        if (options_help_page == TOP_CONTROLS_ROW) {
            // @bug logic: options_help_index is still CONTROLLER_PAGE_ROW, as
            // the controller's draw never sets it. the reset row shows the
            // slots' help
            *id = options_help_index < BUTTON_SLOTS ? SLOT_HELP_TEXT_ID
                                                    : RESET_HELP_TEXT_ID;
        }
        break;
    }
}
