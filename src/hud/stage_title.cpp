// starts, steps and draws the title card over a curtain made from the item-get
// screen backdrop

#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include <xbox.h>
#include "file/load.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/play.h"
#include "game/world.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "hud/item_get.h"
#include "hud/stage_title.h"
#include "input/pad.h"
#include "map/frame.h"
#include "map/map.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/stage_voice.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "unit/unit.h"

// the card's opening or its closing, in 60ths of a second. a 60th is a step,
// since steps_per_second is always 60
#define FADE_STEPS 16

#define DARK_CARD_TITLES_END 50

// the titles whose card stays dark at difficulty 0: its curtain doesn't fade as
// it closes, and the HUD stays hidden after it
int dark_card_titles[29] = {
#include "hud/stage_title/dark_card_titles.inc"
};

int title_card_logo; // the logo's image, or -1

const char *title_card_text; // the title's text, or null

unsigned short title_card_state;

float title_card_level; // how far the card has opened, 0 to 1

unsigned short title_card_timer; // the steps left in an opening or a closing

unsigned short title_card_steps; // the steps since the state began

int title_card_font; // FONT_FULL_WIDTH in Japanese, else FONT_OTHER

// how far the logo's two copies have come together, 0 to 1
float title_card_gather;

void title_card_curtain_draw(float level, float ground, float strips);

static inline const char *title_text(void)
{
    return text_for(TEXT_ID(CARD_TITLES_GROUP, saved_game.card_title),
                    text_language);
}

void title_card_start(void)
{
    if (title_card_state != TITLE_CARD_OFF) {
        return;
    }
    title_card_logo = image_catalog_image(0, CATALOG_TITLE_LOGO, 0);
    if (title_card_logo < 0) {
        return;
    }
    title_card_text = title_text();
    if (!title_card_text) {
        return;
    }
    title_card_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = CARD_TITLES_KEY;
        title_card_font = FONT_FULL_WIDTH;
        key_slots_take(1, &key, map_frame_current);
    }
    title_card_state = TITLE_CARD_WAITING;
    title_card_timer = 0;
    title_card_steps = 0;
    screen_fill_begin();
    hud_shown = 0;
    corner_icons_reset();
    unsigned short id = 0;
    item_slots_take(&id, CATALOG_TITLE_LOGO, 0, 1);
    play_hold = PLAY_TASKS_HELD;
    menus_out++;
    caption_close();
    prompt_close();
    main_box_close();
    if (!units[0].sounds_and_effects_off) {
        bank_sound_start(SCREEN_OPEN_SOUND, 0);
    }
}

int title_card_stays_dark(void)
{
    if (!saved_game.difficulty) {
        for (int i = 0; dark_card_titles[i] != DARK_CARD_TITLES_END; i++) {
            if (dark_card_titles[i] == saved_game.card_title) {
                return 1;
            }
        }
    }
    return 0;
}

void title_card_reset(void)
{
    title_card_font = FONT_OTHER;
    title_card_text = 0;
    title_card_logo = -1;
    title_card_timer = 0;
    title_card_steps = 0;
    title_card_state = TITLE_CARD_OFF;
    title_card_level = 0.0F;
    title_card_gather = 0.0F;
}

// the analog buttons, which close the card as PAD_START and PAD_BACK do
#define ANALOG_BUTTONS                                                         \
    (PAD_A | PAD_B | PAD_X | PAD_Y | PAD_BLACK | PAD_WHITE |                   \
     PAD_LEFT_TRIGGER | PAD_RIGHT_TRIGGER)
#define VOICE_FADE_FRAMES 10

