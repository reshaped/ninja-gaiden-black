// the install screen: a text that scrolls over a moving backdrop, and a
// loading mark that gives way to a button prompt

#include <math.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/pad.h"
#include "map/map.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/install_screen.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/xpr.h"
#include "screen/tint.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/label.h"
#include "ui/loading_mark.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "menu/install_screen/values.inc"

void install_text_draw(float alpha);

// each screen shows the next of INSTALL_TEXTS texts, round and round
#define INSTALL_TEXT_GROUP 7
#define INSTALL_TEXT_FIRST (INSTALL_TEXT_GROUP << TEXT_GROUP_SHIFT)
#define INSTALL_TEXTS 5
#define LOADING_STEPS 20 // past the wait for INSTALL_SCREEN_KEY
#define OPENING_STEPS 200
#define CLOSING_STEPS 20
#define OPENING_RISE_STEPS 20

// the text shown. the first screen's is INSTALL_TEXT_ID_INITIAL, and the
// second's starts the round
unsigned int install_text_id = INSTALL_TEXT_ID_INITIAL;
int install_text_first = INSTALL_TEXT_FIRST_INITIAL;

float install_screen_level;

unsigned short install_backdrop_far_x; // a second layer's, never drawn

unsigned int install_screen_state;

int install_text_font;

int unread_8db16c;

// the place of the backdrop's first image, in pixels. a Sprite.x takes it as
// a short, 0 or less
unsigned short install_backdrop_x;

int install_ready_step; // the step the prompt found the install done, or 0

unsigned int install_screen_timer; // steps left of the state

// the steps since loading or opening began
unsigned int install_screen_steps = 0;

float install_text_scroll = 0; // how far the text has scrolled up, in pixels

int install_text_wait = 0; // the draws since the prompt began

