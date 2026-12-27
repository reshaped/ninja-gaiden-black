// the chapter screen's draw

#include <math.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/world.h"
#include "map/map.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/choice.h"
#include "menu/mission_end.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/saved_game.h"
#include "sound/play.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/draw_list.h"
#include "ui/label.h"
#include "ui/loading_mark.h"
#include "ui/number.h"
#include "ui/pulse.h"
#include "ui/results.h"
#include "ui/screen.h"
#include "ui/side_banner.h"
#include "ui/sprite.h"

// the orders of the screen's layers on the draw list, from the back. the black
// that lifts off the screen lies over them all, at DRAW_INIT_ORDER
#define BLACK_ORDER 0x1b7
#define BANNER_ORDER 0x1b8
#define BACKDROP_ORDER 0x1b9
#define FLASH_ORDER 0x1ba // the bands' too
#define DIM_ORDER 0x1bb
#define EDGES_ORDER 0x1bc
#define FRAME_ORDER 0x1bd
#define TITLE_ORDER 0x1cc // shared by number, name and prompt
#define GLOW_ORDER 0x1cd
#define TITLE_MARK_ORDER 0x1ce

// the timeline of CHAPTER_SCREEN_SHOWING. a _STEP counts from the state's
// start, and a _STEPS is a span
#define SHADE_LIFT_STEPS 100 // the black over the screen lifts
// from this step to SHOWN_STEP the edges fade in and the glows settle over the
// title, number and name
#define EDGES_STEP 80
// the title, the number, the name, the frame and the flash show, and the bands
// start to close in
#define SHOWN_STEP 120
// from SHOWN_STEP the glows' alpha falls from 1 to 1 - GLOW_FALL over
// GLOW_FALL_STEPS. it then pulses
#define GLOW_FALL_STEPS 10
#define GLOW_FALL 0.83F
#define BANDS_CLOSE_STEPS 8
#define BANDS_FADE_STEP 180 // the bands' faint ends fade out from here
#define LOADING_IN_STEP 140
// the fades of the flash, the title's mark, the name's text, the loading mark
// and the prompt to go on
#define FADE_STEPS 20

#define BACKDROP_IMAGE 0x2e3
#define FRAME_IMAGE 0x2e4
#define BACKDROP_IMAGE_MISSION 0x7fe
#define FRAME_IMAGE_MISSION 0x7ff
#define TITLE_IMAGE 0x2e9
#define TITLE_GLOW_IMAGE 0x2ea
#define TITLE_MARK_IMAGE 0xb8
#define DIGIT_IMAGE 0x32d
#define DIGIT_GLOW_IMAGE 0x337
#define NAME_IMAGE 0x2ed
#define NAME_GLOW_IMAGE 0x2fd
#define NAME_IMAGE_JAPANESE 0x30d
#define NAME_GLOW_IMAGE_JAPANESE 0x31d
#define TITLE_SOUND 0xa7

// where the title, the number and the name stand, in pixels. their glows move
// there from _START
#define TITLE_Y_START 60
#define TITLE_Y 182
#define NUMBER_Y_START 230
#define NUMBER_Y 200
#define NAME_Y_START 480
#define NAME_Y 243
#define TITLE_MARK_LEFT 56
#define TITLE_MARK_Y 169
#define TENS_LEFT 12
#define DIGIT_SPACING 20
// the last chapter whose title, number and name are images
#define CHAPTER_TITLED_LAST 15

// the glows' scales as they come in fall from GLOW_SCALE_START to 1 for the
// title's glow, and to GLOW_SCALE for the others
#define GLOW_SCALE_START 5.0F
#define GLOW_SCALE 1.25F
// pulse alpha ranges from 0 to 255. the glow takes GLOW_PULSE_STEPS to reach
// GLOW_ALPHA_HIGH and the same time to fade
#define GLOW_ALPHA_HIGH 128
#define GLOW_PULSE_STEPS 60
// the backdrop's alpha swings between these, BACKDROP_SWING_SECONDS each way
#define BACKDROP_ALPHA_HIGH 51
#define BACKDROP_ALPHA_LOW 25
#define BACKDROP_SWING_SECONDS 2
// the title mark pulses between this alpha and 255, one second each way
#define TITLE_MARK_ALPHA_LOW 204