void title_card_step(void)
{
    switch (title_card_state) {
    case TITLE_CARD_WAITING:
        title_card_steps++;
        if (title_card_steps < KEY_WAIT_MOST) {
            int loaded = key_slot_is_loaded(CARD_TITLES_KEY);
            if (language == LANGUAGE_JAPANESE && !loaded) {
                break;
            }
        }
        if (!load_queue_busy()) {
            title_card_state = TITLE_CARD_OPENING;
            title_card_timer = FADE_STEPS;
            title_card_steps = 0;
            sound_start_unplaced(title_card_voice_id());
        }
        break;
    case TITLE_CARD_OPENING:
        title_card_gather = title_card_steps * (1.0F / FADE_STEPS);
        title_card_level = title_card_gather;
        title_card_gather = sqrtf(title_card_gather);
        title_card_steps++;
        break;
    case TITLE_CARD_HELD:
        title_card_steps++;
        title_card_gather = 1.0F;
        title_card_level = 1.0F;
        break;
    case TITLE_CARD_CLOSING: {
        float closed = title_card_steps * (1.0F / FADE_STEPS);
        title_card_gather = 1.0F - closed * closed;
        title_card_level = 1.0F - (title_card_steps + 1) * (1.0F / FADE_STEPS);
        title_card_steps++;
        if (title_card_timer == 1) {
            play_hold = PLAY_TASKS_RUNNING;
            if (menus_out > 0) {
                menus_out--;
            }
            stream_sound_fade(title_card_voice_id(), 100, 0, VOICE_FADE_FRAMES);
        }
        break;
    }
    }
    if (title_card_timer != 0) {
        title_card_timer--;
        return;
    }
    switch (title_card_state) {
    case TITLE_CARD_WAITING:
        return;
    case TITLE_CARD_OPENING:
        title_card_state = TITLE_CARD_HELD;
        title_card_timer = 0;
        title_card_steps = 0;
        break;
    case TITLE_CARD_HELD:
        if ((pads[player_pads[0]].pressed & ANALOG_BUTTONS) ||
            (pads[player_pads[0]].pressed & (PAD_START | PAD_BACK))) {
            title_card_state = TITLE_CARD_CLOSING;
            title_card_timer = SIXTIETHS_IN_STEPS(FADE_STEPS);
            title_card_steps = 0;
        }
        break;
    case TITLE_CARD_CLOSING:
        if (!title_card_stays_dark()) {
            hud_shown = 1;
            hud_level_rise(HUD_RISE_STEPS);
            current_map_key_take();
        }
        title_card_reset();
        break;
    }
}

#define LOGO_Y 86
#define LOGO_SCALE 1.3F
// how far to either side of the logo's place its two copies start, in pixels
#define LOGO_SPREAD 620.0F
// the widest the title is drawn, in pixels
#define TITLE_WIDTH_MOST 573.0F
// in pixels
#define BAND_MARGIN 40.0F // the band's height past the title's
#define BAND_EDGE 40 // the height of each of its fading edges

