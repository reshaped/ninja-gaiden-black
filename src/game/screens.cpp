#include <xbox.h>
#include "game/boot.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/play.h"
#include "game/screens.h"
#include "hud/air_gauge.h"
#include "hud/combo.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "hud/item_display.h"
#include "hud/item_get.h"
#include "hud/score_panel.h"
#include "hud/stage_title.h"
#include "map/map.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/boot_screens.h"
#include "menu/choice.h"
#include "menu/install_screen.h"
#include "menu/map_view.h"
#include "menu/mission_end.h"
#include "menu/saves_screen.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "render/draw_queue.h"
#include "screen/buffer.h"
#include "screen/dissolve.h"
#include "screen/filter.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "system/main.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/chapter_screen.h"
#include "ui/draw_list.h"
#include "ui/message_box.h"
#include "ui/message_window.h"
#include "ui/notice.h"
#include "ui/results.h"
#include "ui/screen.h"
#include "ui/side_banner.h"
#include "ui/sprite.h"
#include "ui/sprite_animation.h"
#include "ui/text_box.h"
#include "game/screens/values.inc"

void screens_start(void);

// first of two side banner images
#define BACKDROP_BANNER_IMAGE 0x6c6

static inline void hud_step(void)
{
    combo_counters_step();
    score_panel_step();
    air_gauge_step();
    air_icon_step();
    item_display_step();
}

int unread_43b4a4 = SCREENS_UNREAD_INITIAL;

float unread_43b4a8[6] = {
#include "game/screens/unread_43b4a8.inc"
};

// unused
unsigned char player_stage_index_before;

// never enabled. draws safe_area_border when set
int safe_area_shown = 0;

void notice_fatal_show(void)
{
    notice_start(NOTICE_FATAL);
    for (;;) {
        frames_run(notice_frame, 0);
    }
}

void screens_task(void)
{
    screens_start();
    for (;;) {
        task_leave(1);
        // @hack redundant: both aspect ratios use the same width scale
        sprite_width_scale =
            (system_state.video_flags & XC_VIDEO_FLAGS_WIDESCREEN) ? 1.0F
                                                                   : 1.0F;
        item_slots_step();
        key_slots_step();
        if (system_state.unk_f4 < 2) {
            screen_captures_queue();
        }
        sprite_animations_step();
        text_boxes_step();
        draw_list_queue();
        if (movie_playing >= MOVIE_NONE) {
            if (screen_dissolve.steps_left > screen_dissolve.steps) {
                screen_dissolve.alpha = screen_dissolve.from;
            } else {
                // @bug arithmetic: resetting a dissolve leaves zero steps,
                // causing division by zero. the next dissolve replaces alpha
                // before it is drawn
                screen_dissolve.alpha =
                    (screen_dissolve.from - screen_dissolve.target) /
                        (float)screen_dissolve.steps *
                        (float)screen_dissolve.steps_left +
                    screen_dissolve.target;
            }
            if (screen_dissolve.steps_left) {
                if (screen_dissolve.capture != 1) {
                    screen_dissolve.steps_left--;
                    screen_dissolve.counted = 1;
                }
            } else if (!screen_dissolve.held) {
                screen_flags &= ~SCREEN_DISSOLVING;
            }
            screen_tints_step();
            screen_overlay_step();
        }
        if (message_strip_state != MESSAGE_OPEN &&
            message_strip_state != MESSAGE_CLOSED) {
            message_strip_steps_left--;
        }
        if (message_strip_steps_left <= 0) {
            message_strip_steps_left = 0;
            switch (message_strip_state) {
            case MESSAGE_OPENING:
                message_strip_state = MESSAGE_OPEN;
                break;
            case MESSAGE_CLOSING:
                // @bug logic: closing a strip that never paused play can
                // release another screen's hold
                message_strip_state = MESSAGE_CLOSED;
                play_hold = PLAY_TASKS_RUNNING;
                if (menus_out > 0) {
                    menus_out--;
                }
                text_box_advance_buttons = TEXT_BOX_ADVANCE_BUTTONS;
                break;
            }
        }
        message_window_step();
        message_box_step();
        message_box_draw();
        notice_draw();
        if (movie_playing >= MOVIE_NONE) {
            // only the last step of a frame queues a dissolve
            if (!steps_left().count) {
                if (screen_flags & SCREEN_DISSOLVING) {
                    screen_dissolve_queue();
                } else if (screen_flags & SCREEN_OVERLAID) {
                    screen_overlay_queue();
                }
                if (screen_flags & SCREEN_TINTED) {
                    screen_tints_queue();
                }
            }
        }
        if (game_mode_running != MODE_ATTRACT &&
            (game_mode_running != MODE_MENU_FADE ||
             mode_left != MODE_MAIN_MENU) &&
            !game_restarting) {
            notice_pad_watch();
        }
        if (world_paused != 1) {
            switch (game_mode_running) {
            case MODE_ATTRACT:
            case MODE_MAIN_MENU:
            case MODE_LOAD_GAME:
            case MODE_MENU_FADE:
                choice_screen_fade_state_step();
                break;
            }
            // @hack spelling: both conditions could share one HUD call
            if (map_state >= MAP_STATE_STARTED &&
                map_state <= MAP_STATE_RUNNING) {
                hud_step();
            }
            if (game_mode_running == MODE_MISSION_PLAY &&
                map_state == MAP_STATE_CLEARED) {
                hud_step();
            }
        }
        switch (game_mode_running) {
        case MODE_ATTRACT:
        case MODE_MENU_FADE:
            title_screen_step_draw(&menu_banner.title);
            break;
        case MODE_MAIN_MENU:
        case MODE_LOAD_GAME:
        case MODE_OPTIONS:
        case MODE_ONLINE:
        case MODE_VIEWER:
        case MODE_LAUNCH_MENU:
        case MODE_MISSION_SELECT:
        case MODE_PLAYER_SET_SELECT:
        case MODE_DIFFICULTY_SELECT:
        case MODE_CHAPTER_ROW_RETURN:
        case MODE_TITLE_LAUNCH:
        case MODE_FINISH:
        case MODE_20:
            backdrop_step(&backdrop);
            if (movie_playing >= MOVIE_NONE) {
                side_banner_queue(BACKDROP_BANNER_IMAGE,
                                  backdrop_side_banner_share *
                                      backdrop.now.alpha,
                                  backdrop.now.order, 0);
                backdrop_bands_draw(&backdrop);
                backdrop_layers_draw(&backdrop);
                backdrop_scrolls_step_draw(&backdrop);
                backdrop_middle_band_step_draw(&backdrop);
                backdrop_sprites_draw(&backdrop);
                menu_banner_step_draw();
            }
            break;
        case MODE_PLAY:
        case MODE_MISSION_PLAY:
            menu_banner_step_draw();
            break;
        }
        switch (map_state) {
        case MAP_STATE_STARTED:
        case MAP_STATE_RUNNING:
            hud_step_draw();
            message_strip_draw();
            item_get_step();
            if (item_get_state) {
                item_get_draw();
            } else if (hud_shown) {
                corner_icons_draw();
            }
            title_card_step();
            if (title_card_state) {
                title_card_draw();
            }
            results_step();
            switch (results_state) {
            case RESULTS_TALLY:
            case RESULTS_TALLY_WAITING:
            case RESULTS_TALLY_FADING:
                results_draw();
                break;
            case RESULTS_RANK:
            case RESULTS_RANK_AFTER_TALLY:
                results_draw();
                // fall through to draw the rank over the tally
            case RESULTS_RANK_WAITING:
            case RESULTS_RANK_FADING:
                results_rank_draw();
                break;
            }
            break;
        case MAP_STATE_CLEARED:
            message_strip_draw();
            break;
        }
        chapter_screen_step();
        if (chapter_screen_state >= CHAPTER_SCREEN_SHOWING &&
            (chapter_screen_state <= CHAPTER_SCREEN_FADING ||
             chapter_screen_state == CHAPTER_SCREEN_CHANGE_FADING)) {
            chapter_screen_draw();
        }
        install_screen_step();
        if (install_screen_state >= INSTALL_SCREEN_OPENING &&
            install_screen_state <= INSTALL_SCREEN_CLOSING) {
            install_screen_draw();
        }
        if (safe_area_shown) {
            // @hack spelling: advance panel alongside i for safe_area_border[i]
            Panel *panel = safe_area_border;
            for (int i = 0; i < 4; i++) {
                quad_queue_panel(&quad_queue, panel);
                panel++;
            }
        }
        screen_shade_step(&screen_shade);
        player_stage_index_before = player_stage_index;
    }
}

