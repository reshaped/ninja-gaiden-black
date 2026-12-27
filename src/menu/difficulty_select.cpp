// difficulty menu with a description of the option under the cursor

#include <winbase.h>
#include "game/boot.h"
#include "game/difficulty.h"
#include "game/mode.h"
#include "game/world.h"
#include "input/pad.h"
#include "math/ease.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/difficulty_select.h"
#include "menu/entry_menu.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/menu_text.h"
#include "menu/player_set_select.h"
#include "menu/style.h"
#include "menu/tween.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/sprite.h"

// the phases of the select, DifficultySelect.phase
#define DIFFICULTY_SELECT_CLOSED 0
#define DIFFICULTY_SELECT_CHOOSING 1
#define DIFFICULTY_SELECT_FADE_STEPS 20 // of a change of phase

#define DIFFICULTY_TEXT_ORDER 0x1d6
#define DIFFICULTY_ALWAYS_ON 1 // the difficulty that is always unlocked
#define DIFFICULTY_DESCRIPTION_TEXT_ID 0x32 // difficulty 0's
#define DIFFICULTY_DESCRIPTION_X 90

static inline unsigned int difficulty_description_id(int difficulty)
{
    return TEXT_ID(0, DIFFICULTY_DESCRIPTION_TEXT_ID + difficulty);
}

void __stdcall difficulty_select_input(DifficultySelect *select,
                                       unsigned char port);

// have id fade in once the text shown has faded out
static inline void fading_text_change(FadingText *text, unsigned int id)
{
    if (text->next_id != id) {
        text->next_font =
            language == LANGUAGE_JAPANESE ? FONT_FULL_WIDTH : FONT_OTHER;
        text->next_id = id;
        text->count = text->total;
    }
}

static inline void fading_text_clear(FadingText *text)
{
    text->id = 0;
    text->next_id = 0;
    text->count = 0;
}

static inline void fading_text_step(FadingText *text)
{
    if (text->next_id != text->id) {
        if (text->count == 0) {
            text->font = text->next_font;
            text->id = text->next_id;
        } else {
            text->count--;
        }
    } else if (text->count < text->total) {
        text->count++;
    }
}

DifficultySelect difficulty_select;

#define DIFFICULTY_SELECT_MUSIC_FADE_FRAMES 20

// with one player set unlocked, play starts next: player_set_select_task
// shows nothing. so the backdrop and the music fade out here
void difficulty_select_pick(DifficultySelect *select)
{
    bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
    progress_state_fall(&menu_banner.progress.state);
    saved_game.difficulty = select->cursor.current;
    entry_labels_close(&select->menu.labels, ENTRY_FADE_SQUARE);
    next_mode = MODE_PLAYER_SET_SELECT;
    cursor_mark_start(&select->mark);
    int unlocks[PLAYER_SETS] = {0, 1, 2, 3, 4};
    int unlocked = 0;
    unsigned int i = 0;
    do {
        if (unlock_is_on(unlocks[i]) == 1) {
            unlocked++;
        }
        i++;
    } while (i < PLAYER_SETS);
    if (unlocked == 1) {
        progress_state_fall(&backdrop.progress.state);
        music_fade(0, FADE_FROM_CURRENT, DIFFICULTY_SELECT_MUSIC_FADE_FRAMES);
    }
    screen_phase_head_unless_at(&select->phase, DIFFICULTY_SELECT_CLOSED,
                                DIFFICULTY_SELECT_FADE_STEPS);
    tween_start_curve(&select->fade, 0.0F, DIFFICULTY_SELECT_FADE_STEPS,
                      EASE_LINE);
}

void difficulty_select_back(DifficultySelect *select)
{
    bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
    progress_state_fall(&menu_banner.progress.state);
    entry_labels_close(&select->menu.labels, ENTRY_FADE_BACK);
    next_mode = MODE_MAIN_MENU;
    screen_phase_head_unless_at(&select->phase, DIFFICULTY_SELECT_CLOSED,
                                DIFFICULTY_SELECT_FADE_STEPS);
    tween_start_curve(&select->fade, 0.0F, DIFFICULTY_SELECT_FADE_STEPS,
                      EASE_LINE);
}

#define DIFFICULTY_BAR_IMAGE 0x6dc
#define DIFFICULTY_BAR_SECOND_IMAGE 0x6dd

DifficultySelect::DifficultySelect()
    : menu(entries, DIFFICULTIES, 1, 186),
      text(4, ANCHOR(ANCHOR_START, ANCHOR_MIDDLE), 7, 356),
      bar(DIFFICULTY_BAR_IMAGE, DIFFICULTY_BAR_SECOND_IMAGE, 109), line(8, 442)
{
    screen_phase_reset(&phase);
    tween_reset(&fade);
    for (int i = 0; i < DIFFICULTIES; i++) {
        entries[i].unlock = UNLOCK_DIFFICULTIES + i;
    }
}

#define DIFFICULTY_SELECT_BANNER_IMAGE 0x6da
#define DIFFICULTY_SELECT_BANNER_INSET 245

