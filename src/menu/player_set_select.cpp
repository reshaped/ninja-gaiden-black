// player set select: a wheel with five sets of player files, each
// needing an unlock

#include <d3d8types.h>
#include <winbase.h>
#ifdef NGB_ARM64
#include "kept_shape.h"
#endif
#include "game/chapter.h"
#include "game/mode.h"
#include "input/pad.h"
#include "math/angle.h"
#include "math/ease.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/player_set_select.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "menu/wheel_cursor.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/shade.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "system/compiler.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/player_set_select/values.inc"

// the phases of the select
#define PLAYER_SET_SELECT_CLOSED 0
#define PLAYER_SET_SELECT_CHOOSING 1
#define PLAYER_SET_SELECT_LEAVING 2 // a set is picked
// the steps of a change of phase, and of the screen's fade in or out
#define PLAYER_SET_FADE_STEPS 20

struct PlayerSetChoice {
    int image; // plus PLAYER_SET_LOCKED_IMAGE_OFFSET while unlock is off
    int unlock; // as unlock_is_on reads it
    int set; // what the pick keeps in PlayerSetSelect.chosen
};
#define PLAYER_SET_LOCKED_IMAGE_OFFSET 5

void __stdcall player_set_select_side_marks_queue(float alpha);
void __stdcall player_set_select_prompt_draw(WheelCursor *wheel, float alpha);
void player_set_select_pick(PlayerSetSelect *select);
void player_set_select_back(PlayerSetSelect *select);

extern const PlayerSetChoice player_set_choices[PLAYER_SETS] = {
#include "menu/player_set_select/player_set_choices.inc"
};

extern const int unread_3e9d48[5][2] = {
#include "menu/player_set_select/unread_3e9d48.inc"
};

float player_set_prompt_scale = PLAYER_SET_PROMPT_SCALE_INITIAL;
short player_set_prompt_y = PLAYER_SET_PROMPT_Y_INITIAL;
short player_set_prompt_x_from_right = PLAYER_SET_PROMPT_X_FROM_RIGHT_INITIAL;

short player_set_side_mark_inset = PLAYER_SET_SIDE_MARK_INSET_INITIAL;

// the middle of the wheel. x is from the middle of the screen
int player_set_wheel_x = PLAYER_SET_WHEEL_X_INITIAL;
short player_set_wheel_y = PLAYER_SET_WHEEL_Y_INITIAL;
float player_set_image_scale = PLAYER_SET_IMAGE_SCALE_INITIAL;

// an image's alpha, at a distance in images from the middle, is
// 1 - distance / 2 * (1 + player_set_wheel_fade), and at least 0
float player_set_wheel_fade = PLAYER_SET_WHEEL_FADE_INITIAL;

int player_set_wheel_spacing = PLAYER_SET_WHEEL_SPACING_INITIAL; // in pixels

PlayerSetSelect player_set_select;

#define PLAYER_SET_IMAGE_STRETCH 1.2F

#define PLAYER_SET_BANNER_IMAGE 0x74f
#define PLAYER_SET_BANNER_INSET 245

void player_set_select_open(PlayerSetSelect *select)
{
    select->wheel.clear();
    select->wheel.set_last(PLAYER_SETS - 1);
    for (unsigned int i = 0; i < PLAYER_SETS; i++) {
        if (player_set_choices[i].set == select->chosen) {
            select->wheel.set(i);
        }
    }
    BannerImages images = {PLAYER_SET_BANNER_IMAGE, BANNER_BACK_IMAGE,
                           BANNER_BESIDE_IMAGE, BANNER_EDGE_IMAGE,
                           BANNER_INNER_EDGE_IMAGE};
    menu_banner_start(&images, PLAYER_SET_BANNER_INSET);
    screen_phase_reset(&select->phase);
    screen_phase_head_unless_heading(&select->phase, PLAYER_SET_SELECT_CHOOSING,
                                     PLAYER_SET_FADE_STEPS);
    tween_reset(&select->ramp);
    tween_start_curve_inline_ease(&select->ramp, 1.0F, PLAYER_SET_FADE_STEPS,
                                  EASE_LINE);
}

// the wheel's images. the image PLAYER_SET_WHEEL_MIDDLE past the cursor's
// index stands in the middle at rest
#define PLAYER_SET_WHEEL_IMAGES 11
#define PLAYER_SET_WHEEL_MIDDLE 3

#define PLAYER_SET_IMAGE_ORDER 0x1cc
#define PLAYER_SET_MARK_ORDER 0x1cd
#define PLAYER_SET_PROMPT_ORDER 0x1ce
#define PLAYER_SET_SHADE_ORDER 0x1e0