// each of the backdrop's two layers is a row of images, as high as the screen
// and scrolling left
#define BACKDROP_SPRITES 4 // a layer's images
#define BACKDROP_IMAGE_SIZE 256.0F // in pixels
#define BACKDROP_OVERLAP 4 // of each image with the one before, in pixels
#define BACKDROP_NEAR_SPEED (5.0F / 12) // in pixels a step
#define BACKDROP_FAR_SPEED 0.25F
#define EDGE_HEIGHT 90
#define BOTTOM_EDGE_Y 390
#define FRAME_RIGHT_X 512
#define FRAME_BOTTOM_Y 416
#define FRAME_ALPHA 0.3F // the frame's highest alpha, 0 to 1
// the highest alphas, 0 to 255
#define FLASH_ALPHA 77.0F
#define DIM_ALPHA 127.5F

// draw the name of chapter_shown as a text, under its image
void chapter_name_draw(float alpha);
// queue two lines across the top from top_x, and two across the bottom from
// bottom_x, at level's alpha. faint scales the alpha of the top lines' right
// ends and of the bottom lines' left ends
void chapter_screen_bands_queue(short top_x, short bottom_x, float level,
                                float faint);
// draw the prompt to go on
void chapter_screen_proceed_draw(float alpha);

// @hack spelling: each state and phase calls screen_middle. one local before
// the switch could hold that value
static inline int screen_middle(void)
{
    return present_parameters.BackBufferWidth / 2;
}