void difficulty_select_open(DifficultySelect *select)
{
    BannerImages images = {DIFFICULTY_SELECT_BANNER_IMAGE, BANNER_BACK_IMAGE,
                           BANNER_BESIDE_IMAGE, BANNER_EDGE_IMAGE,
                           BANNER_INNER_EDGE_IMAGE};
    menu_banner_start(&images, DIFFICULTY_SELECT_BANNER_INSET);
    player_set_select.picked = 0;
    player_set_select.chosen = PLAYER_SET_NONE;
    select->text.font = FONT_OTHER;
    select->text.next_font = FONT_OTHER;
    fading_text_clear(&select->text);
    fading_text_change(&select->text,
                       difficulty_description_id(select->cursor.next));
    select->line.id = 0;
    select->line.next_id = 0;
    select->line.count = 0;
    fading_line_change(&select->line, PICK_PROMPT_TEXT_ID);
    entry_labels_open(&select->menu.labels, &select->menu.list);
    select->mark.steps = 0;
    select->mark.pulsing = 0;
    tween_reset(&select->mark.level);
    tween_start_curve(&select->mark.level, 1.0F, DIFFICULTY_SELECT_FADE_STEPS,
                      EASE_LINE);
    screen_phase_reset(&select->phase);
    screen_phase_head_unless_heading(&select->phase, DIFFICULTY_SELECT_CHOOSING,
                                     DIFFICULTY_SELECT_FADE_STEPS);
    tween_reset(&select->fade);
    tween_start_curve(&select->fade, 1.0F, DIFFICULTY_SELECT_FADE_STEPS,
                      EASE_LINE);
}

void difficulty_select_clear_new(DifficultySelect *select)
{
    for (int i = 0; i < DIFFICULTIES; i++) {
        if (select->entries[i].is_new) {
            unlock_clear_new(select->entries[i].unlock);
            select->entries[i].is_new = 0;
        }
    }
    system_save_write();
}

void difficulty_select_step_draw(DifficultySelect *select)
{
    EntryLabels *labels = &select->menu.labels;
    entry_labels_step(labels);
    entry_labels_draw(labels, &select->menu.list, select->cursor.next);
    if (labels->reveal == ENTRY_REVEAL_NONE ||
        labels->reveal_steps >= ENTRY_REVEAL_MARK_STEP) {
        cursor_mark_step_queue(&select->menu.list, labels, &select->mark,
                               &select->cursor, tween_now(&select->fade));
    }
    fading_text_change(&select->text,
                       difficulty_description_id(select->cursor.next));
    fading_text_step(&select->text);
    fading_text_draw(&select->text, tween_now(&select->fade),
                     DIFFICULTY_TEXT_ORDER, DIFFICULTY_DESCRIPTION_X);
    fading_line_step(&select->line);
    fading_line_draw(&select->line, tween_now(&select->fade),
                     DIFFICULTY_TEXT_ORDER);
}

void difficulty_select_refresh(DifficultySelect *select)
{
    for (int i = 0; i < DIFFICULTIES; i++) {
        int unlock = select->entries[i].unlock;
        select->entries[i].shown = select->entries[i].on =
            unlock_is_on(unlock) == 1;
        select->entries[i].is_new = unlock_is_new(unlock) == 1;
    }
    select->cursor.state = ENTRY_CURSOR_REST;
    select->cursor.current = DIFFICULTY_ALWAYS_ON;
    select->cursor.next = DIFFICULTY_ALWAYS_ON;
    select->cursor.left = 0;
    select->cursor.length = 0;
}

void difficulty_select_step(DifficultySelect *select)
{
    if (select->phase.current != select->phase.target) {
        screen_phase_advance(&select->phase);
    } else if (select->menu.labels.reveal == ENTRY_REVEAL_NONE ||
               select->menu.labels.reveal_steps >= ENTRY_REVEAL_MARK_STEP) {
        if (tween_now(&select->mark.level) == 1.0F) {
            difficulty_select_input(select, player_pads[0]);
        }
    }
    if (select->fade.time < select->fade.duration) {
        select->fade.time++;
    }
}

void __stdcall difficulty_select_input(DifficultySelect *select,
                                       unsigned char port)
{
    entry_cursor_update(&select->cursor, pads[player_pads[0]], &select->menu);
    if (select->cursor.state != ENTRY_CURSOR_REST) {
        return;
    }
    unsigned int pressed = pads[port].pressed;
    if (pressed & (PAD_START | PAD_A | PAD_X)) {
        difficulty_select_pick(select);
    } else if (pressed & (PAD_BACK | PAD_B)) {
        difficulty_select_back(select);
    }
}

void difficulty_select_task(void)
{
    int unlocks[DIFFICULTIES] = {5, 6, 7, 8, 9};
    int unlocked = 0;
    for (unsigned int i = 0; i < DIFFICULTIES; i++) {
        if (unlock_is_on(unlocks[i]) == 1) {
            unlocked++;
        }
    }
    if (unlocked == 1) {
        if (mode_left == MODE_MAIN_MENU) {
            saved_game.difficulty = DIFFICULTY_ALWAYS_ON;
            next_mode = MODE_PLAYER_SET_SELECT;
        } else {
            next_mode = MODE_MAIN_MENU;
        }
    } else {
        difficulty_select_open(&difficulty_select);
        while (difficulty_select.phase.current !=
                   difficulty_select.phase.target ||
               difficulty_select.phase.current != DIFFICULTY_SELECT_CLOSED) {
            difficulty_select_step(&difficulty_select);
            difficulty_select_step_draw(&difficulty_select);
            task_leave(1);
        }
        difficulty_select_clear_new(&difficulty_select);
    }
    menu_done = 1;
    task_end_current_inline();
}