void __stdcall player_set_select_draw(PlayerSetSelect *select)
{
    float alpha = tween_now(&select->ramp);
    // image i is choice (i + 2) % PLAYER_SETS, so the middle image is the
    // cursor's. at least three stand either side of it at any index
    const PlayerSetChoice *wheel_choices[PLAYER_SET_WHEEL_IMAGES] = {
        &player_set_choices[2], &player_set_choices[3], &player_set_choices[4],
        &player_set_choices[0], &player_set_choices[1], &player_set_choices[2],
        &player_set_choices[3], &player_set_choices[4], &player_set_choices[0],
        &player_set_choices[1], &player_set_choices[2],
    };
    for (unsigned int i = 0; i < PLAYER_SET_WHEEL_IMAGES; i++) {
        int distance = i - select->wheel.current() - PLAYER_SET_WHEEL_MIDDLE;
        int shift = (int)(select->wheel.offset() * player_set_wheel_spacing);
        int across = player_set_wheel_spacing * distance - shift;
        // the image's distance from the middle, in units of two images
        float from_middle =
            (float)across / (float)(player_set_wheel_spacing * 2);
        float away = from_middle >= 0.0F ? from_middle : -from_middle;
        float near = 1.0F - away;
        float fade = (near - 1.0F) * player_set_wheel_fade + near;
        if (fade < 0.0F) {
            fade = 0.0F;
        }
        fade *= alpha;
        if (fade > 0.0F) {
            const PlayerSetChoice *choice = wheel_choices[i];
            Sprite sprite;
            // @hack redundant: the image goes through sprite.image on its way
            // to sprite_init, though choice->image can be passed straight in
            sprite.image = choice->image;
            int width = present_parameters.BackBufferWidth;
            int x = player_set_wheel_x;
            _ReadWriteBarrier();
            int middle = width / 2 + x;
            sprite_init(&sprite, sprite.image, middle + across,
                        player_set_wheel_y, PLAYER_SET_IMAGE_ORDER);
            if (!unlock_is_on(choice->unlock)) {
                sprite.image += PLAYER_SET_LOCKED_IMAGE_OFFSET;
            }
            sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
            sprite.scale_y = player_set_image_scale;
            sprite.alpha = fade;
            sprite.scale_x =
                ((present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN)
                     ? WIDE_BUFFER_WIDTH_SCALE
                     : 1.0F) *
                player_set_image_scale * PLAYER_SET_IMAGE_STRETCH;
            sprite_queue(&sprite);
        }
    }
    player_set_select_side_marks_queue(alpha);
    player_set_select_prompt_draw(&select->wheel, alpha);
    screen_shade.order = PLAYER_SET_SHADE_ORDER;
    screen_shade.bucket = DRAW_LAST;
    screen_shade.tracks_only = 1;
}

#define PLAYER_SET_SIDE_MARK_IMAGE 0x75a

