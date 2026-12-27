// starts, steps and drawing for the three item-get screen runs: script, shop
// and reward. the corner icons are here too

#include <d3d8types.h>
#include <stdlib.h>
#include <xbox.h>
#include "camera/rig.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/play.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "hud/item_get.h"
#include "input/pad.h"
#include "map/frame.h"
#include "map/map.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/vector.h"
#include "menu/shop.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "render/xpr.h"
#include "save/system_save.h"
#include "screen/dissolve.h"
#include "screen/screen.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/main.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/label.h"
#include "ui/message_window.h"
#include "ui/sprite.h"
#include "ui/text_box.h"
#include "hud/item_get/values.inc"

// a run's rise or fall, in 60ths of a second. a 60th is a step, since
// steps_per_second is always 60
#define RUN_FADE_STEPS 16

#define ITEM_GET_GROUND_IMAGE 0x130
#define ITEM_GET_WIDE_IMAGE 0x131
#define ITEM_GET_BAND_IMAGE 0x132
#define ITEM_GET_BORDER_TOP_IMAGE 0x134
#define ITEM_GET_BORDER_MIDDLE_IMAGE 0x133
#define ITEM_GET_BORDER_FOOT_IMAGE 0x135
// the colour of the backdrop's ground, wide pieces, band and border
#define BACKDROP_TINT 0xffc4ebff

#define SHOP_RUN_FILE 0x653
#define SHOP_RUN_BANK 15
// the end prompt's images, whose bank the reward's run frees
#define PROMPT_FILE 0x648
#define PROMPT_BANK 4

#define REWARD_VOICE_JAPANESE 0x106
#define REWARD_VOICE_OTHER 0x121

#define CORNER_ICONS 5
// an icon's scale as it starts to fade in, from which it shrinks to 1
#define CORNER_ICON_SCALE_START 1.75F
#define CORNER_ICON_SLIDE 300

// corner_icon_states' values
enum CornerIconState {
    CORNER_ICON_OFF,
    CORNER_ICON_FADING_IN = 2,
    CORNER_ICON_HELD,
    CORNER_ICON_FADING_OUT,
    // waits for the previous icon to start fading out
    CORNER_ICON_WAITING = 16
};

short item_get_band_y = BAND_Y_INITIAL;

// number of visible icons. nothing increments it
unsigned char corner_icons_count;

// the steps since each icon's fade began
unsigned short corner_icon_steps[CORNER_ICONS];

unsigned short corner_icon_states[CORNER_ICONS];

float corner_icon_alphas[CORNER_ICONS]; // 0 to 1

int unread_8db170[CORNER_ICONS];

// from CORNER_ICON_SLIDE to 0 as each icon fades in. no draw reads them
short corner_icon_slides[CORNER_ICONS];

unsigned char unread_8db196;

// the steps left in each icon's state
unsigned short corner_icon_timers[CORNER_ICONS];

int corner_icon_images[CORNER_ICONS]; // -1 for none

float corner_icon_scales[CORNER_ICONS];

unsigned int item_get_backdrop_draws = 0;

short item_get_strip_x = 0;

short item_get_band_x = 0;

short item_get_wide_x = 0;

short item_get_border_y = 0;

void item_get_backdrop_draw(int offset, float alpha, float ground, float strips,
                            float wide, float border, float band);
void item_get_border_draw(int offset, float alpha);
void item_get_rules_draw(int offset, float alpha);
void item_get_picture_draw(short x, float alpha, float angle);
void item_get_name_draw(short y, float alpha);
void item_get_fade_start(unsigned short state);
int item_get_may_open(void);
float item_get_level_left(void);
int item_get_dismissed(void);

#define DISSOLVE_STEPS 10
#define DISSOLVE_ORDER 0x1ae