void chapter_screen_draw(void)
{
    int images[2] = {BACKDROP_IMAGE, FRAME_IMAGE};
    int images_mission[2] = {BACKDROP_IMAGE_MISSION, FRAME_IMAGE_MISSION};
    int *backdrop_frame;
    if (game_mode_running == MODE_MISSION_PLAY) {
        backdrop_frame = images_mission;
    } else {
        backdrop_frame = images;
    }
    // @hack redundant: every state that draws overwrites these initial zero
    // offsets
    int loading_x = 0;
    int loading_y = 0;
    float level = screen_level;
    float prompt_pulse = 0.0F;
    int middle;
    float glow_alpha;
    float edge_alpha;
    float swell;
    int title_y;
    int name_y;
    int number_y;
    int title_glow_shown;
    int tens_and_name_glows_shown;
    int units_glow_shown;
    int title_shown;
    int name_shown;
    int number_shown;
    int name_text_shown;
    float name_text_alpha;
    int prompt_and_loading_mark_shown;
    float loading_alpha;
    float proceed_alpha;
    float shade_alpha;
    int bands_top_x;
    int bands_bottom_x;
    float bands_faint;
    float frame_alpha;
    float flash;
    int flashing;
    float title_mark_fade;
    float title_mark_pulse;
    float backdrop_alpha;
    switch (chapter_screen_state) {
    case CHAPTER_SCREEN_SHOWING: {
        int step = CHAPTER_SCREEN_SHOWING_STEPS - screen_steps_left;
        if (step < EDGES_STEP) {
            glow_alpha = 0.0F;
            edge_alpha = 0.0F;
            swell = 1.0F;
            middle = screen_middle();
            title_y = TITLE_Y_START;
            name_y = NAME_Y_START;
            number_y = NUMBER_Y_START;
            title_glow_shown = 0;
            tens_and_name_glows_shown = 0;
            units_glow_shown = 0;
        } else if (step <= SHOWN_STEP) {
            float rise =
                (float)(step - EDGES_STEP) * (1.0F / (SHOWN_STEP - EDGES_STEP));
            rise *= rise;
            swell = 1.0F - rise;
            glow_alpha = rise;
            edge_alpha = rise;
            middle = screen_middle();
            title_y =
                float_to_int(rise * (TITLE_Y - TITLE_Y_START)) + TITLE_Y_START;
            name_y =
                float_to_int(rise * (NAME_Y - NAME_Y_START)) + NAME_Y_START;
            number_y = float_to_int(rise * (NUMBER_Y - NUMBER_Y_START)) +
                       NUMBER_Y_START;
            title_glow_shown = 1;
            tens_and_name_glows_shown = 1;
            units_glow_shown = 1;
        } else if (step <= SHOWN_STEP + GLOW_FALL_STEPS) {
            float fall = (float)(step - SHOWN_STEP) * (1.0F / GLOW_FALL_STEPS);
            glow_alpha = 1.0F - fall * GLOW_FALL;
            edge_alpha = 1.0F;
            swell = 0.0F;
            middle = screen_middle();
            title_y = TITLE_Y;
            name_y = NAME_Y;
            number_y = NUMBER_Y;
            title_glow_shown = 1;
            tens_and_name_glows_shown = 1;
            units_glow_shown = 1;
        } else {
            glow_alpha = (float)pulse(screen_steps, 0, GLOW_ALPHA_HIGH,
                                      GLOW_PULSE_STEPS) *
                         (1.0F / 255.0F);
            edge_alpha = 1.0F;
            swell = 0.0F;
            middle = screen_middle();
            title_y = TITLE_Y;
            name_y = NAME_Y;
            number_y = NUMBER_Y;
            title_glow_shown = 1;
            tens_and_name_glows_shown = 1;
            units_glow_shown = 1;
        }
        if (game_mode_running != MODE_MISSION_PLAY && step == SHOWN_STEP) {
            bank_sound_start(TITLE_SOUND, SOUND_NO_UNIT);
        }
        if (step < SHOWN_STEP) {
            title_shown = 0;
            name_shown = 0;
            number_shown = 0;
        } else {
            title_shown = 1;
            name_shown = 1;
            number_shown = 1;
        }
        if (step < SHOWN_STEP) {
            name_text_shown = 0;
            name_text_alpha = 0.0F;
        } else if (step <= SHOWN_STEP + FADE_STEPS) {
            name_text_shown = 1;
            name_text_alpha = (float)(step - SHOWN_STEP) * (1.0F / FADE_STEPS);
        } else {
            name_text_shown = 1;
            name_text_alpha = 1.0F;
        }
        if (step < LOADING_IN_STEP) {
            prompt_and_loading_mark_shown = 0;
            loading_alpha = 0.0F;
            loading_x = LOADING_MARK_SLIDE_DISTANCE;
            loading_y = -LOADING_MARK_SLIDE_DISTANCE;
        } else if (step <= LOADING_IN_STEP + FADE_STEPS) {
            prompt_and_loading_mark_shown = 1;
            float part = (float)(step - LOADING_IN_STEP) * (1.0F / FADE_STEPS);
            loading_alpha = part;
            float away = 1.0F - part;
            // @hack spelling: level_clamp written out, here and below
            if (away > 1.0F) {
                away = 1.0F;
            } else if (away < 0.0F) {
                away = 0.0F;
            }
            away *= away;
            // @hack type: ceil takes the offset cast to double, here and as the
            // loading mark leaves. ceilf takes a float without the cast
            loading_x = float_to_int(
                ceil((double)(away * LOADING_MARK_SLIDE_DISTANCE)));
            loading_y = float_to_int(
                ceil((double)(away * -LOADING_MARK_SLIDE_DISTANCE)));
        } else {
            prompt_and_loading_mark_shown = 1;
            loading_alpha = 1.0F;
            loading_y = 0;
            loading_x = 0;
        }
        proceed_alpha = 0.0F;
        if (step <= SHADE_LIFT_STEPS) {
            shade_alpha = 1.0F - (float)step * (1.0F / SHADE_LIFT_STEPS);
        } else {
            shade_alpha = 0.0F;
        }
        if (step < SHOWN_STEP) {
            bands_top_x = present_parameters.BackBufferWidth;
            bands_bottom_x = -present_parameters.BackBufferWidth;
            bands_faint = 1.0F;
        } else if (step <= SHOWN_STEP + BANDS_CLOSE_STEPS) {
            float close =
                (float)(step - SHOWN_STEP) * (1.0F / BANDS_CLOSE_STEPS);
            const float &square = close * close;
            float open = 1.0F - square;
            bands_top_x =
                float_to_int((float)present_parameters.BackBufferWidth * open);
            // @hack redundant: bands_bottom_x converted from the width again,
            // not set to -bands_top_x
            bands_bottom_x =
                -float_to_int((float)present_parameters.BackBufferWidth * open);
            bands_faint = 1.0F;
        } else if (step < BANDS_FADE_STEP) {
            bands_faint = 1.0F;
            bands_top_x = 0;
            bands_bottom_x = 0;
        } else if (step <= CHAPTER_SCREEN_SHOWING_STEPS) {
            bands_faint =
                1.0F -
                (float)(step - BANDS_FADE_STEP) *
                    (1.0F / (CHAPTER_SCREEN_SHOWING_STEPS - BANDS_FADE_STEP));
            bands_top_x = 0;
            bands_bottom_x = 0;
        } else {
            bands_faint = 0.0F;
            bands_top_x = 0;
            bands_bottom_x = 0;
        }
        frame_alpha = 0.0F;
        if (step >= SHOWN_STEP) {
            frame_alpha = 1.0F;
        }
        if (step >= SHOWN_STEP && step <= SHOWN_STEP + FADE_STEPS) {
            flash = 1.0F - (float)(step - SHOWN_STEP) * (1.0F / FADE_STEPS);
            flashing = 1;
        } else {
            flash = 0.0F;
            flashing = 0;
        }
        if (step < SHOWN_STEP) {
            title_mark_pulse = title_mark_fade = 0.0F;
        } else if (step <= SHOWN_STEP + FADE_STEPS) {
            title_mark_pulse = title_mark_fade =
                (float)(step - SHOWN_STEP) * (1.0F / FADE_STEPS);
        } else {
            title_mark_pulse = title_mark_fade = 1.0F;
        }
        backdrop_alpha =
            (float)pulse(screen_steps, BACKDROP_ALPHA_HIGH, BACKDROP_ALPHA_LOW,
                         steps_per_second * BACKDROP_SWING_SECONDS) *
            (1.0F / 255.0F);
        break;
    }
    case CHAPTER_SCREEN_WAITING:
        // after the install, the loading mark leaves as the prompt fades in
        prompt_and_loading_mark_shown = 1;
        if (!install_waiting) {
            if (!chapter_screen_prompt_step) {
                chapter_screen_prompt_step = screen_steps;
                proceed_alpha = 0.0F;
                loading_alpha = 1.0F;
                loading_y = 0;
                loading_x = 0;
            } else if (screen_steps - chapter_screen_prompt_step <=
                       FADE_STEPS) {
                int since = screen_steps - chapter_screen_prompt_step;
                // @hack spelling: the slide's end tested again, not covered by
                // one test of since < FADE_STEPS
                if (since < FADE_STEPS) {
                    float away = (float)since * (1.0F / FADE_STEPS);
                    proceed_alpha = away;
                    loading_alpha = 1.0F - away;
                    if (away > 1.0F) {
                        away = 1.0F;
                    } else if (away < 0.0F) {
                        away = 0.0F;
                    }
                    away *= away;
                    loading_x = float_to_int(
                        ceil((double)(away * -LOADING_MARK_SLIDE_DISTANCE)));
                    loading_y = float_to_int(
                        ceil((double)(away * LOADING_MARK_SLIDE_DISTANCE)));
                } else {
                    loading_alpha = 0.0F;
                    proceed_alpha = 1.0F;
                    loading_y = 0;
                    loading_x = 0;
                }
            } else {
                loading_alpha = 0.0F;
                proceed_alpha = 1.0F;
                loading_y = 0;
                loading_x = 0;
            }
        } else if (!chapter_screen_prompt_step) {
            loading_alpha = 1.0F;
            proceed_alpha = 0.0F;
            loading_y = 0;
            loading_x = 0;
        } else {
            loading_alpha = 0.0F;
            proceed_alpha = 1.0F;
            loading_y = 0;
            loading_x = 0;
        }
        middle = screen_middle();
        flashing = 0;
        bands_top_x = 0;
        bands_bottom_x = 0;
        name_text_shown = 1;
        title_glow_shown = 1;
        tens_and_name_glows_shown = 1;
        units_glow_shown = 1;
        title_shown = 1;
        name_shown = 1;
        number_shown = 1;
        swell = 0.0F;
        bands_faint = 0.0F;
        shade_alpha = 0.0F;
        title_y = TITLE_Y;
        name_y = NAME_Y;
        number_y = NUMBER_Y;
        edge_alpha = 1.0F;
        frame_alpha = 1.0F;
        name_text_alpha = 1.0F;
        backdrop_alpha =
            (float)pulse(screen_steps, BACKDROP_ALPHA_HIGH, BACKDROP_ALPHA_LOW,
                         steps_per_second * BACKDROP_SWING_SECONDS) *
            (1.0F / 255.0F);
        prompt_pulse = (float)pulse(screen_steps, 255, 0, steps_per_second) *
                       (1.0F / 255.0F);
        glow_alpha =
            (float)pulse(screen_steps, 0, GLOW_ALPHA_HIGH, GLOW_PULSE_STEPS) *
            (1.0F / 255.0F);
        title_mark_pulse = (float)pulse(screen_steps, TITLE_MARK_ALPHA_LOW, 255,
                                        steps_per_second) *
                           (1.0F / 255.0F);
        title_mark_fade = 1.0F;
        break;
    case CHAPTER_SCREEN_FADING:
    case CHAPTER_SCREEN_CHANGE_FADING:
        prompt_and_loading_mark_shown = 1;
        loading_y = 0;
        loading_x = 0;
        middle = screen_middle();
        bands_top_x = 0;
        bands_bottom_x = 0;
        flashing = 0;
        name_text_shown = 1;
        title_shown = 1;
        name_shown = 1;
        number_shown = 1;
        title_glow_shown = 1;
        tens_and_name_glows_shown = 1;
        units_glow_shown = 1;
        loading_alpha = 0.0F;
        bands_faint = 0.0F;
        shade_alpha = 0.0F;
        swell = 0.0F;
        proceed_alpha = 1.0F;
        name_text_alpha = 1.0F;
        edge_alpha = 1.0F;
        frame_alpha = 1.0F;
        title_y = TITLE_Y;
        name_y = NAME_Y;
        number_y = NUMBER_Y;
        backdrop_alpha =
            (float)pulse(screen_steps, BACKDROP_ALPHA_HIGH, BACKDROP_ALPHA_LOW,
                         steps_per_second * BACKDROP_SWING_SECONDS) *
            (1.0F / 255.0F);
        prompt_pulse = (float)pulse(screen_steps, 255, 0, steps_per_second) *
                       (1.0F / 255.0F);
        glow_alpha =
            (float)pulse(screen_steps, 0, GLOW_ALPHA_HIGH, GLOW_PULSE_STEPS) *
            (1.0F / 255.0F);
        title_mark_pulse = (float)pulse(screen_steps, TITLE_MARK_ALPHA_LOW, 255,
                                        steps_per_second) *
                           (1.0F / 255.0F);
        title_mark_fade = 1.0F;
        level = 1.0F;
        break;
    }
    // each layer's scroll wraps after two images, an image and its mirror
    float steps = (float)screen_steps;
    chapter_screen_scroll_near =
        -(float_to_int(steps * BACKDROP_NEAR_SPEED) %
          (present_parameters.BackBufferHeight * 2 - 2 * BACKDROP_OVERLAP));
    chapter_screen_scroll_far =
        -(float_to_int(steps * BACKDROP_FAR_SPEED) %
          (present_parameters.BackBufferHeight * 2 - 2 * BACKDROP_OVERLAP));
    int name_image;
    int name_glow_image;
    if (language == LANGUAGE_JAPANESE) {
        name_image = chapter_shown + NAME_IMAGE_JAPANESE;
        name_glow_image = chapter_shown + NAME_GLOW_IMAGE_JAPANESE;
    } else {
        name_image = chapter_shown + NAME_IMAGE;
        name_glow_image = chapter_shown + NAME_GLOW_IMAGE;
    }
    Panel panel;
    // @hack type: the 0.0 branch promotes level to double before the cast back
    // to float
    Vector black;
    black.w = (((float)(true ? level : 0.0) * 255.0F));
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = (unsigned int)(int)black.w << 24;
    panel.order = BLACK_ORDER;
    panel_queue(&panel);
    Vector shade = {0.0F, 0.0F, 0.0F, shade_alpha * 255.0F};
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = color_from_vector(&shade);
    // @hack redundant: the order panel_init gives the panel
    panel.order = DRAW_INIT_ORDER;
    panel_queue(&panel);
    if (chapter_screen_state == CHAPTER_SCREEN_LOADING) {
        return;
    }
    int banner_image =
        image_catalog_image(chapter_shown, CATALOG_CHAPTER_IMAGE, 0);
    if (saved_game.play_mode == PLAY_MODE_STORY) {
        side_banner_queue(banner_image, level, BANNER_ORDER, 1);
    } else {
        side_banner_queue_wide(banner_image, level, BANNER_ORDER, 1);
    }
    Sprite sprite;
    for (int i = 0; i < BACKDROP_SPRITES; i++) {
        sprite_init(&sprite, backdrop_frame[0], 0, 0, BACKDROP_ORDER);
        sprite.alpha = backdrop_alpha * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.x =
            (present_parameters.BackBufferHeight - BACKDROP_OVERLAP) * i +
            chapter_screen_scroll_near;
        sprite.scale_x = sprite.scale_y =
            (float)present_parameters.BackBufferHeight *
            (1.0F / BACKDROP_IMAGE_SIZE);
        sprite.flip_x = (i & 1) ? SPRITE_FLIPPED : SPRITE_UNFLIPPED;
        sprite_queue(&sprite);
    }
    for (int i = 0; i < BACKDROP_SPRITES; i++) {
        sprite_init(&sprite, backdrop_frame[0], 0, 0, BACKDROP_ORDER);
        sprite.alpha = backdrop_alpha * level;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.x =
            (present_parameters.BackBufferHeight - BACKDROP_OVERLAP) * i +
            chapter_screen_scroll_far;
        sprite.scale_x = sprite.scale_y =
            (float)present_parameters.BackBufferHeight *
            (1.0F / BACKDROP_IMAGE_SIZE);
        // @hack spelling: arithmetic picks the flip. the test that the near
        // layer uses could pick it too
        sprite.flip_x = 1 - (i & 1) * 2;
        sprite_queue(&sprite);
    }
    if (flashing) {
        Vector white;
        white.w = ((flash * FLASH_ALPHA));
        panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
                   present_parameters.BackBufferHeight);
        // @hack redundant: the panel blends a single colour. setting color
        // alone would draw it
        unsigned int color = ((unsigned int)(int)white.w << 24) | 0xffffffU;
        panel.color = color;
        panel.color_top_right = color;
        panel.color_bottom_left = color;
        panel.color_bottom_right = color;
        panel.blended = 1;
        panel.order = FLASH_ORDER;
        panel_queue(&panel);
    }
    // dark edges at the top and bottom of the screen fade toward its middle
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth, EDGE_HEIGHT);
    unsigned int edge = (unsigned int)(int)(edge_alpha * level * 255.0F) << 24;
    panel.color = edge;
    panel.color_top_right = edge;
    panel.color_bottom_left = 0;
    panel.color_bottom_right = 0;
    panel.blended = 1;
    panel.order = EDGES_ORDER;
    panel_queue(&panel);
    panel_init(&panel, 0, BOTTOM_EDGE_Y, present_parameters.BackBufferWidth,
               EDGE_HEIGHT);
    panel.color = 0;
    panel.color_top_right = 0;
    panel.color_bottom_left = edge;
    panel.color_bottom_right = edge;
    panel.blended = 1;
    panel.order = EDGES_ORDER;
    panel_queue(&panel);
    Vector dimming = {0.0F, 0.0F, 0.0F, frame_alpha * level * DIM_ALPHA};
    panel_init(&panel, 0, 0, present_parameters.BackBufferWidth,
               present_parameters.BackBufferHeight);
    panel.color = color_from_vector(&dimming);
    panel.order = DIM_ORDER;
    panel_queue(&panel);
    sprite_init(&sprite, backdrop_frame[1], 0, 0, FRAME_ORDER);
    sprite.alpha = frame_alpha * level * FRAME_ALPHA;
    sprite_queue(&sprite);
    sprite.x = FRAME_RIGHT_X;
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.y = FRAME_BOTTOM_Y;
    sprite.flip_y = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite.x = 0;
    sprite.flip_x = SPRITE_UNFLIPPED;
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    if (chapter_shown <= CHAPTER_TITLED_LAST) {
        if (title_shown) {
            sprite_init(&sprite, TITLE_IMAGE, middle, title_y, TITLE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = level;
            sprite_queue(&sprite);
        }
        if (title_glow_shown) {
            sprite_init(&sprite, TITLE_GLOW_IMAGE, middle, title_y, GLOW_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = glow_alpha * level;
            sprite.scale_x = sprite.scale_y =
                swell * (GLOW_SCALE_START - 1.0F) + 1.0F;
            sprite_queue(&sprite);
        }
        sprite_init(&sprite, TITLE_MARK_IMAGE, middle - TITLE_MARK_LEFT,
                    TITLE_MARK_Y, TITLE_MARK_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.alpha = title_mark_fade * title_mark_pulse * level;
        sprite_queue(&sprite);
        // @hack redundant: the last four digits, never written or read
        unsigned short digits[6];
        int x = middle;
        number_digits_split(digits, chapter_shown + 1, 2);
        if (digits[1] > 0) {
            x -= TENS_LEFT;
            sprite_init(&sprite, digits[1] + DIGIT_IMAGE, x, number_y,
                        TITLE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = level;
            if (number_shown) {
                sprite_queue(&sprite);
            }
            sprite_init(&sprite, digits[1] + DIGIT_GLOW_IMAGE, x, number_y,
                        GLOW_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = glow_alpha * level;
            sprite.scale_x = sprite.scale_y =
                swell * (GLOW_SCALE_START - GLOW_SCALE) + GLOW_SCALE;
            if (tens_and_name_glows_shown) {
                sprite_queue(&sprite);
            }
            x += DIGIT_SPACING;
        }
        sprite_init(&sprite, digits[0] + DIGIT_IMAGE, x, number_y, TITLE_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = level;
        if (number_shown) {
            sprite_queue(&sprite);
        }
        sprite_init(&sprite, digits[0] + DIGIT_GLOW_IMAGE, x, number_y,
                    GLOW_ORDER);
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        sprite.alpha = glow_alpha * level;
        sprite.order = TITLE_ORDER;
        sprite.scale_x = sprite.scale_y =
            swell * (GLOW_SCALE_START - GLOW_SCALE) + GLOW_SCALE;
        if (units_glow_shown) {
            sprite_queue(&sprite);
        }
        if (name_shown) {
            sprite_init(&sprite, name_image, middle, name_y, TITLE_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = level;
            sprite_queue(&sprite);
        }
        if (tens_and_name_glows_shown) {
            sprite_init(&sprite, name_glow_image, middle, name_y, GLOW_ORDER);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.alpha = glow_alpha * level;
            sprite.scale_x = sprite.scale_y =
                swell * (GLOW_SCALE_START - GLOW_SCALE) + GLOW_SCALE;
            sprite_queue(&sprite);
        }
    }
    if (name_text_shown) {
        chapter_name_draw(name_text_alpha * level);
    }
#ifdef NGB_ARM64
    shape.off();
#endif
    chapter_screen_bands_queue(bands_top_x, bands_bottom_x, level, bands_faint);
    if (prompt_and_loading_mark_shown) {
        chapter_screen_proceed_draw(proceed_alpha * prompt_pulse * level);
        loading_mark_draw_at(loading_alpha, loading_x, loading_y, screen_steps);
    }
    if (game_mode_running == MODE_MISSION_PLAY) {
        mission_title_step_draw();
    }
}

#define CHAPTER_NAME_TEXT_GROUP 15
#define NAME_TEXT_X 360 // for FONT_FULL_WIDTH alone
#define NAME_TEXT_Y 277
#define NAME_TEXT_SCALE 0.935F
#define NAME_TEXT_WIDTH 583.0F // a wider name is narrowed to this

void chapter_name_draw(float alpha)
{
    Vector box;
    Label label;
    int id = TEXT_ID(CHAPTER_NAME_TEXT_GROUP, chapter_shown);
    unsigned char read_language;
    // @hack type: test only the low byte of language
    if ((unsigned char)language != LANGUAGE_JAPANESE) {
        read_language = TEXT_OTHER;
    } else {
        read_language = TEXT_JAPANESE;
    }
    int font = screen_font;
    const char *text = text_for(id, read_language);
    if (!text) {
        return;
    }
    label_init(&label, text, NAME_TEXT_X, NAME_TEXT_Y, TITLE_ORDER, font);
    label.alpha = alpha;
    // the name's middle stands at NAME_TEXT_X in FONT_FULL_WIDTH, and at the
    // screen's middle in any other font
    label.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
    if (font == FONT_FULL_WIDTH) {
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
    }
    label.scale_x = label.scale_y = NAME_TEXT_SCALE;
    label.line_limit = LABEL_ALL_LINES;
    label_measure(&box, &label);
    if (box.z > NAME_TEXT_WIDTH) {
        float narrow = NAME_TEXT_WIDTH / box.z;
        label.scale_x *= narrow;
    }
    label_measure(&box, &label);
    if (font != FONT_FULL_WIDTH) {
        int width = present_parameters.BackBufferWidth;
        label.place.x = width / 2 - float_to_int(box.z * 0.5F);
    }
    label_draw(&label);
}

#define BAND_TOP_Y 53
#define BAND_TOP_SECOND_Y 58
#define BAND_BOTTOM_Y 421
#define BAND_BOTTOM_SECOND_Y 426
#define BAND_HEIGHT 2
#define BAND_ALPHA 64.0F // the lines' highest, 0 to 255

void chapter_screen_bands_queue(short top_x, short bottom_x, float level,
                                float faint)
{
    Vector white = {255.0F, 255.0F, 255.0F, level * BAND_ALPHA};
    Vector faint_white = {255.0F, 255.0F, 255.0F, level * faint * BAND_ALPHA};
    Panel panel;
    panel_init(&panel, top_x, BAND_TOP_Y, present_parameters.BackBufferWidth,
               BAND_HEIGHT);
    unsigned int bright_color = color_from_vector(&white);
    panel.colors[0] = bright_color;
    unsigned int faint_color = color_from_vector(&faint_white);
    panel.colors[1] = faint_color;
    panel.colors[2] = bright_color;
    panel.colors[3] = faint_color;
    panel.blended = 1;
    panel.order = FLASH_ORDER;
    panel_queue(&panel);
    panel_init(&panel, top_x, BAND_TOP_SECOND_Y,
               present_parameters.BackBufferWidth, BAND_HEIGHT);
    panel.colors[0] = bright_color;
    panel.colors[1] = faint_color;
    panel.colors[2] = bright_color;
    panel.colors[3] = faint_color;
    panel.blended = 1;
    panel.order = FLASH_ORDER;
    panel_queue(&panel);
    panel_init(&panel, bottom_x, BAND_BOTTOM_Y,
               present_parameters.BackBufferWidth, BAND_HEIGHT);
    panel.colors[0] = faint_color;
    panel.colors[1] = bright_color;
    panel.colors[2] = faint_color;
    panel.colors[3] = bright_color;
    panel.blended = 1;
    panel.order = FLASH_ORDER;
    panel_queue(&panel);
    panel_init(&panel, bottom_x, BAND_BOTTOM_SECOND_Y,
               present_parameters.BackBufferWidth, BAND_HEIGHT);
    panel.colors[0] = faint_color;
    panel.colors[1] = bright_color;
    panel.colors[2] = faint_color;
    panel.colors[3] = bright_color;
    panel.blended = 1;
    panel.order = FLASH_ORDER;
    panel_queue(&panel);
}

// the prompt to go on: the X button and its text
#define PROCEED_TEXT_ID 0x60
#define PROCEED_X 528
#define PROCEED_Y 406
#define PROCEED_TEXT_X 554
#define PROCEED_TEXT_Y 408
#define PROCEED_TEXT_WIDTH 90.0F // a wider text is narrowed to this

void chapter_screen_proceed_draw(float alpha)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    Vector box;
    Label label;
    Sprite sprite;
    const char *text = text_for(PROCEED_TEXT_ID, text_language);
    sprite_init(&sprite, BUTTON_X_IMAGE, PROCEED_X, PROCEED_Y, TITLE_ORDER);
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    label_init(&label, text, PROCEED_TEXT_X, PROCEED_TEXT_Y, TITLE_ORDER,
               FONT_OTHER);
    label.alpha = alpha;
    label_measure(&box, &label);
    if (box.z > PROCEED_TEXT_WIDTH) {
        float narrow = PROCEED_TEXT_WIDTH / box.z;
        label.scale_x *= narrow;
    }
    label_draw(&label);
}