void title_card_draw(void)
{
    float level = title_card_level;
    float stretch;
    int logo_x;
    if (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) {
        stretch = 0.8F;
        logo_x = 163;
    } else {
        stretch = 1.0F;
        logo_x = 128;
    }
    unsigned int draws = ++item_get_backdrop_draws;
    float strips = pulse_between(draws, steps_per_second * 3, 77, 153);
    float ground = pulse_between(draws, steps_per_second, 179, 255);
    item_get_strip_x = -(float_to_int(draws * 0.5F) %
                         (2 * present_parameters.BackBufferHeight - 8));
    // @hack link: sharing the scroll update with item_get_draw changes the code
    // in both draws
    if (!(draws & 1)) {
        if (--item_get_wide_x < -ITEM_GET_WIDE_SPACING) {
            item_get_wide_x = 0;
        }
    }
    if (!(draws & 1)) {
        if (++item_get_band_x > present_parameters.BackBufferWidth) {
            item_get_band_x = -2 * ITEM_GET_BAND_PIECE_SPACING;
            int height = present_parameters.BackBufferHeight;
            item_get_band_y = rand() % (height - ITEM_GET_BAND_Y_MARGIN);
        }
        if (--item_get_border_y < -ITEM_GET_BORDER_WRAP) {
            item_get_border_y = present_parameters.BackBufferHeight;
        }
    }
    Vector color = {255.0F, 255.0F, 255.0F, 255.0F};
    int x = float_to_int(present_parameters.BackBufferWidth * 0.5F);
    int y = float_to_int(present_parameters.BackBufferHeight * 0.5F);
    Vector rect = {0, 0, present_parameters.BackBufferWidth,
                   present_parameters.BackBufferHeight};
    switch (title_card_state) {
    case TITLE_CARD_WAITING:
        color.w = 255.0F;
        break;
    case TITLE_CARD_OPENING:
        color.w = (1.0F - title_card_level) * 255.0F;
        break;
    case TITLE_CARD_HELD:
    case TITLE_CARD_CLOSING:
    case TITLE_CARD_HIDDEN:
        color.w = 0.0F;
        break;
    }
    if (title_card_state != TITLE_CARD_HIDDEN &&
        title_card_state != TITLE_CARD_CLOSING) {
        screen_fill_queue(LAST_FRAME_ORDER, &rect.x, &color.x);
    }
    if (title_card_state != TITLE_CARD_OPENING &&
        title_card_state != TITLE_CARD_HELD &&
        title_card_state != TITLE_CARD_CLOSING) {
        return;
    }
    if (title_card_state == TITLE_CARD_CLOSING && title_card_stays_dark()) {
        level = 1.0F;
    }
    title_card_curtain_draw(level, ground, strips);
    Sprite sprite;
    if (title_card_state == TITLE_CARD_HELD) {
        sprite_init(&sprite, title_card_logo, logo_x, LOGO_Y, 0x1ce);
        sprite.alpha = title_card_level * 0.75F;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        sprite.scale_x = stretch * LOGO_SCALE;
        sprite.scale_y = LOGO_SCALE;
        sprite_queue(&sprite);
    } else if (title_card_state == TITLE_CARD_OPENING ||
               title_card_state == TITLE_CARD_CLOSING) {
        for (int i = 0; i < 2; i++) {
            int apart = float_to_int((1.0F - title_card_gather) * LOGO_SPREAD);
            sprite_init(&sprite, title_card_logo, logo_x + (i ? 1 : -1) * apart,
                        LOGO_Y, 0x1ce);
            sprite.alpha = title_card_level * 0.5F;
            sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
            sprite.scale_x = stretch * LOGO_SCALE;
            sprite.scale_y = LOGO_SCALE;
            sprite_queue(&sprite);
        }
    }
    title_card_text = title_text();
    Label label;
    // @hack type: narrow both coordinates to shorts before label_init
    label_init(&label, title_card_text, (short)x, (short)y, 0x1d0,
               title_card_font);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    label.scale_x = label.scale_y = 1.0F;
    Vector box;
    label_measure(&box, &label);
    if (box.z > TITLE_WIDTH_MOST) {
        float narrow = TITLE_WIDTH_MOST / box.z;
        label.scale_x *= narrow;
    }
    label_measure(&box, &label);
    label.place.x = SCREEN_MIDDLE_X - float_to_int(box.z * 0.5F);
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
    label.alpha = title_card_level;
    label.more = 0;
    label.line_limit = LABEL_ALL_LINES;
    label_draw(&label);

    Vector shade = {0.0F, 0.0F, 0.0F, title_card_level * 179.0F};
    float band = box.w + BAND_MARGIN;
    Panel panel;
    panel_fill_queue(&panel, 0, SCREEN_MIDDLE_Y,
                     present_parameters.BackBufferWidth, float_to_int(band),
                     color_from_vector(&shade),
                     ANCHOR(ANCHOR_START, ANCHOR_MIDDLE), 0x1cf);

    int top = SCREEN_MIDDLE_Y - float_to_int(floor(band / 2));
    panel.x = 0;
    panel.y = top;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = BAND_EDGE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = color_from_vector(&shade);
    panel.color_bottom_right = color_from_vector(&shade);
    panel.blended = 1;
    panel.order = 0x1cf;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    panel_queue(&panel);

    int bottom = float_to_int(ceil(band / 2)) + SCREEN_MIDDLE_Y;
    panel.x = 0;
    panel.y = bottom;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = BAND_EDGE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = color_from_vector(&shade);
    panel.color_top_right = color_from_vector(&shade);
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = 0x1cf;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
}