void screens_start(void)
{
    task_leave(1);
    screen_buffers_create();
    screen_effects_init();
    draw_init();
    screen_filter_shaders_create();
    screen_shade_create(&screen_shade);
    // @hack redundant: screens_reset repeats both calls
    message_windows_reset();
    message_box_clear();
    texts_load();
    font_map_load();
    screens_reset();
}

void screens_reset(void)
{
    screen_effects_clear_all();
    notice_clear();
    item_slots_init();
    key_slots_init();
    choice_screen_fade_state = CHOICE_FADE_REST;
    screen_steps = 0;
    choice_backdrop_scroll = 0;
    // @hack redundant: screen_steps_left is cleared below
    screen_steps_left = CHOICE_FADE_IN_STEPS;
    screen_level = 0.0F;
    hud_reset();
    sprite_animations_reset();
    text_boxes_reset();
    message_windows_reset();
    message_box_clear();
    map_view_start();
    saves_screen_reset();
    mission_title_steps = 0;
    results_state = RESULTS_IDLE;
    results_band_scroll_left = 0;
    results_band_scroll_right = 0;
    unread_8db024 = 0;
    chapter_screen_state = CHAPTER_SCREEN_IDLE;
    chapter_screen_wait = 0;
    chapter_screen_prompt_step = 0;
    chapter_banner_shown = 1;
    chapter_screen_unattended = 0;
    chapter_screen_scroll_near = 0;
    chapter_screen_scroll_far = 0;
    install_screen_set(INSTALL_SCREEN_OFF);
    pad_missing = 0;
    startup_fade_state = BOOT_FADE_REST;
    // @hack redundant: clear screen_steps and screen_level a second time
    screen_steps = 0;
    screen_steps_left = 0;
    screen_level = 0.0F;
    startup_screen_steps = 0;
    startup_text_scroll = 0;
    backdrop_start(&backdrop);
    menu_banner.progress.state.mode = 0;
    menu_banner.progress.state.elapsed = 0;
    menu_banner.progress.state.value = 0.0F;
    play_texts_close();
    // @hack redundant: reset message windows a second time
    message_windows_reset();
    draw_list_alpha_scale = 1.0F;
    draw_list_color_scale = 1.0F;
    // @hack type: compare the low byte instead of the full language ID
    text_language = (unsigned char)language == LANGUAGE_JAPANESE;
    menu_font = FONT_OTHER;
    if (language == LANGUAGE_JAPANESE) {
        menu_font = FONT_FULL_WIDTH;
    }
    unread_43b4a4 = 1;
    draw_list_bucket = DRAW_LAST;
    screen_shade_reset(&screen_shade);
}
