// the main menu. each entry leads to its own mode except MAIN_MENU_MOVIE_ENTRY,
// which plays a movie in place of the menu

#include <winbase.h>
#include "file/block.h"
#include "file/load.h"
#include "game/boot.h"
#include "game/difficulty.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/world.h"
#include "input/pad.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/difficulty_select.h"
#include "menu/entry_menu.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/mission_select.h"
#include "menu/player_set_select.h"
#include "menu/tween.h"
#include "movie/movie.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/message_box.h"
#include "ui/notice.h"

#define MAIN_MENU_ENTRIES 8

struct MainMenu {
    MenuEntry entries[MAIN_MENU_ENTRIES];
    EntryMenu menu;
    EntryCursor cursor;
    CursorMark mark;
    ScreenPhase phase; // a MAIN_MENU_ phase
    Tween fade; // cursor mark opacity while opening or closing

    MainMenu();
};

struct MainMenuChoice {
    int unlock; // the entry shows once this is on
    int mode; // the mode it leads to
};

// the entries that the code names
#define MAIN_MENU_NEW_GAME 0
#define MAIN_MENU_LOAD_GAME 1
#define MAIN_MENU_MOVIE_ENTRY 6

#define MAIN_MENU_CLOSED 0 // before the menu opens, too
#define MAIN_MENU_CHOOSING 1
#define MAIN_MENU_PLAYING 2 // the movie plays in the menu's place
// the steps of a change of phase, and of the mark's fades
#define MAIN_MENU_FADE_STEPS 20

#define MAIN_MENU_BANNER_INSET 145

void __stdcall main_menu_input(MainMenu *menu, unsigned char port);
void main_menu_clear_new(MainMenu *menu);
void main_menu_movie_play(unsigned char movie);

// retarget the tween from its current value, keeping the duration and curve
static inline void tween_aim(Tween *tween, float to)
{
    tween->from = tween_now_inline_ease(tween);
    tween->to = to;
    tween->time = 0;
}

static inline bool screen_phase_is_moving(const ScreenPhase *phase)
{
    return phase->current != phase->target;
}

extern const MainMenuChoice main_menu_choices[MAIN_MENU_ENTRIES] = {
#include "menu/main_menu/main_menu_choices.inc"
};

extern const BannerImages main_menu_banner_images = {
#include "menu/main_menu/main_menu_banner_images.inc"
};

MainMenu main_menu;

#define MAIN_MENU_LABEL_TEXT_ID 6 // the first entry's. the others follow
#define MAIN_MENU_LABELS_MIDDLE 240 // the y of the column's middle

MainMenu::MainMenu()
    : menu(entries, MAIN_MENU_ENTRIES, MAIN_MENU_LABEL_TEXT_ID,
           MAIN_MENU_LABELS_MIDDLE)
{
    screen_phase_reset(&phase);
    tween_reset(&fade);
    for (int i = 0; i < MAIN_MENU_ENTRIES; i++) {
        entries[i].unlock = main_menu_choices[i].unlock;
    }
}

void main_menu_refresh(MainMenu *menu)
{
    for (int i = 0; i < MAIN_MENU_ENTRIES; i++) {
        MenuEntry *entry = &menu->entries[i];
        entry->shown = entry->on = unlock_is_on(entry->unlock) == 1;
        entry->is_new = unlock_is_new(entry->unlock) == 1;
    }
    if (system_save.save_order.count == 0) {
        menu->menu.list.entries[MAIN_MENU_LOAD_GAME].on = 0;
        menu->cursor.current = MAIN_MENU_NEW_GAME;
        menu->cursor.next = MAIN_MENU_NEW_GAME;
    } else {
        menu->cursor.current = MAIN_MENU_LOAD_GAME;
        menu->cursor.next = MAIN_MENU_LOAD_GAME;
    }
    menu->cursor.state = ENTRY_CURSOR_REST;
    menu->cursor.left = 0;
    menu->cursor.length = 0;
}

#define MAIN_MENU_OPEN_MUSIC_FRAMES 5 // of FRONT_END_MUSIC's fade in