void item_get_start_script(unsigned short id)
{
    // @bug logic: even a rejected start overwrites the item ID, name and image.
    // an active pickup would show the new name and, if its bank is loaded,
    // the new image. a script would check the new ID in item_get_shows_play.
    // no known caller starts a second pickup while one is active
    item_get_id = id;
    int image = image_catalog_image(id, CATALOG_ITEM_IMAGE, 0);
    item_get_image = image;
    const char *name = text_for(TEXT_ID(ITEM_NAMES_GROUP, id), text_language);
    item_get_name = name;
    bool refused = item_get_state != ITEM_GET_OFF || image < 0 || !name;
    if (refused) {
        return;
    }
    item_get_state = ITEM_GET_SCRIPT_WAITING;
    item_get_timer = 0;
    item_get_steps = 0;
    item_get_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = ITEM_NAMES_KEY;
        item_get_font = FONT_FULL_WIDTH;
        key_slots_take(1, &key, map_frame_current);
    }
    screen_dissolve_start(DISSOLVE_STEPS, 1.0F);
    screen_dissolve.held = 1;
    screen_dissolve.order = DISSOLVE_ORDER;
    hud_shown = 0;
    corner_icons_reset();
    item_slots_take(&id, CATALOG_ITEM_IMAGE, 0, 1);
    menus_out++;
    play_hold = PLAY_TASKS_HELD;
    play_texts_close();
    message_windows_reset();
    screen_tint_stop(0);
}

