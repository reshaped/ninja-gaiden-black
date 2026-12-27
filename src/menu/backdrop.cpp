// the main menu screens' backdrop and banner, and the title screen

#include <d3d8types.h>
#include <stdlib.h>
#include <string.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/frame.h"
#include "game/mode_files.h"
#include "math/angle.h"
#include "math/ease.h"
#include "math/float_quotient.h"
#include "math/random.h"
#include "math/vector.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/front_end.h"
#include "menu/save_summary.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "save/system_save.h"
#include "scene/scene.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "ui/draw_list.h"
#include "ui/sprite.h"
#include "ui/sprite_script.h"
#include "menu/backdrop/values.inc"

struct TitleScript {
    int kind;
    int index;
};

BackdropLayerStart backdrop_layer_starts[BACKDROP_LAYERS] = {
#include "menu/backdrop/backdrop_layer_starts.inc"
};

unsigned int title_screen_enter_steps = TITLE_SCREEN_ENTER_STEPS_INITIAL;

// the step of TITLE_ENTERING that starts the music
unsigned int title_screen_sound_step = TITLE_SCREEN_SOUND_STEP_INITIAL;

unsigned int title_screen_leave_steps = TITLE_SCREEN_LEAVE_STEPS_INITIAL;

unsigned int title_screen_rise_steps = TITLE_SCREEN_RISE_STEPS_INITIAL;

unsigned int title_screen_fall_steps = TITLE_SCREEN_FALL_STEPS_INITIAL;

unsigned int title_screen_black_steps = TITLE_SCREEN_BLACK_STEPS_INITIAL;

// nothing in the game reads unread_43b6a0 or unread_43b6b0
int unread_43b6a0 = UNREAD_43B6A0_INITIAL;

Vector unread_43b6b0 = {
#include "menu/backdrop/unread_43b6b0.inc"
};

MenuBanner menu_banner = {
#include "menu/backdrop/menu_banner.inc"
};

// the middle image's level until TITLE_LEAVING brightens it to 1
float title_screen_middle_start = TITLE_SCREEN_MIDDLE_START_INITIAL;

float title_screen_marks_scale = TITLE_SCREEN_MARKS_SCALE_INITIAL;

short title_screen_lower_mark_y = TITLE_SCREEN_LOWER_MARK_Y_INITIAL;

short title_screen_upper_mark_y = TITLE_SCREEN_UPPER_MARK_Y_INITIAL;

// half a pulse, in steps
int title_screen_prompt_pulse_steps = TITLE_SCREEN_PROMPT_PULSE_STEPS_INITIAL;

short title_screen_prompt_y = TITLE_SCREEN_PROMPT_Y_INITIAL;

// pixels from either edge of the screen to images.inner_edge
short banner_inner_edge_inset = BANNER_INNER_EDGE_INSET_INITIAL;

// the banner's y in place, and out of sight
short banner_y_end = BANNER_Y_END_INITIAL;

short banner_y_start = BANNER_Y_START_INITIAL;

// the bounds of the middle band's pulse, in 256ths
unsigned char backdrop_middle_band_pulse_low =
    BACKDROP_MIDDLE_BAND_PULSE_LOW_INITIAL;

unsigned char backdrop_middle_band_pulse_high =
    BACKDROP_MIDDLE_BAND_PULSE_HIGH_INITIAL;

// pixels from the screen's top and bottom to the scroll bands' centres
int backdrop_scroll_band_margin = BACKDROP_SCROLL_BAND_MARGIN_INITIAL;

float backdrop_scroll_band_scale = BACKDROP_SCROLL_BAND_SCALE_INITIAL;

// the bounds of the scroll bands' pulse, in 256ths
unsigned char backdrop_scroll_band_pulse_low =
    BACKDROP_SCROLL_BAND_PULSE_LOW_INITIAL;

unsigned char backdrop_scroll_band_pulse_high =
    BACKDROP_SCROLL_BAND_PULSE_HIGH_INITIAL;