void main_menu_open(MainMenu *menu)
{
    menu_banner_start(&main_menu_banner_images, MAIN_MENU_BANNER_INSET);
    screen_tint_stop(0);
    // @hack spelling: both arms call main_menu_refresh. one call before the
    // test covers both
    if (mode_left == MODE_MENU_FADE) {
        main_menu_refresh(menu);
        progress_state_rise(&backdrop.progress.state);
        entry_labels_open_cubic(&menu->menu.labels, &menu->menu.list);
    } else {
        main_menu_refresh(menu);
        for (unsigned int i = 0; i < MAIN_MENU_ENTRIES; i++) {
            if (main_menu_choices[i].mode == mode_left) {
                menu->cursor.state = ENTRY_CURSOR_REST;
                menu->cursor.current = i;
                menu->cursor.next = i;
                menu->cursor.left = 0;
                menu->cursor.length = 0;
                break;
            }
        }
        entry_labels_open(&menu->menu.labels, &menu->menu.list);
    }
    menu->mark.steps = 0;
    menu->mark.pulsing = 0;
    tween_reset(&menu->mark.level);
    // @hack spelling: tween_aim aims the level, then separate stores set its
    // steps and curve. one tween_start_curve_inline_ease call covers this setup
    tween_aim(&menu->mark.level, 1.0F);
    menu->mark.level.duration = MAIN_MENU_FADE_STEPS;
    menu->mark.level.mode = EASE_LINE;
    player_set_select.picked = 0;
    player_set_select.chosen = PLAYER_SET_NONE;
    saved_game.play_mode = PLAY_MODE_NONE;
    if (language == LANGUAGE_JAPANESE) {
        unsigned short keys[1] = {FRONT_END_KEY};
        key_slots_take(1, keys, KEY_SLOT_UNNAMED);
    }
    screen_phase_reset(&menu->phase);
    screen_phase_head_unless_at(&menu->phase, MAIN_MENU_CHOOSING,
                                MAIN_MENU_FADE_STEPS);
    tween_reset(&menu->fade);
    tween_start_curve_inline_ease(&menu->fade, 1.0F, MAIN_MENU_FADE_STEPS,
                                  EASE_LINE);
    music_play_fading_in(FRONT_END_MUSIC, 100, MAIN_MENU_OPEN_MUSIC_FRAMES);
}

void main_menu_step_draw(MainMenu *menu)
{
    EntryLabels *labels = &menu->menu.labels;
    entry_labels_step(labels);
    entry_labels_draw(labels, &menu->menu.list, menu->cursor.next);
    if (labels->reveal == ENTRY_REVEAL_NONE ||
        labels->reveal_steps >= ENTRY_REVEAL_MARK_STEP) {
        cursor_mark_step_queue(&menu->menu.list, labels, &menu->mark,
                               &menu->cursor, tween_now(&menu->fade));
    }
}

#define MAIN_MENU_MOVIE 0x10 // what MAIN_MENU_MOVIE_ENTRY plays

void main_menu_step(MainMenu *menu)
{
    if (screen_phase_is_moving(&menu->phase)) {
        screen_phase_advance(&menu->phase);
        if (!screen_phase_is_moving(&menu->phase) &&
            menu->phase.current == MAIN_MENU_PLAYING) {
            main_menu_clear_new(menu);
            main_menu_movie_play(MAIN_MENU_MOVIE);
        }
    } else if (menu->menu.labels.reveal == ENTRY_REVEAL_NONE ||
               menu->menu.labels.reveal_steps >= ENTRY_REVEAL_MARK_STEP) {
        if (tween_now(&menu->mark.level) == 1.0F) {
            main_menu_input(menu, player_pads[0]);
        }
    }
    if (menu->fade.time < menu->fade.duration) {
        menu->fade.time++;
    }
}

#define MAIN_MENU_MUSIC_FRAMES 20 // of the music's fades as a pick is made

// open the selected mode or play the movie. a new game with only one difficulty
// and player set goes straight to play, so fade the backdrop and music too
void main_menu_pick(MainMenu *menu)
{
    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
    progress_state_fall(&menu_banner.progress.state);
    entry_labels_close(&menu->menu.labels, ENTRY_FADE_SQUARE);
    cursor_mark_start(&menu->mark);
    next_mode = main_menu_choices[menu->cursor.current].mode;
    int difficulty_unlocks[DIFFICULTIES] = {5, 6, 7, 8, 9};
    int set_unlocks[PLAYER_SETS] = {0, 1, 2, 3, 4};
    switch (next_mode) {
    case MODE_DIFFICULTY_SELECT: {
        int difficulties = 0;
        unsigned int i = 0;
        do {
            if (unlock_is_on(difficulty_unlocks[i]) == 1) {
                difficulties++;
            }
            i++;
        } while (i < DIFFICULTIES);
        if (difficulties == 1) {
            int sets = 0;
            unsigned int j = 0;
            do {
                if (unlock_is_on(set_unlocks[j]) == 1) {
                    sets++;
                }
                j++;
            } while (j < PLAYER_SETS);
            if (sets == 1) {
                progress_state_fall(&backdrop.progress.state);
                music_fade(0, FADE_FROM_CURRENT, MAIN_MENU_MUSIC_FRAMES);
            }
        }
        break;
    }
    case MODE_TITLE_LAUNCH:
        music_play_fading_in(TITLE_LAUNCH_MUSIC, 100, MAIN_MENU_MUSIC_FRAMES);
        break;
    }
    player_set_select.picked = 0;
    player_set_select.chosen = PLAYER_SET_NONE;
    mission_select_cursor_reset();
    difficulty_select_refresh(&difficulty_select);
    if (menu->cursor.current == MAIN_MENU_MOVIE_ENTRY) {
        // @hack redundant: the two music fades have the same effect. a starting
        // volume of 100 means FADE_FROM_CURRENT
        music_fade(0, 100, MAIN_MENU_MUSIC_FRAMES);
        screen_phase_head_unless_at(&menu->phase, MAIN_MENU_PLAYING,
                                    MAIN_MENU_FADE_STEPS);
        progress_state_fall(&backdrop.progress.state);
        music_fade(0, FADE_FROM_CURRENT, MAIN_MENU_MUSIC_FRAMES);
    } else {
        screen_phase_head_unless_at(&menu->phase, MAIN_MENU_CLOSED,
                                    MAIN_MENU_FADE_STEPS);
    }
    tween_start_curve(&menu->fade, 0.0F, MAIN_MENU_FADE_STEPS, EASE_LINE);
}