void item_get_start_shop(unsigned short id)
{
    // @bug logic: the id, its image and its name are stored before the test
    // that refuses a start, as in item_get_start_script
    item_get_id = id;
    int image = image_catalog_image(id, CATALOG_ITEM_IMAGE, 0);
    item_get_image = image;
    const char *name = text_for(TEXT_ID(ITEM_NAMES_GROUP, id), text_language);
    item_get_name = name;
    bool refused = item_get_state != ITEM_GET_OFF || image < 0 || !name;
    if (refused) {
        return;
    }
    item_get_state = ITEM_GET_SHOP_WAITING;
    item_get_timer = 0;
    item_get_steps = 0;
    item_get_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        item_get_font = FONT_FULL_WIDTH;
        unsigned short key = ITEM_NAMES_KEY;
        if (!key_slot_is_loaded(key)) {
            key_slots_take(1, &key, 0);
        }
    }
    image_bank_release(&image_banks[SHOP_SCREEN_BANK]);
    load_queue_unload_file(SHOP_SCREEN_FILE);
    load_queue_file(SHOP_RUN_FILE,
                    (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    item_slots_take(&id, CATALOG_ITEM_IMAGE, 0, 1);
    bank_sound_start(SCREEN_OPEN_SOUND, SOUND_NO_UNIT);
    screen_tint_stop(0);
}

void item_get_reset(void)
{
    item_get_font = FONT_OTHER;
    item_get_name = 0;
    item_get_image = -1;
    item_get_id = 0;
    item_get_timer = 0;
    item_get_steps = 0;
    item_get_state = ITEM_GET_OFF;
    item_get_level = 0.0F;
}

#define RESUME_DISSOLVE_STEPS 15
#define BLACK_FADE_STEPS 10

void item_get_step(void)
{
    switch (item_get_state) {
    case ITEM_GET_SCRIPT_WAITING:
        item_get_steps++;
        if (item_get_may_open() && !load_queue_busy()) {
            item_get_fade_start(ITEM_GET_SCRIPT_RISING);
        }
        break;
    case ITEM_GET_SHOP_WAITING:
        item_get_steps++;
        if (!load_queue_busy()) {
            image_bank_load_index(
                SHOP_RUN_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            item_get_fade_start(ITEM_GET_SHOP_RISING);
        }
        break;
    case ITEM_GET_REWARD_WAITING:
        item_get_steps++;
        if (item_get_may_open() && !load_queue_busy()) {
            image_bank_load_index(
                PLAY_IMAGES_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            item_get_fade_start(ITEM_GET_REWARD_RISING);
        }
        break;
    case ITEM_GET_SCRIPT_RISING:
    case ITEM_GET_SHOP_RISING:
    case ITEM_GET_REWARD_RISING: {
        float scale = 1.0F / (float)SIXTIETHS_IN_STEPS(RUN_FADE_STEPS);
        item_get_level = scale * (float)item_get_steps;
        item_get_steps++;
        break;
    }
    case ITEM_GET_SCRIPT_HELD:
    case ITEM_GET_SHOP_HELD:
    case ITEM_GET_REWARD_HELD:
        item_get_level = 1.0F;
        item_get_steps++;
        break;
    case ITEM_GET_SCRIPT_FALLING:
        item_get_level = item_get_level_left();
        item_get_steps++;
        if (item_get_timer == 1) {
            play_hold = PLAY_TASKS_RUNNING;
            if (menus_out > 0) {
                menus_out--;
            }
            screen_dissolve_start(RESUME_DISSOLVE_STEPS, 0.0F);
        }
        break;
    case ITEM_GET_SHOP_FALLING:
    case ITEM_GET_REWARD_FALLING:
        item_get_level = item_get_level_left();
        item_get_steps++;
        break;
    case ITEM_GET_SHOP_RELOADING:
        if (!load_queue_busy()) {
            image_bank_load_index(
                SHOP_SCREEN_BANK,
                (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
            item_get_reset();
            screen_tint_start(0, SCREEN_TINT_BLACK, BLACK_FADE_STEPS, 0xff, 0,
                              0);
            screen_tint_fade_to(0, BLACK_FADE_STEPS, 0);
            screen_tints_blend_mode = BLEND_MODE_ALPHA;
        }
        item_get_steps++;
        break;
    }
    if (item_get_timer != 0) {
        item_get_timer--;
        return;
    }
    switch (item_get_state) {
    case ITEM_GET_SCRIPT_WAITING:
        return;
    case ITEM_GET_SCRIPT_RISING:
        item_get_state = ITEM_GET_SCRIPT_HELD;
        item_get_timer = 0;
        item_get_steps = 0;
        break;
    case ITEM_GET_SHOP_RISING:
        item_get_state = ITEM_GET_SHOP_HELD;
        item_get_timer = 0;
        item_get_steps = 0;
        break;
    case ITEM_GET_REWARD_RISING:
        item_get_state = ITEM_GET_REWARD_HELD;
        item_get_timer = 0;
        item_get_steps = 0;
        break;
    case ITEM_GET_SCRIPT_HELD:
        if (item_get_dismissed()) {
            item_get_fade_start(ITEM_GET_SCRIPT_FALLING);
            if (!item_get_shows_play(item_get_id)) {
                screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0,
                                  0);
                screen_tint_fade_to(0, RUN_FADE_STEPS, 0xff);
                screen_tints_blend_mode = BLEND_MODE_ALPHA;
            } else {
                camera_rigs_step_paused();
            }
        }
        break;
    case ITEM_GET_SHOP_HELD:
        if (item_get_dismissed()) {
            item_get_fade_start(ITEM_GET_SHOP_FALLING);
        }
        break;
    case ITEM_GET_REWARD_HELD:
        if (item_get_dismissed()) {
            item_get_fade_start(ITEM_GET_REWARD_FALLING);
        }
        break;
    case ITEM_GET_SCRIPT_FALLING:
        if (item_get_shows_play(item_get_id)) {
            hud_shown = 1;
            hud_level_rise(SIXTIETHS_IN_STEPS(HUD_RISE_STEPS));
            current_map_key_take();
        }
        item_get_reset();
        break;
    case ITEM_GET_SHOP_FALLING:
        item_get_state = ITEM_GET_SHOP_RELOADING;
        item_get_timer = SIXTIETHS_IN_STEPS(RUN_FADE_STEPS);
        item_get_steps = 0;
        image_bank_release(&image_banks[SHOP_RUN_BANK]);
        load_queue_unload_file(SHOP_RUN_FILE);
        load_queue_file(SHOP_SCREEN_FILE,
                        (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                        (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
        break;
    case ITEM_GET_REWARD_FALLING:
        item_get_reset();
        image_bank_release(&image_banks[PLAY_IMAGES_BANK]);
        load_queue_unload_file(PLAY_IMAGES_FILE);
        break;
    }
}

// the shop run's backdrop images are this many numbers past the other runs'
#define SHOP_IMAGE_OFFSET 0x2bc

void item_get_draw(void)
{
    float alpha = item_get_level;
    int offset = 0;
    unsigned int draws = ++item_get_backdrop_draws;
    float strips = pulse_between(draws, steps_per_second * 3, 102, 204);
    float ground = pulse_between(draws, steps_per_second, 179, 255);
    float band = pulse_between(draws + 10, steps_per_second, 25, 77);
    float wide = pulse_between(draws + 20, steps_per_second, 25, 38);
    float border = pulse_between(draws + 30, steps_per_second, 25, 77);
    item_get_strip_x = -(draws % (2 * present_parameters.BackBufferHeight - 8));
    // @hack link: sharing the scroll update with title_card_draw changes the
    // code in both draws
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
    // @hack redundant: only ITEM_GET_SCRIPT_RISING and ITEM_GET_SCRIPT_HELD
    // need to update alpha
    switch (item_get_state) {
    case ITEM_GET_SCRIPT_WAITING:
    case ITEM_GET_SHOP_WAITING:
        color.w = 255.0F;
        break;
    case ITEM_GET_SCRIPT_RISING:
    case ITEM_GET_SHOP_RISING:
        color.w = (1.0F - item_get_level) * 255.0F;
        break;
    case ITEM_GET_SCRIPT_HELD:
    case ITEM_GET_SCRIPT_FALLING:
    case ITEM_GET_SCRIPT_UNUSED:
    case ITEM_GET_SHOP_HELD:
    case ITEM_GET_SHOP_FALLING:
    case ITEM_GET_SHOP_RELOADING:
        color.w = 0.0F;
        break;
    }
    if (item_get_state == ITEM_GET_SHOP_WAITING ||
        item_get_state == ITEM_GET_SHOP_RELOADING ||
        item_get_state == ITEM_GET_SHOP_RISING ||
        item_get_state == ITEM_GET_SHOP_HELD ||
        item_get_state == ITEM_GET_SHOP_FALLING ||
        item_get_state == ITEM_GET_REWARD_WAITING ||
        item_get_state == ITEM_GET_REWARD_UNUSED ||
        item_get_state == ITEM_GET_REWARD_RISING ||
        item_get_state == ITEM_GET_REWARD_HELD ||
        item_get_state == ITEM_GET_REWARD_FALLING) {
        Panel panel;
        panel.color_top_right = panel.color_bottom_left =
            panel.color_bottom_right = OPAQUE_BLACK;
        panel.x = 0;
        panel.y = 0;
        panel.width = present_parameters.BackBufferWidth;
        panel.height = present_parameters.BackBufferHeight;
        panel.anchor = ANCHOR(ANCHOR_START, ANCHOR_START);
        panel.blend = QUAD_BLEND_ALPHA;
        panel.blended = 0;
        panel.outline = 0;
        panel.color = OPAQUE_BLACK;
        panel.order = 0x1b9;
        panel_queue(&panel);
    } else if (item_get_state != ITEM_GET_SCRIPT_UNUSED &&
               item_get_state != ITEM_GET_SCRIPT_FALLING) {
        screen_fill_queue(LAST_FRAME_ORDER, &rect.x, &color.x);
    }
    if (item_get_state != ITEM_GET_SCRIPT_RISING &&
        item_get_state != ITEM_GET_SCRIPT_HELD &&
        item_get_state != ITEM_GET_SCRIPT_FALLING &&
        item_get_state != ITEM_GET_REWARD_RISING &&
        item_get_state != ITEM_GET_REWARD_HELD &&
        item_get_state != ITEM_GET_REWARD_FALLING &&
        item_get_state != ITEM_GET_SHOP_RISING &&
        item_get_state != ITEM_GET_SHOP_HELD &&
        item_get_state != ITEM_GET_SHOP_FALLING) {
        return;
    }
    if (item_get_state >= ITEM_GET_SHOP_WAITING &&
        item_get_state <= ITEM_GET_SHOP_RELOADING) {
        offset = SHOP_IMAGE_OFFSET;
    }
    if (item_get_state == ITEM_GET_SCRIPT_FALLING) {
        alpha = 1.0F;
    }
    item_get_backdrop_draw(offset, alpha, ground, strips, wide, border, band);
    if (item_get_state == ITEM_GET_SCRIPT_HELD ||
        item_get_state == ITEM_GET_REWARD_HELD ||
        item_get_state == ITEM_GET_SHOP_HELD) {
        item_get_picture_draw(0, item_get_level, 0.0F);
    } else if (item_get_state == ITEM_GET_SCRIPT_RISING ||
               item_get_state == ITEM_GET_REWARD_RISING ||
               item_get_state == ITEM_GET_SHOP_RISING) {
        for (int i = 0; i < 2; i++) {
            short distance = i ? 356 : 620;
            short side = i ? 1 : -1;
            float closed = 1.0F - item_get_level;
            item_get_picture_draw(float_to_int(distance * closed) * side,
                                  item_get_level * 0.5F,
                                  side * closed * -TURN_RADIANS);
        }
    } else if (item_get_state == ITEM_GET_SCRIPT_FALLING ||
               item_get_state == ITEM_GET_REWARD_FALLING ||
               item_get_state == ITEM_GET_SHOP_FALLING) {
        float closed = 1.0F - item_get_level;
        item_get_picture_draw(float_to_int(closed * -500.0F), item_get_level,
                              closed * TURN_RADIANS);
    }
    if (item_get_state == ITEM_GET_SCRIPT_HELD ||
        item_get_state == ITEM_GET_REWARD_HELD ||
        item_get_state == ITEM_GET_SHOP_HELD) {
        item_get_name_draw(SCREEN_MIDDLE_Y, item_get_level);
    } else {
        for (int i = 0; i < 2; i++) {
            item_get_name_draw(
                (i ? 1 : -1) * float_to_int((1.0F - item_get_level) * 300.0F) +
                    SCREEN_MIDDLE_Y,
                item_get_level * 0.5F);
        }
    }
}

// queue the backdrop at alpha: the screen darkened, and its parts over it.
// offset is added to each image, to reach the shop's run's copies. ground,
// strips, wide, border and band each scale that part's alpha
void item_get_backdrop_draw(int offset, float alpha, float ground, float strips,
                            float wide, float border, float band)
{
    float stretch =
        present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN ? 1.0F : 1.25F;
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
    Vector black = {0.0F, 0.0F, 0.0F, alpha * 255.0F};
    panel.color = color_pack(&black.x);
    panel.order = 0x1b9;
    panel_queue(&panel);
    Sprite sprite;
    sprite_init(&sprite, offset + ITEM_GET_GROUND_IMAGE, SCREEN_MIDDLE_X,
                SCREEN_MIDDLE_Y, 0x1ba);
    sprite.alpha = alpha * ground;
    float scale = (float)present_parameters.BackBufferWidth * (1.0F / 512.0F);
    sprite.scale_x = scale * stretch;
    sprite.scale_y = scale;
    sprite.color = BACKDROP_TINT;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite_queue(&sprite);
    for (int i = 0; i < 4; i++) {
        sprite_init(&sprite, offset + ITEM_GET_STRIP_IMAGE,
                    (present_parameters.BackBufferHeight - 4) * i +
                        item_get_strip_x,
                    0, 0x1be);
        sprite.alpha = alpha * strips;
        sprite.color = color_pack(&black.x);
        sprite.scale_x = sprite.scale_y =
            (float)present_parameters.BackBufferHeight * (1.0F / 256.0F);
        sprite.flip_x = 1 - (i & 1) * 2;
        sprite_queue(&sprite);
    }
    for (int i = 0; i < 2; i++) {
        sprite_init(&sprite, offset + ITEM_GET_WIDE_IMAGE,
                    i * ITEM_GET_WIDE_SPACING + item_get_wide_x, 301, 0x1bb);
        sprite.alpha = alpha * wide;
        sprite.scale_x = sprite.scale_y = 2.0F;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.color = BACKDROP_TINT;
        sprite_queue(&sprite);
    }
    for (int i = 0; i < 2; i++) {
        sprite_init(&sprite, offset + ITEM_GET_BAND_IMAGE,
                    i * ITEM_GET_BAND_PIECE_SPACING + item_get_band_x,
                    item_get_band_y, 0x1bc);
        sprite.alpha = alpha * band;
        sprite.blend = QUAD_BLEND_ADD_ALPHA;
        sprite.color = BACKDROP_TINT;
        sprite_queue(&sprite);
    }
    item_get_border_draw(offset, alpha * border);
    item_get_rules_draw(offset, alpha * 0.2F);
}

void item_get_border_draw(int offset, float alpha)
{
    Vector tint = {196.0F, 235.0F, 255.0F, 255.0F};
    Sprite sprite;
    sprite_init(&sprite, offset + ITEM_GET_BORDER_TOP_IMAGE, 408,
                item_get_border_y, 0x1bd);
    sprite.alpha = alpha;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = color_pack(&tint.x);
    sprite_queue(&sprite);
    sprite_init(&sprite, offset + ITEM_GET_BORDER_MIDDLE_IMAGE, 537,
                item_get_border_y + 259, 0x1bd);
    sprite.alpha = alpha;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = color_pack(&tint.x);
    sprite_queue(&sprite);
    sprite_init(&sprite, offset + ITEM_GET_BORDER_FOOT_IMAGE, 408,
                item_get_border_y + 550, 0x1bd);
    sprite.alpha = alpha;
    sprite.scale_x = sprite.scale_y = 2.0F;
    sprite.blend = QUAD_BLEND_ADD_ALPHA;
    sprite.color = color_pack(&tint.x);
    sprite_queue(&sprite);
}

void item_get_rules_draw(int offset, float alpha)
{
    Sprite sprite;
    sprite_init(&sprite, offset + ITEM_GET_RULE_IMAGE, 0, 127, 0x1cd);
    sprite.scale_x = (float)present_parameters.BackBufferWidth * 0.5F;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
    sprite_init(&sprite, offset + ITEM_GET_RULE_IMAGE, 0, 351, 0x1cd);
    sprite.scale_x = (float)present_parameters.BackBufferWidth * 0.5F;
    sprite.alpha = alpha;
    sprite_queue(&sprite);
}

#define PICTURE_SCALE 1.3F

// queue the item's picture x pixels right of its place, turned by angle
void item_get_picture_draw(short x, float alpha, float angle)
{
    float stretch =
        present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN ? 0.8F : 1.0F;
    Sprite sprite;
    sprite_init(&sprite, item_get_image, x + 511, 239, 0x1ce);
    sprite.alpha = alpha;
    sprite.angle = angle;
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.scale_x = stretch * PICTURE_SCALE;
    sprite.scale_y = PICTURE_SCALE;
    sprite_queue(&sprite);
}

#define NAME_SCALE 1.4F
// the widest the name is drawn, in pixels
#define NAME_WIDTH_MOST 310.0F

// queue the item's name, centred on y
void item_get_name_draw(short y, float alpha)
{
    Label label;
    Vector box;
    label_init(&label, item_get_name, 218, y, 0x1ce, item_get_font);
    label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    label.scale_x = label.scale_y = NAME_SCALE;
    label_measure(&box, &label);
    if (box.z > NAME_WIDTH_MOST) {
        float narrow = NAME_WIDTH_MOST / box.z;
        label.scale_x *= narrow;
    }
    label.alpha = alpha;
    label_draw(&label);
}

void item_get_start_reward(unsigned short id)
{
    // @bug logic: the id, its image and its name are stored before the test
    // that refuses a start, as in item_get_start_script
    item_get_id = id;
    int image = image_catalog_image(id, CATALOG_ITEM_IMAGE, 0);
    item_get_image = image;
    const char *name = text_for(TEXT_ID(ITEM_NAMES_GROUP, id), text_language);
    item_get_name = name;
    bool refused = item_get_state != ITEM_GET_OFF || image < 0 || !name;
    if (refused) {
        return;
    }
    item_get_state = ITEM_GET_REWARD_WAITING;
    item_get_timer = 0;
    item_get_steps = 0;
    item_get_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = ITEM_NAMES_KEY;
        item_get_font = FONT_FULL_WIDTH;
        key_slots_take(1, &key, map_frame_current);
    }
    item_slots_take(&id, CATALOG_ITEM_IMAGE, 0, 1);
    image_bank_release(&image_banks[PROMPT_BANK]);
    load_queue_unload_file(PROMPT_FILE);
    load_queue_file(PLAY_IMAGES_FILE,
                    (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    int voice = REWARD_VOICE_JAPANESE;
    if (system_save.voice_language != LANGUAGE_JAPANESE) {
        voice = REWARD_VOICE_OTHER;
    }
    stream_sound_play(voice, 0);
    screen_tint_stop(0);
}

// the text drawn alone while the reward's voice plays
#define REWARD_TEXT_ID 0x5f

int item_get_run(void)
{
    if (stream_sound_is_playing(REWARD_VOICE_JAPANESE) ||
        stream_sound_is_playing(REWARD_VOICE_OTHER)) {
        Label label;
        label_init(&label, text_for(REWARD_TEXT_ID, text_language),
                   SCREEN_MIDDLE_X, 342, 0x1cc, menu_font);
        label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
        label_draw(&label);
        return 0;
    }
    // @bug logic: the sound starts at each call that finds the run waiting.
    // a wait that outlasts the voice starts it again at each step
    if (item_get_state == ITEM_GET_REWARD_WAITING) {
        bank_sound_start(SCREEN_OPEN_SOUND, SOUND_NO_UNIT);
    }
    item_get_step();
    if (item_get_state) {
        item_get_draw();
    } else if (hud_shown) {
        corner_icons_draw();
    }
    if (item_get_state) {
        return 0;
    }
    return 1;
}

void corner_icons_reset(void)
{
    corner_icons_count = 0;
    unread_8db196 = 0;
    for (int i = 0; i < CORNER_ICONS; i++) {
        corner_icon_slides[i] = -CORNER_ICON_SLIDE;
    }
    for (int i = 0; i < CORNER_ICONS; i++) {
        corner_icon_images[i] = -1;
        unread_8db170[i] = 0;
        corner_icon_timers[i] = 0;
        corner_icon_steps[i] = 0;
        corner_icon_states[i] = CORNER_ICON_OFF;
        corner_icon_alphas[i] = 0.0F;
        corner_icon_scales[i] = CORNER_ICON_SCALE_START;
    }
}

// an icon's fade in and its fade out, and its hold, in 60ths of a second
#define CORNER_ICON_FADE 10
#define CORNER_ICON_HOLD 180
// with multiple icons, fade out once this much hold time remains (60ths)
#define CORNER_ICON_HOLD_SHARED 120

void corner_icons_step(void)
{
    for (int i = 0; i < CORNER_ICONS; i++) {
        switch (corner_icon_states[i]) {
        case CORNER_ICON_OFF:
        case CORNER_ICON_WAITING:
            continue;
        case CORNER_ICON_FADING_IN: {
            float fade = (1.0F / (float)SIXTIETHS_IN_STEPS(CORNER_ICON_FADE)) *
                         (float)corner_icon_steps[i];
            corner_icon_alphas[i] = fade;
            corner_icon_scales[i] =
                CORNER_ICON_SCALE_START - fade * (CORNER_ICON_SCALE_START - 1);
            corner_icon_slides[i] =
                float_to_int((1.0F - fade) * CORNER_ICON_SLIDE);
            corner_icon_steps[i]++;
            break;
        }
        case CORNER_ICON_HELD:
            corner_icon_steps[i]++;
            corner_icon_alphas[i] = 1.0F;
            corner_icon_scales[i] = 1.0F;
            corner_icon_slides[i] = 0;
            if (corner_icons_count >= 2 &&
                corner_icon_timers[i] -
                        SIXTIETHS_IN_STEPS(CORNER_ICON_HOLD_SHARED) <=
                    0) {
                corner_icon_timers[i] = 0;
            }
            break;
        case CORNER_ICON_FADING_OUT: {
            corner_icon_alphas[i] =
                1.0F - (1.0F / (float)SIXTIETHS_IN_STEPS(CORNER_ICON_FADE)) *
                           (float)corner_icon_steps[i];
            corner_icon_scales[i] = 1.0F;
            corner_icon_slides[i] = 0;
            corner_icon_steps[i]++;
            unsigned short next = i >= CORNER_ICONS - 1 ? 0 : i + 1;
            if (corner_icon_states[next] == CORNER_ICON_WAITING) {
                corner_icon_states[next] = CORNER_ICON_FADING_IN;
            }
            break;
        }
        }
        if (corner_icon_timers[i] != 0) {
            corner_icon_timers[i]--;
            continue;
        }
        switch (corner_icon_states[i]) {
        case CORNER_ICON_FADING_IN:
            corner_icon_states[i] = CORNER_ICON_HELD;
            corner_icon_timers[i] = SIXTIETHS_IN_STEPS(CORNER_ICON_HOLD);
            break;
        case CORNER_ICON_HELD:
            corner_icon_states[i] = CORNER_ICON_FADING_OUT;
            corner_icon_timers[i] = SIXTIETHS_IN_STEPS(CORNER_ICON_FADE);
            corner_icon_steps[i] = 0;
            break;
        case CORNER_ICON_FADING_OUT:
            corner_icons_count--;
            corner_icon_images[i] = -1;
            unread_8db170[i] = 0;
            corner_icon_timers[i] = 0;
            corner_icon_steps[i] = 0;
            corner_icon_states[i] = CORNER_ICON_OFF;
            corner_icon_alphas[i] = 0.0F;
            corner_icon_scales[i] = 1.0F;
            corner_icon_slides[i] = 0;
            break;
        }
    }
}

void corner_icons_draw(void)
{
    if (!world_paused) {
        corner_icons_step();
    }
    float stretch =
        system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN ? 0.8F : 1.0F;
    for (int i = 0; i < CORNER_ICONS; i++) {
        switch (corner_icon_states[i]) {
        case CORNER_ICON_OFF:
        case CORNER_ICON_WAITING:
            continue;
        case CORNER_ICON_FADING_IN:
        case CORNER_ICON_HELD:
        case CORNER_ICON_FADING_OUT: {
            Sprite sprite;
            sprite_init(&sprite, corner_icon_images[i], 627, 144, 0x1d6);
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            float scale = corner_icon_scales[i] * 0.35F;
            sprite.scale_y = scale;
            sprite.scale_x = scale * stretch;
            sprite.alpha = corner_icon_alphas[i] * hud_level;
            sprite_queue(&sprite);
            break;
        }
        }
    }
}

void item_get_fade_start(unsigned short state)
{
    item_get_state = state;
    item_get_timer = SIXTIETHS_IN_STEPS(RUN_FADE_STEPS);
    item_get_steps = 0;
}

int item_get_may_open(void)
{
    return item_get_steps >= KEY_WAIT_MOST || language != LANGUAGE_JAPANESE ||
           key_slot_is_loaded(ITEM_NAMES_KEY);
}

float item_get_level_left(void)
{
    return 1.0F - (1.0F / (float)SIXTIETHS_IN_STEPS(RUN_FADE_STEPS)) *
                      (float)item_get_steps;
}

int item_get_dismissed(void)
{
    return pads[player_pads[0]].pressed & (PAD_A | PAD_B | PAD_X | PAD_Y) ||
           pads[player_pads[0]].pressed & (PAD_START | PAD_BACK);
}