// the bounds of backdrop_bands_draw's pulse, in 256ths
unsigned char backdrop_bands_pulse_low = BACKDROP_BANDS_PULSE_LOW_INITIAL;

unsigned char backdrop_bands_pulse_high = BACKDROP_BANDS_PULSE_HIGH_INITIAL;

float backdrop_side_banner_share = BACKDROP_SIDE_BANNER_SHARE_INITIAL;

// the sprites' share of the backdrop's alpha
float backdrop_sprite_share = BACKDROP_SPRITE_SHARE_INITIAL;

// pixels from either edge of the screen to images.edge. nothing writes it
short banner_edge_inset;

// in pixels, from 0 down to -MIDDLE_BAND_SPACING
short backdrop_middle_band_scroll;

// the column's top, from the screen's foot up to -SCROLL_COLUMN_HEIGHT
short backdrop_scroll_column_y;

// in pixels, from 0 down to -SCROLL_BAND_SPACING
short backdrop_scroll_band_x;

Backdrop backdrop;

void title_screen_draw(TitleScreen *title);
void title_screen_title_queue(TitleScreen *title);
void title_screen_footer_queue(void);
void __stdcall title_screen_prompt_queue(TitleScreen *title);
void __stdcall title_screen_marks_queue(TitleScreen *title);
void __stdcall title_screen_scripts_step_draw(TitleScreen *title, float level);
float title_screen_middle_fade_in(TitleScreen *title);
float title_screen_level(TitleScreen *title);
float title_screen_middle_level(TitleScreen *title);

void backdrop_layer_step(BackdropLayer *layer)
{
    layer->steps++;
    layer->x = (int)(layer->steps * layer->start.x_speed) %
                   present_parameters.BackBufferWidth +
               layer->start.x;
    layer->y = (int)(layer->steps * layer->start.y_speed) %
                   present_parameters.BackBufferHeight +
               layer->start.y;
    for (int i = 0; i < BACKDROP_LAYER_IMAGES; i++) {
        layer->angles[i] =
            layer->steps * layer->start.turn_rates[i] + layer->start.angles[i];
    }
}

// angle is in degrees
void __stdcall backdrop_layer_image_queue(BackdropLayer *layer, int image,
                                          unsigned short order, float alpha,
                                          float angle)
{
    Sprite sprite;
    sprite_init(&sprite, image, layer->x, layer->y, order);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = layer->alpha * alpha;
    sprite.angle = radians_from_degrees(angle);
    sprite_queue(&sprite);
}

#define SPRITE_STEPS_LEAST 180
#define SPRITE_STEPS_RANGE 60
#define SPRITE_SCALE_START_LEAST 1.0F
// the game keeps these two among its read-only tables
extern const float sprite_scale_start_most = 1.4F;
extern const float sprite_scale_end_least = 1.6F;
#define SPRITE_SCALE_END_MOST 2.0F

static inline int random_remainder(int range)
{
    return rand() % range;
}

void backdrop_sprite_restart(BackdropSprite *sprite)
{
    int images[2] = {BACKDROP_SPRITE_FIRST_IMAGE, BACKDROP_SPRITE_SECOND_IMAGE};
    // @hack type: compute the remainder as unsigned even though rand()
    // returns int
    sprite->remaining = sprite->duration =
        (unsigned int)rand() % SPRITE_STEPS_RANGE + SPRITE_STEPS_LEAST;
    sprite->x = random_remainder(present_parameters.BackBufferWidth);
    sprite->y = random_remainder(present_parameters.BackBufferHeight);
    sprite->image = images[rand() & 1];
    sprite->scale_start = random_fraction() * (sprite_scale_start_most -
                                               SPRITE_SCALE_START_LEAST) +
                          SPRITE_SCALE_START_LEAST;
    sprite->scale_end =
        random_fraction() * (SPRITE_SCALE_END_MOST - sprite_scale_end_least) +
        sprite_scale_end_least;
}

#define SPRITE_FADE_IN_STEPS 80
#define SPRITE_FADE_OUT_STEPS 40