void __stdcall player_set_select_side_marks_queue(float alpha)
{
#ifdef NGB_ARM64
    ngb::KeptShape shape(ngb::KeptShape::left);
#endif
    static short player_set_marks_y = present_parameters.BackBufferHeight / 2;
    Sprite sprite;
    sprite_init(&sprite, PLAYER_SET_SIDE_MARK_IMAGE, player_set_side_mark_inset,
                player_set_marks_y, PLAYER_SET_MARK_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.angle = -QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
#ifdef NGB_ARM64
    shape.about(ngb::KeptShape::right);
#endif
    sprite_init(&sprite, PLAYER_SET_SIDE_MARK_IMAGE,
                present_parameters.BackBufferWidth - player_set_side_mark_inset,
                player_set_marks_y, PLAYER_SET_MARK_ORDER);
    sprite.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    sprite.alpha = alpha;
    sprite.angle = QUARTER_TURN_RADIANS;
    sprite_queue(&sprite);
}

#define PLAYER_SET_PROMPT_ALPHA 0.9F // as a share of the screen's

void __stdcall player_set_select_prompt_draw(WheelCursor *wheel, float alpha)
{
    const char *text;
    if (unlock_is_on(player_set_choices[wheel->current()].unlock) == 1) {
        text = text_for(PICK_PROMPT_TEXT_ID, text_language);
    } else {
        text = text_for(NO_PICK_PROMPT_TEXT_ID, text_language);
    }
    if (!text) {
        return;
    }
    Label label;
    label_init(&label, text,
               present_parameters.BackBufferWidth +
                   player_set_prompt_x_from_right,
               player_set_prompt_y, PLAYER_SET_PROMPT_ORDER, FONT_OTHER);
    label.scale_y = player_set_prompt_scale;
    label.scale_x = player_set_prompt_scale;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.alpha = alpha * PLAYER_SET_PROMPT_ALPHA;
    label_draw(&label);
}

void __stdcall player_set_select_input(PlayerSetSelect *select,
                                       unsigned char port)
{
    select->wheel.update(&pads[player_pads[0]]);
    if (select->wheel.motion_state != WHEEL_REST) {
        return;
    }
    if ((pads[port].pressed & (PAD_START | PAD_A | PAD_X)) &&
        unlock_is_on(player_set_choices[select->wheel.current()].unlock) == 1) {
        player_set_select_pick(select);
        return;
    }
    if (pads[port].pressed & (PAD_BACK | PAD_B)) {
        player_set_select_back(select);
    }
}

// the flash of the screen at a pick: a shade preset, and its steps
#define PLAYER_SET_PICK_SHADE_PRESET 2
#define PLAYER_SET_PICK_SHADE_RISE 2
#define PLAYER_SET_PICK_SHADE_HOLD 1
#define PLAYER_SET_PICK_SHADE_FALL 16

void player_set_select_pick(PlayerSetSelect *select)
{
    select->picked = 1;
    select->chosen = player_set_choices[select->wheel.current()].set;
    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
    screen_shade_track_add(
        PLAYER_SET_PICK_SHADE_PRESET, PLAYER_SET_PICK_SHADE_RISE,
        PLAYER_SET_PICK_SHADE_HOLD, PLAYER_SET_PICK_SHADE_FALL);
    screen_phase_head_unless_at(&select->phase, PLAYER_SET_SELECT_LEAVING,
                                PLAYER_SET_FADE_STEPS);
}

void player_set_select_back(PlayerSetSelect *select)
{
    select->picked = 0;
    select->chosen = PLAYER_SET_NONE;
    next_mode = mode_left;
    bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
    progress_state_fall(&menu_banner.progress.state);
    screen_phase_head_unless_at(&select->phase, PLAYER_SET_SELECT_CLOSED,
                                PLAYER_SET_FADE_STEPS);
    tween_start_curve(&select->ramp, 0.0F, PLAYER_SET_FADE_STEPS, EASE_LINE);
}

#define PLAYER_SET_MUSIC_FADE_FRAMES 20

void player_set_select_leave(PlayerSetSelect *select)
{
    unsigned char entered_from = mode_left;
    if (entered_from == MODE_DIFFICULTY_SELECT ||
        entered_from == MODE_MAIN_MENU) {
        // @hack spelling: set copies select->chosen before the stores.
        // saved_game.player_set_chosen can read select->chosen directly
        unsigned char set = select->chosen;
        next_mode = MODE_NEW_GAME;
        saved_game.chapter = CHAPTER_NONE;
        saved_game.player_set_chosen = set;
        saved_game.play_mode = PLAY_MODE_STORY;
        progress_state_fall(&backdrop.progress.state);
        music_fade(0, FADE_FROM_CURRENT, PLAYER_SET_MUSIC_FADE_FRAMES);
    } else {
        next_mode = entered_from;
    }
    progress_state_fall(&menu_banner.progress.state);
    screen_phase_head_unless_at(&select->phase, PLAYER_SET_SELECT_CLOSED,
                                PLAYER_SET_FADE_STEPS);
    tween_start_curve(&select->ramp, 0.0F, PLAYER_SET_FADE_STEPS, EASE_LINE);
}

void player_set_select_task(void)
{
    int unlocks[PLAYER_SETS] = {0, 1, 2, 3, 4};
    int unlocked = 0;
    for (unsigned int i = 0; i < PLAYER_SETS; i++) {
        if (unlock_is_on(unlocks[i]) == 1) {
            unlocked++;
        }
    }
    if (unlocked == 1 && mode_left == MODE_DIFFICULTY_SELECT) {
        next_mode = MODE_NEW_GAME;
        saved_game.chapter = CHAPTER_NONE;
        saved_game.player_set_chosen = PLAYER_SET_NONE;
        saved_game.play_mode = PLAY_MODE_STORY;
    } else {
        player_set_select_open(&player_set_select);
        while (player_set_select.phase.current !=
                   player_set_select.phase.target ||
               player_set_select.phase.current != PLAYER_SET_SELECT_CLOSED) {
            if (player_set_select.phase.current !=
                player_set_select.phase.target) {
                screen_phase_advance(&player_set_select.phase);
            } else {
                switch (player_set_select.phase.current) {
                case PLAYER_SET_SELECT_CHOOSING:
                    player_set_select_input(&player_set_select, player_pads[0]);
                    break;
                case PLAYER_SET_SELECT_LEAVING:
                    player_set_select_leave(&player_set_select);
                    break;
                }
            }
            if (player_set_select.ramp.time < player_set_select.ramp.duration) {
                player_set_select.ramp.time++;
            }
            player_set_select_draw(&player_set_select);
            task_leave(1);
        }
    }
    menu_done = 1;
    task_end_current_inline();
}