void install_screen_set(unsigned int state)
{
    if (state >= INSTALL_SCREEN_STATES) {
        return;
    }
    install_screen_state = state;
    switch (state) {
    case INSTALL_SCREEN_OFF:
        install_screen_steps = 0;
        install_screen_timer = 0;
        install_screen_level = 0.0F;
        unread_8db16c = 1;
        install_backdrop_x = 0;
        install_backdrop_far_x = 0;
        install_text_wait = 0;
        install_text_scroll = 0.0F;
        install_ready_step = 0;
        break;
    case INSTALL_SCREEN_LOADING:
        install_screen_steps = 0;
        // @hack redundant: level set to 1 before the clear below
        install_screen_level = 1.0F;
        hud_shown = 0;
        corner_icons_reset();
        caption_close();
        prompt_close();
        main_box_close();
        install_text_font = FONT_OTHER;
        if (language == LANGUAGE_JAPANESE) {
            unsigned short keys[2] = {INSTALL_SCREEN_KEY, CHAPTER_SCREEN_KEY};
            key_slots_release_others(map_key(map_current));
            key_slots_take(2, keys, KEY_SLOT_UNNAMED);
            install_text_font = FONT_FULL_WIDTH;
        }
        install_screen_level = 0.0F;
        install_screen_timer = LOADING_STEPS;
        // free the play images before loading the chapter screen file
        image_bank_release(&image_banks[PLAY_IMAGES_BANK]);
        load_queue_unload_file(PLAY_IMAGES_FILE);
        load_queue_file(game_mode_running_is_mission_play()
                            ? CHAPTER_SCREEN_FILE_MISSION
                            : CHAPTER_SCREEN_FILE,
                        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
        break;
    case INSTALL_SCREEN_OPENING:
        install_screen_steps = 0;
        install_screen_timer = OPENING_STEPS;
        install_screen_level = 0.0F;
        screen_tint_stop(0);
        break;
    case INSTALL_SCREEN_PROMPT:
        install_screen_timer = 0;
        install_screen_level = 1.0F;
        break;
    case INSTALL_SCREEN_CLOSING:
        install_screen_level = 1.0F;
        install_screen_timer = CLOSING_STEPS;
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
        screen_tint_fade_to(0, CLOSING_STEPS, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    }
}

void install_screen_step(void)
{
    switch (install_screen_state) {
    case INSTALL_SCREEN_LOADING:
        install_screen_steps++;
        if (install_screen_steps < KEY_WAIT_MOST) {
            int held = key_slot_is_loaded(INSTALL_SCREEN_KEY);
            if (language == LANGUAGE_JAPANESE && !held) {
                break;
            }
        }
        if (!load_queue_busy()) {
            image_bank_load_index(
                game_mode_running_is_mission_play()
                    ? CHAPTER_SCREEN_BANK_MISSION
                    : CHAPTER_SCREEN_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            install_screen_level = 1.0F;
            // @hack spelling: test the unsigned timer with <= 0 instead of == 0
            // here and below
            if (install_screen_timer <= 0) {
                install_screen_set(INSTALL_SCREEN_OPENING);
            }
        } else if (install_screen_timer <= 0) {
            install_screen_set(INSTALL_SCREEN_OPENING);
        }
        install_screen_timer--;
        break;
    case INSTALL_SCREEN_OPENING:
        install_screen_steps++;
        install_screen_level =
            install_screen_steps * (1.0F / OPENING_RISE_STEPS);
        if (install_screen_level > 1.0F) {
            install_screen_level = 1.0F;
        } else if (install_screen_level < 0.0F) {
            install_screen_level = 0.0F;
        }
        if (--install_screen_timer == 0) {
            install_screen_set(INSTALL_SCREEN_PROMPT);
        }
        break;
    case INSTALL_SCREEN_PROMPT:
        install_screen_steps++;
        if (install_ready_step != 0) {
            int pressed = pads[player_pads[0]].pressed;
            if ((pressed & (PAD_A | PAD_X)) || (pressed & PAD_START)) {
                install_screen_set(INSTALL_SCREEN_CLOSING);
            }
        }
        hud_shown = 0;
        corner_icons_reset();
        break;
    case INSTALL_SCREEN_CLOSING:
        install_screen_steps++;
        install_screen_level = install_screen_timer * (1.0F / CLOSING_STEPS);
        // @hack spelling: test the unsigned timer with <= 0 instead of == 0
        if (install_screen_timer <= 0) {
            install_screen_set(INSTALL_SCREEN_DONE);
        }
        install_screen_timer--;
        hud_level_rest(0.0F);
        hud_shown = 0;
        corner_icons_reset();
        break;
    case INSTALL_SCREEN_DONE:
        if (!load_queue_busy()) {
            install_screen_set(INSTALL_SCREEN_OFF);
            // @hack redundant: install_screen_set just reset the step count
            install_screen_steps = 0;
            if (install_text_first) {
                install_text_first = 0;
                install_text_id = INSTALL_TEXT_FIRST;
            } else {
                install_text_id++;
                if (install_text_id >= INSTALL_TEXT_FIRST + INSTALL_TEXTS) {
                    install_text_id = INSTALL_TEXT_FIRST;
                }
            }
        }
        break;
    }
}

// INSTALL_SCREEN_OPENING's timeline, in its steps
#define SHADE_LIFT_STEPS 100 // the black over the screen lifts
#define BACKDROP_FADE_STEPS 60
#define EDGES_STEP 80 // the edges fade in until FRAME_STEP
#define FRAME_STEP 120 // the frame shows, and the bands start to close in
#define BANDS_CLOSE_STEPS 8
#define MARK_STEP 140 // the loading mark slides in
#define MARK_MOVE_STEPS 20
#define BANDS_FADE_STEP 180 // the bands' faint ends fade out until the end

// MODE_MISSION_PLAY's images are the MISSION ones
#define BACKDROP_IMAGE 0x2e3
#define FRAME_IMAGE 0x2e4
#define BACKDROP_IMAGE_MISSION 0x7fe
#define FRAME_IMAGE_MISSION 0x7ff
#define BACKDROP_IMAGE_SIZE 256.0F // before it is scaled to the screen
#define BACKDROP_OVERLAP 4
#define BACKDROP_ALPHA 0.1F
#define FRAME_ALPHA 0.3F
#define FRAME_RIGHT 512
#define FRAME_BOTTOM 416
// the black edges at the top and bottom of the screen
#define EDGE_HEIGHT 90
#define BOTTOM_EDGE_Y 390
// BAND_MARK_IMAGE marks the bright end of each pair of thin bands above and
// below the text
#define BAND_HEIGHT 2
#define BAND_ALPHA 64.0F // of 255
#define BAND_MARK_IMAGE 0xb8
#define BAND_MARK_ALPHA 0.3F
// the button prompt
#define PRESS_TEXT_ID 0x60
#define PRESS_WIDTH_MOST 90.0F

// the draw orders, from the back
#define GREY_ORDER 0x1b7
#define BACKDROP_IMAGE_ORDER 0x1b9
#define BAND_ORDER 0x1ba
#define EDGE_ORDER 0x1bc
#define FRAME_ORDER 0x1bd
#define TEXT_ORDER 0x1cc
#define PRESS_ORDER 0x1e0

void install_screen_draw(void)
{
    int images[2] = {BACKDROP_IMAGE, FRAME_IMAGE};
    int images_mission[2] = {BACKDROP_IMAGE_MISSION, FRAME_IMAGE_MISSION};
    int *backdrop_frame;
    if (game_mode_running == MODE_MISSION_PLAY) {
        backdrop_frame = images_mission;
    } else {
        backdrop_frame = images;
    }
    int mark_x = 0;
    int mark_y = 0;
    float level = install_screen_level;
    float mark_alpha;
    float press_alpha;
    float pulse_level;
    short band_left;
    short band_right;
    float band_alpha;
    int prompt_shown;
    float backdrop_alpha;
    float frame_alpha;
    float edge_alpha;
    float shade_alpha;
    float text_alpha;
    switch (install_screen_state) {
    case INSTALL_SCREEN_OPENING: {
        // @bug uninitialized: from MARK_STEP onward the prompt multiplies
        // an unset pulse_level by zero. an infinite or NaN pulse_level
        // gives the prompt a NaN alpha
#ifdef NGB_ARM64
        pulse_level = 0.0F;
#endif
        int step = OPENING_STEPS - install_screen_timer;
        float elapsed = step;
        text_alpha = elapsed * (1.0F / OPENING_STEPS);
        if (step <= SHADE_LIFT_STEPS) {
            shade_alpha = 1.0F - elapsed * (1.0F / SHADE_LIFT_STEPS);
        } else {
            shade_alpha = 0.0F;
        }
        if (step < EDGES_STEP) {
            edge_alpha = 0.0F;
        } else if (step <= FRAME_STEP) {
            float rise =
                (step - EDGES_STEP) * (1.0F / (FRAME_STEP - EDGES_STEP));
            edge_alpha = rise * rise;
        } else {
            edge_alpha = 1.0F;
        }
        frame_alpha = 0.0F;
        if (step >= FRAME_STEP) {
            frame_alpha = 1.0F;
        }
        if (step < MARK_STEP) {
            prompt_shown = 0;
            mark_alpha = 0.0F;
            mark_x = LOADING_MARK_SLIDE_DISTANCE;
            mark_y = -LOADING_MARK_SLIDE_DISTANCE;
        } else if (step <= MARK_STEP + MARK_MOVE_STEPS) {
            prompt_shown = 1;
            float part = (step - MARK_STEP) * (1.0F / MARK_MOVE_STEPS);
            mark_alpha = part;
            float away = 1.0F - part;
            if (away > 1.0F) {
                away = 1.0F;
            } else if (away < 0.0F) {
                away = 0.0F;
            }
            away *= away;
            // @hack type: use double for both ceil calls even though float
            // precision is enough
            mark_x = float_to_int(
                ceil((double)(away * LOADING_MARK_SLIDE_DISTANCE)));
            mark_y = float_to_int(
                ceil((double)(away * -LOADING_MARK_SLIDE_DISTANCE)));
        } else {
            prompt_shown = 1;
            mark_alpha = 1.0F;
            // @hack redundant: set mark_x and mark_y to 0 again here and in
            // later states instead of keeping their initial values
            mark_y = 0;
            mark_x = 0;
        }
        press_alpha = 0.0F;
        if (step < FRAME_STEP) {
            band_left = present_parameters.BackBufferWidth;
            band_right = -present_parameters.BackBufferWidth;
            band_alpha = 1.0F;
        } else if (step <= FRAME_STEP + BANDS_CLOSE_STEPS) {
            float close = (step - FRAME_STEP) * (1.0F / BANDS_CLOSE_STEPS);
            const float &square = close * close;
            float open = 1.0F - square;
            band_left = float_to_int(present_parameters.BackBufferWidth * open);
            // @hack redundant: call float_to_int again for band_right instead
            // of using -band_left
            band_right =
                -float_to_int(present_parameters.BackBufferWidth * open);
            band_alpha = 1.0F;
        } else if (step < BANDS_FADE_STEP) {
            band_alpha = 1.0F;
            band_left = 0;
            band_right = 0;
        } else if (step <= OPENING_STEPS) {
            band_alpha = 1.0F - (step - BANDS_FADE_STEP) *
                                    (1.0F / (OPENING_STEPS - BANDS_FADE_STEP));
            band_left = 0;
            band_right = 0;
        } else {
            band_alpha = 0.0F;
            band_left = 0;
            band_right = 0;
        }
        if (step <= BACKDROP_FADE_STEPS) {
            backdrop_alpha = elapsed * (BACKDROP_ALPHA / BACKDROP_FADE_STEPS);
        } else {
            backdrop_alpha = BACKDROP_ALPHA;
        }
        break;
    }
    case INSTALL_SCREEN_PROMPT:
        prompt_shown = 1;
        if (!install_waiting) {
            if (!install_ready_step) {
                press_alpha = 0.0F;
                install_ready_step = install_screen_steps;
                mark_alpha = 1.0F;
                mark_y = 0;
                mark_x = 0;
            } else if (install_screen_steps - install_ready_step >
                       MARK_MOVE_STEPS) {
                mark_alpha = 0.0F;
                press_alpha = 1.0F;
                mark_y = 0;
                mark_x = 0;
            } else {
                int since = install_screen_steps - install_ready_step;
                if (since < MARK_MOVE_STEPS) {
                    float away = since * (1.0F / MARK_MOVE_STEPS);
                    press_alpha = away;
                    mark_alpha = 1.0F - away;
                    if (away > 1.0F) {
                        away = 1.0F;
                    } else if (away < 0.0F) {
                        away = 0.0F;
                    }
                    away *= away;
                    mark_x = float_to_int(
                        ceil((double)(away * -LOADING_MARK_SLIDE_DISTANCE)));
                    mark_y = float_to_int(
                        ceil((double)(away * LOADING_MARK_SLIDE_DISTANCE)));
                } else {
                    press_alpha = 1.0F;
                    mark_alpha = 0.0F;
                    mark_y = 0;
                    mark_x = 0;
                }
            }
        } else if (!install_ready_step) {
            mark_alpha = 1.0F;
            press_alpha = 0.0F;
            mark_y = 0;
            mark_x = 0;
        } else {
            mark_alpha = 0.0F;
            press_alpha = 1.0F;
            mark_y = 0;
            mark_x = 0;
        }
        edge_alpha = 1.0F;
        frame_alpha = 1.0F;
        text_alpha = 1.0F;
        shade_alpha = 0.0F;
        band_alpha = 0.0F;
        band_left = 0;
        band_right = 0;
        backdrop_alpha = BACKDROP_ALPHA;
        pulse_level = pulse(install_screen_steps, 255, 0, steps_per_second) *
                      (1.0F / 255.0F);
        break;
    case INSTALL_SCREEN_CLOSING:
        // @bug uninitialized: the edges take an unset edge_alpha. the arm64
        // build keeps them as the prompt had them
#ifdef NGB_ARM64
        edge_alpha = 1.0F;
#endif
        text_alpha = 1.0F;
        press_alpha = 1.0F;
        mark_alpha = 0.0F;
        frame_alpha = 1.0F;
        band_alpha = 0.0F;
        shade_alpha = 0.0F;
        prompt_shown = 1;
        mark_y = 0;
        mark_x = 0;
        band_left = 0;
        band_right = 0;
        backdrop_alpha = BACKDROP_ALPHA;
        pulse_level = pulse(install_screen_steps, 255, 0, steps_per_second) *
                      (1.0F / 255.0F);
        break;
    }
    float steps = install_screen_steps;
    install_backdrop_x =
        -(float_to_int(steps * (5.0F / 12)) %
          (present_parameters.BackBufferHeight * 2 - 2 * BACKDROP_OVERLAP));
    install_backdrop_far_x =
        -(float_to_int(steps * 0.25F) %
          (present_parameters.BackBufferHeight * 2 - 2 * BACKDROP_OVERLAP));
    Panel panel;
    Vector grey = {50.0F, 50.0F, 50.0F, level * 255.0F};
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
    panel.color = color_from_vector(&grey);
    panel.order = GREY_ORDER;
    panel_queue(&panel);
    Vector shade = {0.0F, 0.0F, 0.0F, shade_alpha * 255.0F};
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
    panel.color = color_from_vector(&shade);
    panel.order = DRAW_INIT_ORDER;
    panel_queue(&panel);
    if (install_screen_state == INSTALL_SCREEN_LOADING) {
        return;
    }
    // the backdrop, each image the mirror of the last
    Sprite sprite;
    for (int i = 0; i < 4; i++) {
        sprite_init(&sprite, backdrop_frame[0], 0, 0, BACKDROP_IMAGE_ORDER);
        sprite.alpha = backdrop_alpha * level;
        sprite.x =
            (present_parameters.BackBufferHeight - BACKDROP_OVERLAP) * i +
            install_backdrop_x;
        sprite.scale_x = sprite.scale_y =
            present_parameters.BackBufferHeight * (1.0F / BACKDROP_IMAGE_SIZE);
        sprite.flip_x = (i & 1) ? SPRITE_FLIPPED : SPRITE_UNFLIPPED;
        sprite_queue(&sprite);
    }
    // the black edges fade toward the middle of the screen
    panel.x = 0;
    panel.y = 0;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = EDGE_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    Vector edges = {0.0F, 0.0F, 0.0F, edge_alpha * level * 255.0F};
    Vector faint = {255.0F, 255.0F, 255.0F, 255.0F};
    unsigned int edge = color_from_vector(&edges);
    panel.color = edge;
    panel.color_top_right = edge;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = EDGE_ORDER;
    panel_queue(&panel);
    panel.x = 0;
    panel.y = BOTTOM_EDGE_Y;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = EDGE_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = edge;
    panel.color_bottom_right = edge;
    panel.blended = 1;
    panel.order = EDGE_ORDER;
    panel_queue(&panel);
    // mirror one image into all four corners of the frame
    sprite_init(&sprite, backdrop_frame[1], 0, 0, FRAME_ORDER);
    sprite.alpha = frame_alpha * level * FRAME_ALPHA;
    sprite_queue(&sprite);
    sprite.x = FRAME_RIGHT;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.y = FRAME_BOTTOM;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.x = 0;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite_queue(&sprite);
    // the top bands fade to the right and the bottom ones to the left
    Vector white = {255.0F, 255.0F, 255.0F, level * BAND_ALPHA};
    faint.w = band_alpha * level * BAND_ALPHA;
    panel.x = band_left;
    panel.y = 53;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = BAND_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    unsigned int bright = color_from_vector(&white);
    panel.color = bright;
    unsigned int dim = color_from_vector(&faint);
    panel.color_top_right = dim;
    panel.color_bottom_left = bright;
    panel.color_bottom_right = dim;
    panel.blended = 1;
    panel.order = BAND_ORDER;
    panel_queue(&panel);
    panel.x = band_left;
    panel.y = 58;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = BAND_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = bright;
    panel.color_top_right = dim;
    panel.color_bottom_left = bright;
    panel.color_bottom_right = dim;
    panel.blended = 1;
    panel.order = BAND_ORDER;
    panel_queue(&panel);
    panel.x = band_right;
    panel.y = 421;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = BAND_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = dim;
    panel.color_top_right = bright;
    panel.color_bottom_left = dim;
    panel.color_bottom_right = bright;
    panel.blended = 1;
    panel.order = BAND_ORDER;
    panel_queue(&panel);
    panel.x = band_right;
    panel.y = 426;
    panel.width = present_parameters.BackBufferWidth;
    panel.height = BAND_HEIGHT;
    panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    panel.blend = QUAD_BLEND_ALPHA;
    panel.outline = 0;
    panel.color = dim;
    panel.color_top_right = bright;
    panel.color_bottom_left = dim;
    panel.color_bottom_right = bright;
    panel.blended = 1;
    panel.order = BAND_ORDER;
    panel_queue(&panel);
    sprite_init(&sprite, BAND_MARK_IMAGE, band_left, 55, TEXT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.alpha = level * BAND_MARK_ALPHA;
    sprite_queue(&sprite);
    sprite_init(&sprite, BAND_MARK_IMAGE,
                present_parameters.BackBufferWidth + band_right, 423,
                TEXT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.alpha = level * BAND_MARK_ALPHA;
    sprite_queue(&sprite);
    if (prompt_shown) {
#ifdef NGB_ARM64
        const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
        const char *text = text_for(PRESS_TEXT_ID, text_language);
        sprite_init(&sprite, BUTTON_X_IMAGE, 528, 406, PRESS_ORDER);
        float press = pulse_level * press_alpha * level;
        sprite.alpha = press;
        sprite_queue(&sprite);
        if (text) {
            Label label;
            label_init(&label, text, 554, 408, PRESS_ORDER, FONT_OTHER);
            label.alpha = press;
            Vector box;
            label_measure(&box, &label);
            if (box.z > PRESS_WIDTH_MOST) {
                float narrow = PRESS_WIDTH_MOST / box.z;
                label.scale_x *= narrow;
            }
            label_draw(&label);
        }
        loading_mark_draw_at(mark_alpha, mark_x, mark_y, install_screen_steps);
    }
    install_text_draw(text_alpha);
}

// the text's place, in pixels. it fades out past TEXT_TOP and TEXT_BOTTOM
#define TEXT_X 90
#define TEXT_JAPANESE_SHIFT 22 // to the left
#define TEXT_TOP 70
#define TEXT_BOTTOM 400
#define TEXT_WIDTH_MOST 600.0F
#define TEXT_WAIT_SECONDS 3 // before it scrolls
#define TEXT_SCROLL 0.2F
#define TEXT_RESTART 400 // how far below TEXT_TOP it comes round

// draw the text, and scroll it once the prompt has shown for a while. it
// comes round when its last line has passed TEXT_TOP
void install_text_draw(float alpha)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    float level = install_screen_level * alpha;
    const char *text = text_for(install_text_id, text_language);
    if (!text) {
        return;
    }
    Label label;
    Vector box;
    label_init(&label, text, 0, 0, TEXT_ORDER, install_text_font);
    // @hack redundant: both labels repeat label_init's anchor and scales. the
    // second repeats the fade span too
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    label.scale_x = label.scale_y = 1.0F;
    label.line_limit = LABEL_ALL_LINES;
    unsigned short lines = label_measure(&box, &label);
    if (install_screen_state >= INSTALL_SCREEN_PROMPT &&
        install_screen_state <= INSTALL_SCREEN_CLOSING &&
        install_text_wait++ > steps_per_second * TEXT_WAIT_SECONDS) {
        short end;
        if (language != LANGUAGE_JAPANESE) {
            end = float_to_int((float)font_char_height(install_text_font) *
                               lines);
        } else {
            float line =
                font_char_height(install_text_font) * FONT_FULL_WIDTH_SCALE;
            end = float_to_int(line * lines);
        }
        install_text_scroll += TEXT_SCROLL;
        if (install_text_scroll > end) {
            install_text_scroll = -TEXT_RESTART;
        }
    }
    short scroll = float_to_int(install_text_scroll + 0.5F);
    label_init(&label, text, TEXT_X, TEXT_TOP - scroll, TEXT_ORDER,
               install_text_font);
    label.alpha = level;
    label.scale_x = label.scale_y = 1.0F;
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    if (box.z > TEXT_WIDTH_MOST) {
        label.scale_x *= TEXT_WIDTH_MOST / box.z;
    }
    label.line_limit = LABEL_ALL_LINES;
    label.fades = 1;
    label.fade_top = TEXT_TOP;
    label.fade_bottom = TEXT_BOTTOM;
    label.fade_span = LABEL_FADE_SPAN;
    if (language == LANGUAGE_JAPANESE) {
        label.place.x -= TEXT_JAPANESE_SHIFT;
    }
    label_draw(&label);
}