void __stdcall backdrop_sprite_draw(BackdropSprite *sprite,
                                    unsigned short order, float alpha)
{
    float level = backdrop_sprite_share * alpha;
    if (sprite->duration - sprite->remaining < SPRITE_FADE_IN_STEPS) {
        level = FLOAT_QUOTIENT((sprite->duration - sprite->remaining) * level,
                               SPRITE_FADE_IN_STEPS);
    } else if (sprite->remaining < SPRITE_FADE_OUT_STEPS) {
        level =
            FLOAT_QUOTIENT(sprite->remaining * level, SPRITE_FADE_OUT_STEPS);
    }
    Sprite queued;
    sprite_init(&queued, sprite->image, sprite->x, sprite->y, order);
    float scale = (float)sprite->remaining / (float)sprite->duration *
                      (sprite->scale_start - sprite->scale_end) +
                  sprite->scale_end;
    queued.scale_x = scale;
    queued.scale_y = scale;
    queued.alpha = level;
    queued.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&queued);
}

#define BACKDROP_PROGRESS_STEPS 20
#define BACKDROP_ALPHA_MOST 0.4F

Backdrop::Backdrop()
{
    progress.rise = BACKDROP_PROGRESS_STEPS;
    progress.fall = BACKDROP_PROGRESS_STEPS;
    progress.state.mode = PROGRESS_REST;
    progress.state.elapsed = 0;
    progress.state.value = 0.0F;
    alpha_most = BACKDROP_ALPHA_MOST;
}

void __stdcall backdrop_start(Backdrop *backdrop)
{
    backdrop->progress.state.mode = PROGRESS_REST;
    backdrop->progress.state.elapsed = 0;
    backdrop->progress.state.value = 0.0F;
    BackdropLayer *layer = backdrop->layers;
    BackdropLayerStart *start = backdrop_layer_starts;
    int i = 0;
    do {
        layer->steps = 0;
        layer->start = *start;
        layer->x = start->x;
        layer->y = start->y;
        // @hack spelling: read angles from the copy in layer->start
        layer->angles[0] = layer->start.angles[0];
        layer->angles[1] = layer->start.angles[1];
        layer->angles[2] = layer->start.angles[2];
        i++;
        start++;
        layer++;
    } while (i < BACKDROP_LAYERS);
    for (int j = 0; j < BACKDROP_SPRITES; j++) {
        BackdropSprite *sprite = &backdrop->sprites[j];
        backdrop_sprite_restart(sprite);
        // @bug arithmetic: if remaining starts at zero, backdrop_step counts
        // past zero and misses the restart. the resulting negative scale hides
        // the sprite
        sprite->remaining = rand() % sprite->duration;
    }
}

void backdrop_step(Backdrop *backdrop)
{
    progress_step(&backdrop->progress);
    backdrop->now.steps++;
    if (backdrop->progress.state.mode == PROGRESS_RISE) {
        backdrop->now.alpha =
            ease_inline(EASE_OUT_CUBIC,
                        progress_value_update(&backdrop->progress), 0.0F,
                        1.0F) *
            backdrop->alpha_most;
    } else {
        backdrop->now.alpha =
            progress_value_update(&backdrop->progress) * backdrop->alpha_most;
    }
    for (int i = 0; i < BACKDROP_LAYERS; i++) {
        backdrop_layer_step(&backdrop->layers[i]);
    }
    for (int i = 0; i < BACKDROP_SPRITES; i++) {
        if (--backdrop->sprites[i].remaining == 0) {
            backdrop_sprite_restart(&backdrop->sprites[i]);
        }
    }
}

#define BAND_SQUARE_IMAGE 0x6c5

#define BANDS_PULSE_SECONDS 3 // from its high to its low
#define SQUARE_OVERLAP 4 // in pixels, over the square before