#define MAIN_MENU_BACK_MUSIC_FRAMES 10 // of TITLE_MUSIC's fade in

void __stdcall main_menu_back(MainMenu *menu)
{
    bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
    progress_state_fall(&menu_banner.progress.state);
    progress_state_fall(&backdrop.progress.state);
    entry_labels_close(&menu->menu.labels, ENTRY_FADE_BACK);
    music_play_fading_in(TITLE_MUSIC, 100, MAIN_MENU_BACK_MUSIC_FRAMES);
    next_mode = MODE_MENU_FADE;
    screen_phase_head_unless_at(&menu->phase, MAIN_MENU_CLOSED,
                                MAIN_MENU_FADE_STEPS);
    tween_start_curve(&menu->fade, 0.0F, MAIN_MENU_FADE_STEPS, EASE_LINE);
}

void __stdcall main_menu_input(MainMenu *menu, unsigned char port)
{
    if (menu->phase.current == MAIN_MENU_PLAYING) {
        if ((pads[player_pads[0]].pressed & (PAD_BACK | PAD_B)) ||
            movie_step()) {
            movie_stop();
            movie_playing = MOVIE_NONE;
            file_blocks_unkeep_owner(MOVIE_PLACES_OWNER);
            load_queue_unload_owner(MOVIE_PLACES_OWNER);
            music_play(FRONT_END_MUSIC);
            progress_state_rise(&backdrop.progress.state);
            menu_banner_start(&main_menu_banner_images, MAIN_MENU_BANNER_INSET);
            entry_labels_open_cubic(&menu->menu.labels, &menu->menu.list);
            menu->mark.steps = 0;
            menu->mark.pulsing = 0;
            screen_phase_head_unless_at(&menu->phase, MAIN_MENU_CHOOSING,
                                        MAIN_MENU_FADE_STEPS);
            tween_start_curve(&menu->fade, 1.0F, MAIN_MENU_FADE_STEPS,
                              EASE_LINE);
        }
        return;
    }
    entry_cursor_update(&menu->cursor, pads[player_pads[0]], &menu->menu);
    if (menu->cursor.state != ENTRY_CURSOR_REST) {
        return;
    }
    int pressed = pads[port].pressed;
    if (pressed & (PAD_START | PAD_A | PAD_X)) {
        main_menu_pick(menu);
    } else if (pressed & (PAD_BACK | PAD_B)) {
        main_menu_back(menu);
    }
}

void main_menu_clear_new(MainMenu *menu)
{
    for (int i = 0; i < MAIN_MENU_ENTRIES; i++) {
        if (menu->entries[i].is_new) {
            unlock_clear_new(menu->entries[i].unlock);
            menu->entries[i].is_new = 0;
        }
    }
    system_save_write();
}

// stop the music and start movie, for the caller to step with movie_step.
// movie_play waits for SUBTITLE_KEY's bank, so this takes the key first
void main_menu_movie_play(unsigned char movie)
{
    music_stop();
    subtitle_key_take();
    FileAddress first;
    FileAddress second;
    FileAddress third;
    movie_places_reserve(movie, &first, &second, &third);
    movie_playing = movie;
    movie_play(movie, first, second, third);
}

void main_menu_task(void)
{
    MainMenu *menu = &main_menu;
    main_menu_open(menu);
    while (screen_phase_is_moving(&menu->phase) ||
           menu->phase.current != MAIN_MENU_CLOSED) {
        main_menu_step(menu);
        main_menu_step_draw(menu);
        task_leave(1);
    }
    main_menu_clear_new(menu);
    if (next_mode == MODE_MENU_FADE &&
        (message_box_text == NOTICE_PAD_OUT ||
         pad_notice.text == NOTICE_PAD_OUT ||
         pad_notice.text == NOTICE_PAD_OUT_MENU)) {
        pad_missing = 0;
        notice_clear();
    }
    menu_done = 1;
    system_save_write();
    task_end_current_inline();
}