// the heights of the curtain's band and each of its fading edges, in pixels
#define CURTAIN_BAND 335.0F
#define CURTAIN_EDGE 33

#define TITLE_CARD_GROUND_IMAGE 0x138

// queue the curtain at level: the screen darkened, and over it a ground, the
// backdrop's strips, two rules and a dark band across the middle. ground and
// strips scale those parts' alphas
void title_card_curtain_draw(float level, float ground, float strips)
{
    Panel panel;
    panel.color_top_right = panel.color_bottom_left = panel.color_bottom_right =
        OPAQUE_BLACK;
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = present_parameters.BackBufferHeight;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.blended = 0;
    panel.outline = 0;
    Vector black = {0.0F, 0.0F, 0.0F, level * 255.0F};
    panel.color = color_from_vector(&black);
    panel.order = 0x1b9;
    panel_queue(&panel);

    Sprite sprite;
    sprite_init(&sprite, TITLE_CARD_GROUND_IMAGE, 0, 0, 0x1ba);
    sprite.alpha = level * ground;
    sprite.scale_x = sprite.scale_y =
        present_parameters.BackBufferWidth / 512.0F;
    sprite.color = 0xffd19aff;
    sprite_queue(&sprite);
    for (int i = 0; i < 4; i++) {
        sprite_init(&sprite, ITEM_GET_STRIP_IMAGE,
                    (present_parameters.BackBufferHeight - 4) * i +
                        item_get_strip_x,
                    0, 0x1be);
        sprite.scale_x = sprite.scale_y =
            present_parameters.BackBufferHeight / 256.0F;
        sprite.flip_x = 1 - (i & 1) * 2;
        sprite.alpha = level * strips;
        sprite.color = color_from_vector(&black);
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, ITEM_GET_RULE_IMAGE, 0, 69, 0x1cd);
    sprite.scale_x = present_parameters.BackBufferWidth * 0.5F;
    sprite.alpha = level * 0.2F;
    sprite_queue(&sprite);
    sprite_init(&sprite, ITEM_GET_RULE_IMAGE, 0, 404, 0x1cd);
    sprite.scale_x = present_parameters.BackBufferWidth * 0.5F;
    sprite.alpha = level * 0.2F;
    sprite_queue(&sprite);

    Vector shade = {0.0F, 0.0F, 0.0F, level * 128.0F};
    panel_fill_queue(&panel, 0, SCREEN_MIDDLE_Y,
                     present_parameters.BackBufferWidth,
                     float_to_int(CURTAIN_BAND), color_from_vector(&shade),
                     ANCHOR(ANCHOR_START, ANCHOR_MIDDLE));

    int top = SCREEN_MIDDLE_Y - float_to_int(floor(CURTAIN_BAND / 2));
    panel.x = 0;
    panel.y = top;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = CURTAIN_EDGE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = color_from_vector(&shade);
    panel.color_bottom_right = color_from_vector(&shade);
    panel.blended = 1;
    panel.order = 0x1cc;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_END);
    panel_queue(&panel);

    int bottom = float_to_int(ceil(CURTAIN_BAND / 2)) + SCREEN_MIDDLE_Y;
    panel.x = 0;
    panel.y = bottom;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = CURTAIN_EDGE;
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = color_from_vector(&shade);
    panel.color_top_right = color_from_vector(&shade);
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = 0x1cc;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel_queue(&panel);
}