// alternate squares are flipped, so the bands repeat after two
void __stdcall backdrop_bands_draw(Backdrop *backdrop)
{
    float level = backdrop->now.alpha;
    int steps = backdrop->now.steps;
    float pulse =
        pulse_between(steps, steps_per_second * BANDS_PULSE_SECONDS,
                      backdrop_bands_pulse_low, backdrop_bands_pulse_high);
    // @hack type: the remainder for offset is unsigned, though signed operands
    // are enough
    int offset =
        -(int)((unsigned int)steps * 2 %
               (present_parameters.BackBufferHeight * 2 - SQUARE_OVERLAP * 2));
    Vector black = {0.0F, 0.0F, 0.0F, 255.0F};
    Sprite sprite;
    for (int i = 0; i < 4; i++) {
        sprite_init(&sprite, BAND_SQUARE_IMAGE,
                    i * (present_parameters.BackBufferHeight - SQUARE_OVERLAP) +
                        offset,
                    0, backdrop->now.order + 5);
        sprite.scale_x = sprite.scale_y =
            present_parameters.BackBufferHeight / STRETCHED_IMAGE_SIZE;
        // @hack spelling: 1 - (i & 1) * 2 computes the flip that i & 1 ?
        // SPRITE_FLIPPED : 1 states directly
        sprite.flip_x = 1 - (i & 1) * 2;
        sprite.alpha = pulse * level;
        sprite.color = color_from_vector(&black);
        sprite_queue(&sprite);
    }
}

#define LAYER_FIRST_IMAGE 0x6ce
#define LAYER_SECOND_IMAGE 0x6cf
#define LAYER_THIRD_IMAGE 0x6d0

void __stdcall backdrop_layers_draw(Backdrop *backdrop)
{
    for (int i = 0; i < BACKDROP_LAYERS; i++) {
        BackdropLayer *layer = &backdrop->layers[i];
        float alpha = backdrop->now.alpha;
        unsigned short order = backdrop->now.order + 2;
        backdrop_layer_image_queue(layer, LAYER_FIRST_IMAGE, order, alpha,
                                   layer->angles[0]);
        backdrop_layer_image_queue(layer, LAYER_SECOND_IMAGE, order, alpha,
                                   layer->angles[1]);
        backdrop_layer_image_queue(layer, LAYER_THIRD_IMAGE, order, alpha,
                                   layer->angles[2]);
    }
}

#define SCROLL_BAND_SPACING 0x400 // in pixels, after which a band repeats
// offsets added to backdrop->now.steps before evaluating each pulse
#define SCROLL_BAND_PULSE_AHEAD 20
#define SCROLL_COLUMN_PULSE_AHEAD 30
// the bounds of the column's pulse, in 256ths
#define SCROLL_COLUMN_PULSE_LOW 25
#define SCROLL_COLUMN_PULSE_HIGH 38

#define SCROLL_BAND_IMAGE 0x6c9
#define SCROLL_COLUMN_TOP_IMAGE 0x6cc
#define SCROLL_COLUMN_MIDDLE_IMAGE 0x6cb
#define SCROLL_COLUMN_BOTTOM_IMAGE 0x6cd

// the column's images, at twice their size. each y is from the column's top
#define SCROLL_COLUMN_SCALE 2.0F
#define SCROLL_COLUMN_X 0x198
#define SCROLL_COLUMN_MIDDLE_X 0x219
#define SCROLL_COLUMN_MIDDLE_Y 0x103
#define SCROLL_COLUMN_BOTTOM_Y 0x226
#define SCROLL_COLUMN_HEIGHT 0x30c

// the bottom bands scroll left, the top ones right and the column up, each a
// pixel every other step
void __stdcall backdrop_scrolls_step_draw(Backdrop *backdrop)
{
    // half a pulse, in steps
    static int backdrop_scroll_band_pulse_steps = steps_per_second;
    float level = backdrop->now.alpha;
    float band_pulse = pulse_between(
        backdrop->now.steps + SCROLL_BAND_PULSE_AHEAD,
        backdrop_scroll_band_pulse_steps, backdrop_scroll_band_pulse_low,
        backdrop_scroll_band_pulse_high);
    float column_pulse = pulse_between(
        backdrop->now.steps + SCROLL_COLUMN_PULSE_AHEAD, steps_per_second,
        SCROLL_COLUMN_PULSE_LOW, SCROLL_COLUMN_PULSE_HIGH);
    // @hack spelling: repeat the parity test for each scroll
    if (!(backdrop->now.steps & 1)) {
        if (--backdrop_scroll_band_x < -SCROLL_BAND_SPACING) {
            backdrop_scroll_band_x = 0;
        }
    }
    if (!(backdrop->now.steps & 1)) {
        backdrop_scroll_column_y--;
        if (backdrop_scroll_column_y < -SCROLL_COLUMN_HEIGHT) {
            backdrop_scroll_column_y = present_parameters.BackBufferHeight;
        }
    }
    Sprite sprite;
    // @hack redundant: sprite_init already sets white
    Vector white = {255.0F, 255.0F, 255.0F, 255.0F};
    for (int i = 0; i < 2; i++) {
        sprite_init(&sprite, SCROLL_BAND_IMAGE,
                    i * SCROLL_BAND_SPACING + backdrop_scroll_band_x,
                    present_parameters.BackBufferHeight -
                        backdrop_scroll_band_margin,
                    backdrop->now.order + 3);
        sprite.alpha = band_pulse * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = backdrop_scroll_band_scale;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.color = color_from_vector(&white);
        sprite_queue(&sprite);
    }
    for (int i = 0; i < 2; i++) {
        sprite_init(&sprite, SCROLL_BAND_IMAGE,
                    i * SCROLL_BAND_SPACING -
                        present_parameters.BackBufferWidth -
                        backdrop_scroll_band_x,
                    backdrop_scroll_band_margin, backdrop->now.order + 3);
        sprite.alpha = band_pulse * level;
        sprite.anchor = ANCHOR(ANCHOR_START, ANCHOR_MIDDLE);
        sprite.scale_x = sprite.scale_y = backdrop_scroll_band_scale;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.color = color_from_vector(&white);
        sprite_queue(&sprite);
    }
    sprite_init(&sprite, SCROLL_COLUMN_TOP_IMAGE, SCROLL_COLUMN_X,
                backdrop_scroll_column_y, backdrop->now.order + 4);
    sprite.alpha = column_pulse * level;
    sprite.scale_x = sprite.scale_y = SCROLL_COLUMN_SCALE;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = color_from_vector(&white);
    sprite_queue(&sprite);
    sprite_init(&sprite, SCROLL_COLUMN_MIDDLE_IMAGE, SCROLL_COLUMN_MIDDLE_X,
                backdrop_scroll_column_y + SCROLL_COLUMN_MIDDLE_Y,
                backdrop->now.order + 4);
    sprite.alpha = column_pulse * level;
    sprite.scale_x = sprite.scale_y = SCROLL_COLUMN_SCALE;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = color_from_vector(&white);
    sprite_queue(&sprite);
    sprite_init(&sprite, SCROLL_COLUMN_BOTTOM_IMAGE, SCROLL_COLUMN_X,
                backdrop_scroll_column_y + SCROLL_COLUMN_BOTTOM_Y,
                backdrop->now.order + 4);
    sprite.alpha = column_pulse * level;
    sprite.scale_x = sprite.scale_y = SCROLL_COLUMN_SCALE;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = color_from_vector(&white);
    sprite_queue(&sprite);
}

#define MIDDLE_BAND_SPACING 0x300 // in pixels, after which it repeats
#define MIDDLE_BAND_PULSE_SECONDS 3 // from its high to its low
#define MIDDLE_BAND_SCALE 1.5F

#define MIDDLE_BAND_IMAGE 0x6c8

// the middle band scrolls left one pixel every other step
void __stdcall backdrop_middle_band_step_draw(Backdrop *backdrop)
{
    int pulse_steps = steps_per_second * MIDDLE_BAND_PULSE_SECONDS;
    int steps = backdrop->now.steps;
    float pulse =
        pulse_between(steps, pulse_steps, backdrop_middle_band_pulse_low,
                      backdrop_middle_band_pulse_high);
    if (!(steps & 1)) {
        if (--backdrop_middle_band_scroll < -MIDDLE_BAND_SPACING) {
            backdrop_middle_band_scroll = 0;
        }
    }
    Vector scale;
    scale.x = scale.y = MIDDLE_BAND_SCALE;
    for (int i = -1; i < 3; i++) {
        Sprite sprite;
        sprite_init(&sprite, MIDDLE_BAND_IMAGE,
                    i * MIDDLE_BAND_SPACING + backdrop_middle_band_scroll,
                    present_parameters.BackBufferHeight / 2,
                    backdrop->now.order + 1);
        sprite.scale_x = scale.x;
        sprite.scale_y = scale.y;
        sprite.alpha = backdrop->now.alpha * pulse;
        sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        // @hack redundant: sprite_init already sets white
        sprite.color = OPAQUE_WHITE;
        sprite_queue(&sprite);
    }
}

void backdrop_sprites_draw(Backdrop *backdrop)
{
    for (int i = 0; i < BACKDROP_SPRITES; i++) {
        backdrop_sprite_draw(&backdrop->sprites[i], backdrop->now.order + 6,
                             backdrop->now.alpha);
    }
}

// images.back's order. the others stand up to 3 above it
#define BANNER_ORDER 0x1d6

void menu_banner_draw(MenuBanner *banner)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    if (progress_value_update(&banner->progress) == 0.0F) {
        return;
    }
    float t = 1.0F - progress_value_update(&banner->progress);
    short middle = present_parameters.BackBufferWidth / 2;
    short y = (int)((1.0F - t * t) * (banner_y_end - banner_y_start)) +
              banner_y_start;
    Sprite sprite;
    sprite_init(&sprite, banner->images.back, middle, y, BANNER_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = present_parameters.BackBufferWidth / STRETCHED_IMAGE_SIZE;
    sprite_queue(&sprite);
    sprite_init(&sprite, banner->images.middle, middle, y, BANNER_ORDER + 1);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, banner->images.beside, middle - banner->inset, y,
                BANNER_ORDER + 1);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, banner->images.beside, middle + banner->inset, y,
                BANNER_ORDER + 1);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::left);
#endif
    sprite_init(&sprite, banner->images.inner_edge, banner_inner_edge_inset, y,
                BANNER_ORDER + 2);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
    sprite_init(&sprite, banner->images.edge, banner_edge_inset, y,
                BANNER_ORDER + 3);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.flip_x = SPRITE_FLIPPED;
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::right);
#endif
    sprite_init(&sprite, banner->images.inner_edge,
                present_parameters.BackBufferWidth - banner_inner_edge_inset, y,
                BANNER_ORDER + 2);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, banner->images.edge,
                present_parameters.BackBufferWidth - banner_edge_inset, y,
                BANNER_ORDER + 3);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
}

void menu_banner_start(const BannerImages *images, unsigned short inset)
{
    memcpy(&menu_banner.images, images, sizeof(menu_banner.images));
    menu_banner.inset = inset;
    progress_state_rise(&menu_banner.progress.state);
}

void menu_banner_step_draw(void)
{
    if (movie_playing != MOVIE_NONE) {
        return;
    }
    progress_step(&menu_banner.progress);
    menu_banner_draw(&menu_banner);
}

void title_screen_script_start(int kind)
{
    TitleScript scripts[4] = {{0, 0}, {1, 1}, {2, 0}, {3, 1}};
    scripted_sprites_reset();
    for (unsigned int i = 0; i < 4; i++) {
        if (kind == scripts[i].kind) {
            scripted_sprite_start(scripts[i].index);
            break;
        }
    }
    menu_banner.title.steps = 0;
    menu_banner.title.mode = TITLE_SCRIPT;
    menu_banner.title.kind = kind;
    menu_banner.title.script_steps = 0;
    menu_banner.title.fade = 1;
    menu_banner.title.fade_steps = 1;
}

#define TITLE_PANEL_ORDER 0x1b7 // below the scripts

void title_screen_step_draw(TitleScreen *title)
{
    if (title->mode == TITLE_OFF) {
        return;
    }
    if (scene_state == SCENE_STARTING || scene_state == SCENE_RUNNING ||
        scene_state == SCENE_WAITING) {
        if (title->fade < title->fade_steps) {
            float level = 1.0F - (float)title->fade / (float)title->fade_steps;
            title_screen_scripts_step_draw(title, level);
            int left = 0;
            Panel panel;
            panel_init(&panel, left, 0, present_parameters.BackBufferWidth,
                       present_parameters.BackBufferHeight);
            panel.order = TITLE_PANEL_ORDER;
            panel_set_alpha(&panel, level);
            panel_queue(&panel);
        }
    } else if (title->mode == TITLE_SCRIPT) {
        title_screen_scripts_step_draw(title, 1.0F);
    } else {
        title_screen_draw(title);
    }
}

#define TITLE_LEAVE_SOUND 0x5c

void title_screen_draw(TitleScreen *title)
{
    title_screen_title_queue(title);
    switch (title->mode) {
    case TITLE_LEAVING:
        if (title->steps <= title_screen_leave_steps) {
            title_screen_prompt_queue(title);
            title_screen_footer_queue();
        }
        title_screen_marks_queue(title);
        break;
    case TITLE_ENTERING:
        if (title->steps < title_screen_enter_steps) {
            break;
        }
        // then as TITLE_SHOWN
    case TITLE_SHOWN:
        title_screen_marks_queue(title);
        title_screen_prompt_queue(title);
        title_screen_footer_queue();
        break;
    }
    switch (title->mode) {
    case TITLE_ENTERING:
        if (title->steps == title_screen_sound_step) {
            music_play(TITLE_MUSIC);
        }
        break;
    case TITLE_LEAVING:
        if (title->steps == 0) {
            stream_sound_play(TITLE_LEAVE_SOUND, 0);
            screen_tint_start(2, SCREEN_TINT_WHITE, SCREEN_TINT_HELD, 0, 0xff,
                              0);
            screen_tint_fade_to(2, title_screen_leave_steps, 0xff);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
        }
        if (title->steps == title_screen_leave_steps + 1) {
            screen_tint_stop(2);
        }
        if (title->steps ==
            title_screen_leave_steps + title_screen_fall_steps) {
            screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0, 0);
            screen_tint_fade_to(0, title_screen_black_steps, 0xff);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
        }
        break;
    }
    title->steps++;
}

#define TITLE_DIFFICULTY_ZERO_IMAGE 0xbe

#define TITLE_MIDDLE_ORDER 0x1b8

void title_screen_title_queue(TitleScreen *title)
{
    int image;
    if (system_save.save_order.count &&
        !save_summaries[system_save.save_chosen].difficulty) {
        image = TITLE_DIFFICULTY_ZERO_IMAGE;
    } else {
        image = TITLE_MIDDLE_IMAGE;
    }
    Sprite sprite;
    sprite_init(&sprite, image, present_parameters.BackBufferWidth / 2,
                present_parameters.BackBufferHeight / 2, TITLE_MIDDLE_ORDER);
    sprite.scale_x = (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN
                          ? WIDE_BUFFER_WIDTH_SCALE
                          : 1.0F) *
                     SCRIPTED_SPRITE_WIDTH_SCALE;
    sprite.alpha =
        title_screen_middle_level(title) * title_screen_middle_fade_in(title);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
}

#define TITLE_FOOTER_ORDER 0x1bd

void title_screen_footer_queue(void)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    Sprite sprite;
    sprite_init(&sprite, TITLE_FOOTER_IMAGE, TITLE_FOOTER_X, TITLE_FOOTER_Y,
                TITLE_FOOTER_ORDER);
    sprite_queue(&sprite);
}

#define TITLE_PROMPT_ORDER 0x1ca

void __stdcall title_screen_prompt_queue(TitleScreen *title)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::middle);
#endif
    short x = present_parameters.BackBufferWidth / 2;
    float pulse =
        pulse_between(title->steps, title_screen_prompt_pulse_steps,
                      TITLE_PROMPT_PULSE_LOW, TITLE_PROMPT_PULSE_HIGH);
    Sprite sprite;
    sprite_init(&sprite, TITLE_PROMPT_IMAGE, x, title_screen_prompt_y,
                TITLE_PROMPT_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    // @hack redundant: both images repeat sprite_init's scales
    sprite.scale_x = sprite.scale_y = 1.0F;
    sprite.alpha = title_screen_level(title) * pulse;
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_PROMPT_OVERLAY_IMAGE, x, title_screen_prompt_y,
                TITLE_PROMPT_ORDER + 1);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = sprite.scale_y = 1.0F;
    // @hack spelling: call title_screen_level again instead of reusing its
    // first result
    sprite.alpha = title_screen_level(title) * pulse;
    sprite_queue(&sprite);
}

#define TITLE_MARKS_ORDER 0x1bb

void __stdcall title_screen_marks_queue(TitleScreen *title)
{
    short x = present_parameters.BackBufferWidth / 2;
    Sprite sprite;
    sprite_init(&sprite, TITLE_UPPER_MARK_IMAGE, x, title_screen_upper_mark_y,
                TITLE_MARKS_ORDER);
    sprite.scale_x = (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN
                          ? WIDE_BUFFER_WIDTH_SCALE
                          : 1.0F) *
                     title_screen_marks_scale;
    sprite.scale_y = title_screen_marks_scale;
    sprite.alpha = title_screen_level(title);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    sprite_init(&sprite, TITLE_LOWER_MARK_IMAGE, x, title_screen_lower_mark_y,
                TITLE_MARKS_ORDER);
    sprite.scale_x = (present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN
                          ? WIDE_BUFFER_WIDTH_SCALE
                          : 1.0F) *
                     title_screen_marks_scale;
    sprite.scale_y = title_screen_marks_scale;
    sprite.alpha = title_screen_level(title);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
}

void __stdcall title_screen_scripts_step_draw(TitleScreen *title, float level)
{
    for (int i = 0; i < SCRIPTED_SPRITES; i++) {
        ScriptedSprite *sprite = &scripted_sprites[i];
        if (sprite->running) {
            scripted_sprite_step(sprite);
        }
    }
    scripted_sprites_draw(level);
    title->script_steps++;
    if (title->fade < title->fade_steps) {
        title->fade++;
    }
}

float title_screen_middle_fade_in(TitleScreen *title)
{
    switch (title->mode) {
    case TITLE_SHOWN:
    case TITLE_LEAVING:
        return 1.0F;
    case TITLE_ENTERING: {
        float t = (float)title->steps / (float)title_screen_enter_steps;
        return t > 1.0F ? 1.0F : t;
    }
    }
    return 0.0F;
}

// the level of the marks and the prompt
float title_screen_level(TitleScreen *title)
{
    switch (title->mode) {
    case TITLE_SHOWN:
        return 1.0F;
    case TITLE_ENTERING: {
        if (title->steps <= title_screen_enter_steps) {
            return 0.0F;
        }
        float t = (float)(title->steps - title_screen_enter_steps) /
                  (float)title_screen_rise_steps;
        return t > 1.0F ? 1.0F : t;
    }
    case TITLE_LEAVING: {
        if (title->steps <= title_screen_leave_steps) {
            return 1.0F;
        }
        float t = (float)(title->steps - title_screen_leave_steps) /
                  (float)title_screen_fall_steps;
        return 1.0F - (t > 1.0F ? 1.0F : t);
    }
    }
    return 0.0F;
}

float title_screen_middle_level(TitleScreen *title)
{
    // @hack spelling: both paths return the same value separately
    switch (title->mode) {
    case TITLE_SHOWN:
        return title_screen_middle_start;
    case TITLE_ENTERING:
        return title_screen_middle_start;
    case TITLE_LEAVING: {
        if (title->steps <= title_screen_leave_steps) {
            return title_screen_middle_start;
        }
        float t = (float)(title->steps - title_screen_leave_steps) /
                  (float)title_screen_fall_steps;
        return (1.0F - title_screen_middle_start) * (t > 1.0F ? 1.0F : t) +
               title_screen_middle_start;
    }
    }
    return 0.0F;
}
