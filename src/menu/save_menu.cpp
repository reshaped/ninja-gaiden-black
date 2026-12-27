// front end load and save screens. each is a wheel of summaries that follows
// system_save.save_order rather than slot order

#include <stdio.h>
#include <stdlib.h>
#include <winbase.h>
#include <xbox.h>
#ifdef NGB_ARM64
#include <string.h>
#include "kept_shape.h"
#endif
#include "file/load.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/world.h"
#include "input/pad.h"
#include "item/table.h"
#include "math/vector.h"
#include "menu/backdrop.h"
#include "menu/banner.h"
#include "menu/front_end.h"
#include "menu/level.h"
#include "menu/menu_text.h"
#include "menu/mission_select.h"
#include "menu/player_set_select.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/style.h"
#include "menu/task_work.h"
#include "menu/tween.h"
#include "menu/wheel_cursor.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "sound/channel.h"
#include "sound/play.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "menu/save_menu/text.inc"
#include "menu/save_menu/values.inc"

typedef void (*SummaryListFill)(SaveSummary **list);

class LoadGameScreen : public TaskWork
{
  public:
    LoadGameScreen();

    virtual bool confirm_pressed();
    virtual bool cancel_pressed();
    virtual void confirm();
    virtual void cancel();
    virtual void open();
    virtual void close();
    virtual void update();
    virtual void draw();

    bool question; // set while the screen asks whether to read the game
    WheelCursorKept cursor;
    unsigned char closing; // set once a cancel closes the screen
    int bar_step; // the bar's result. a press is taken only while it is 0
    int message; // the bar's, or 0
    int slot; // the cursor's
    // no screen uses these. save_menu_message_bar_step_draw draws the bar
    BottomBar bar;
    FadingLine prompt;
    TickerText ticker;
};

#define SAVE_QUESTION_NONE 0
#define SAVE_QUESTION_ASKING 1
#define SAVE_QUESTION_WRITING 2
// until its message starts to fade out. no press answers it
#define SAVE_QUESTION_WRITTEN 3
#define SAVE_QUESTION_FAILED 4 // until its message is answered
#define SAVE_QUESTION_CLOSING 5

// when save_wheel_has_new_row returns true, the last row starts a new save
class SaveGameScreen : public TaskWork
{
  public:
    SaveGameScreen();

    virtual bool confirm_pressed();
    virtual bool cancel_pressed();
    virtual void confirm();
    virtual void cancel();
    virtual void open();
    virtual void close();
    virtual void update();
    virtual void draw();

    int question; // a SAVE_QUESTION_
    WheelCursorKept cursor;
    int bar_step; // as LoadGameScreen's
    int message; // the bar's, or 0
    int written_message; // the bar's once the write succeeds
    int slot; // the cursor's
#ifdef NGB_ARM64
    SavePrompt choice;
#endif
    BottomBar bar;
    FadingLine prompt;
    TickerText ticker;
};

#define CURSOR_PRESS_STEPS 20
#define CURSOR_HOLD_STEPS 15
#define CONFIRM_BUTTONS (PAD_A | PAD_START | PAD_X)
#define BACK_BUTTONS (PAD_B | PAD_BACK)

bool save_wheel_has_new_row(void);
void save_written_commit(SaveGameScreen *screen);
void save_summaries_draw(WheelCursor *cursor, float alpha, unsigned int count,
                         unsigned int filled, SummaryListFill fill);
void save_pictures_take_around(int at, SummaryListFill list,
                               unsigned int count);
void save_summaries_list(SaveSummary **list);

// a row's alpha, at a distance in rows from the cursor, is
// 1 - distance / 2 * (1 + save_wheel_fade), and at least 0
float save_wheel_fade = SAVE_LIST_FADE_INITIAL;

int save_wheel_spacing = SAVE_LIST_SPACING_INITIAL; // in pixels

// the slot's number and its title, from the screen's right edge in pixels
short save_number_x = SAVE_NUMBER_X_INITIAL;

short save_title_x = SAVE_TITLE_X_INITIAL;

// of both labels. RGBA, 0 to 255
Vector save_title_color = {
#include "menu/save_menu/save_title_color.inc"
};

float save_title_scale = SAVE_TITLE_SCALE_INITIAL;

short save_title_y = SAVE_TITLE_Y_INITIAL; // the bottom of both labels

int save_open_wait_steps = 0; // the steps save_open_wait has waited

LoadGameScreen load_game_screen;

SaveGameScreen save_game_screen;

// an unused copy of the screens' cursor
WheelCursorKept unread_452934(PAD_WAY_DOWN, PAD_WAY_UP, 0, CURSOR_PRESS_STEPS,
                              CURSOR_HOLD_STEPS);

// save_picture_index gives this pair no picture
#define EMPTY_KIND 0x36
#define EMPTY_VARIANT 0x10
#define EMPTY_METER 1000 // fill both meters in an empty slot

void save_summary_reset(SaveSummary *summary)
{
    summary->play_time = 0;
    summary->money = 0;
    summary->score = 0;
    summary->health_max = EMPTY_METER;
    summary->health = EMPTY_METER;
    summary->points_max = EMPTY_METER;
    summary->points = EMPTY_METER;
    summary->slot_2_item = ITEM_NONE;
    summary->picture = SAVE_PICTURE_EMPTY;
    summary->kind = EMPTY_KIND;
    summary->variant = EMPTY_VARIANT;
    summary->story_chapter = 0;
    summary->whole_game_ranked = 0;
    summary->unk_20 = 0;
    summary->unk_21 = 1;
    summary->state = SAVE_SUMMARY_EMPTY;
    summary->difficulty = 1;
    summary->tournament = 0;
    summary->chapter = 0;
    summary->mode = PLAY_MODE_STORY;
    summary->row_position = 0;
    sprintf(summary->name, SUMMARY_FORMAT_TEXT, "");
    sprintf(summary->title, SUMMARY_FORMAT_TEXT, SUMMARY_TITLE_TEXT);
}

bool LoadGameScreen::confirm_pressed()
{
    int pressed = pads[player_pads[0]].pressed;
    return ((pressed & CONFIRM_BUTTONS) || (!question && (pressed & PAD_Y))) &&
           cursor.state() == WHEEL_REST && bar_step == 0;
}

bool LoadGameScreen::cancel_pressed()
{
    return (pads[player_pads[0]].pressed & BACK_BUTTONS) &&
           cursor.state() == WHEEL_REST && bar_step == 0;
}

bool SaveGameScreen::confirm_pressed()
{
    return (pads[player_pads[0]].pressed & CONFIRM_BUTTONS) &&
           cursor.state() == WHEEL_REST && bar_step == 0;
}

bool SaveGameScreen::cancel_pressed()
{
    return (pads[player_pads[0]].pressed & BACK_BUTTONS) &&
           cursor.state() == WHEEL_REST && bar_step == 0;
}

#define SLOT_TITLE_TEXT_ID 0x2f
#define SAVE_NUMBER_ORDER 0x1cc

// it numbers the slots from 1, and leaves label_color white
void __stdcall save_number_draw(int *slot, float alpha)
{
#ifdef NGB_ARM64
    const ngb::KeptShape shape(ngb::KeptShape::right);
#endif
    Label label;
    // @bug mismatched-call: text_for takes a text_language, and language is
    // passed. Japanese gets the TEXT_OTHER title, language 1 the Japanese one,
    // and languages 2 to 5 none
    const char *title = text_for(SLOT_TITLE_TEXT_ID, language);
    vector_copy(&label_color, &save_title_color);
    label_init(&label, title, present_parameters.BackBufferWidth + save_title_x,
               save_title_y, SAVE_NUMBER_ORDER, FONT_OTHER);
    label.alpha = alpha;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.scale_y = save_title_scale;
    label.scale_x = save_title_scale;
    label_draw(&label);
    char text[256];
    sprintf(text, NUMBER_FORMAT_TEXT, *slot + 1);
    label_init(&label, text, present_parameters.BackBufferWidth + save_number_x,
               save_title_y, SAVE_NUMBER_ORDER, FONT_OTHER);
    label.alpha = alpha;
    label.anchor = ANCHOR(ANCHOR_END, ANCHOR_END);
    label.scale_y = save_title_scale;
    label.scale_x = save_title_scale;
    label_draw(&label);
    label_color_reset();
}

LoadGameScreen::LoadGameScreen()
    : cursor(PAD_WAY_DOWN, PAD_WAY_UP, 0, CURSOR_PRESS_STEPS,
             CURSOR_HOLD_STEPS),
      slot(0), bar(SAVES_BAR_IMAGE, SAVES_BAR_SECOND_IMAGE, SAVES_BAR_HEIGHT),
      prompt(8, 415), ticker(8, 1.0F)
{
}

#define MUSIC_FADE_FRAMES 20

void LoadGameScreen::confirm()
{
    if ((pads[player_pads[0]].pressed & PAD_Y) && !question) {
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        progress_state_fall(&menu_banner.progress.state);
        progress_state_fall(&progress.state);
        next_mode = MODE_PLAYER_SET_SELECT;
        return;
    }
    int place = cursor.current();
    if (question) {
        question = false;
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
        int slot = system_save.save_order.slots[place];
        if (save_game_read(save_slots.entries[slot].directory, save_entry,
                           save_entry_size, 0, 0, 0) != SAVE_OK) {
            return;
        }
        next_mode = slot | NEXT_MODE_SAVE_SLOT;
        if (player_set_select.picked) {
            saved_game.player_set_chosen = player_set_select.chosen;
            if (player_set_select.chosen == PLAYER_SET_NONE) {
                if (saved_game.kept_chapter > 1 ||
                    save_summaries[slot].picture == SAVE_PICTURE_CHAPTER) {
                    saved_game.player_set_chosen = 0;
                } else {
                    saved_game.player_set_chosen = 1;
                }
            }
        }
        if (saved_game.play_mode != PLAY_MODE_STORY) {
            mission_select.cursor_put(saved_game.chapter);
        }
        progress_state_fall(&menu_banner.progress.state);
        progress_state_fall(&progress.state);
        progress_state_fall(&backdrop.progress.state);
        music_fade(0, FADE_FROM_CURRENT, MUSIC_FADE_FRAMES);
    } else {
        question = true;
        bank_sound_start(MENU_ASK_SOUND, SOUND_NO_UNIT);
        // @bug logic: place is a display position but save_summaries uses slot
        // numbers. if the display order differs, the message can reflect the
        // wrong save
        message = save_summaries[place].state == SAVE_SUMMARY_FAILED
                      ? SAVES_EMPTY_TEXT_ID
                      : SAVES_ASK_LOAD_TEXT_ID;
    }
}

void LoadGameScreen::cancel()
{
    if (question) {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        question = false;
    } else {
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        closing = 1;
        next_mode = MODE_MAIN_MENU;
        progress_state_fall(&menu_banner.progress.state);
        progress_state_fall(&progress.state);
    }
}

#define OPEN_WAIT_MOST 300

// wait for the load queue, and in Japanese for CHAPTER_SCREEN_KEY too, at most
// OPEN_WAIT_MOST steps
//
// @hack link: __forceinline keeps the wait in both opens where inline alone
// would leave a call
static __forceinline void save_open_wait(void)
{
    for (save_open_wait_steps = 0; !((language != LANGUAGE_JAPANESE ||
                                      key_slot_is_loaded(CHAPTER_SCREEN_KEY)) &&
                                     !load_queue_busy_inline());
         save_open_wait_steps++) {
        if (save_open_wait_steps >= OPEN_WAIT_MOST) {
            break;
        }
        task_leave(1);
    }
}

#define LOAD_BANNER_INSET 156 // in pixels

void LoadGameScreen::open()
{
    question = false;
    closing = 0;
    saves_screen_reset();
    // the cursor keeps its place unless the screen opens from the main menu
    if (mode_left == MODE_MAIN_MENU) {
        int found = 0;
        for (unsigned char i = 0; i < system_save.save_order.count; i++) {
            int slot = system_save.save_order.slots[i];
            if (slot == system_save.save_chosen) {
                found = i;
            }
            save_summaries[slot].play_time = system_save.slot_play_times[slot];
        }
        cursor.clear();
        cursor.set(found);
        cursor.set_last(system_save.save_order.count - 1);
    }
    save_pictures_take_around(cursor.current(), save_summaries_list,
                              system_save.save_order.count);
    save_open_wait();
    bar_step = 0;
    message = 0;
    BannerImages images = {LOAD_BANNER_IMAGE, BANNER_BACK_IMAGE,
                           BANNER_BESIDE_IMAGE, BANNER_EDGE_IMAGE,
                           BANNER_INNER_EDGE_IMAGE};
    menu_banner_start(&images, LOAD_BANNER_INSET);
    progress_state_rise(&progress.state);
    slot = system_save.save_order.slots[cursor.current()];
}

#define LOAD_BUTTONS_TEXT_ID 0x46

void LoadGameScreen::draw()
{
    float alpha = progress_value_update();
    save_summaries_draw(&cursor, alpha, system_save.save_order.count,
                        system_save.save_order.count, save_summaries_list);
    // the message stays up as the screen closes on a game it has read
    if (question || (next_mode & NEXT_MODE_SAVE_SLOT)) {
        bar_step = save_menu_message_bar_step_draw(alpha, message,
                                                   LOAD_BUTTONS_TEXT_ID);
    } else {
        bar_step =
            save_menu_message_bar_step_draw(alpha, 0, LOAD_BUTTONS_TEXT_ID);
    }
    save_number_draw(&slot, alpha);
}

void LoadGameScreen::update()
{
    int before = cursor.next();
    if (!question) {
        cursor.update(&pads[player_pads[0]]);
    }
    if (before != cursor.next()) {
        slot = system_save.save_order.slots[cursor.next()];
        save_pictures_take_around(cursor.next(), save_summaries_list,
                                  system_save.save_order.count);
    }
}

void LoadGameScreen::close()
{
    item_slots_release();
}

SaveGameScreen::SaveGameScreen()
    : cursor(PAD_WAY_DOWN, PAD_WAY_UP, 0, CURSOR_PRESS_STEPS,
             CURSOR_HOLD_STEPS),
      slot(0), bar(SAVES_BAR_IMAGE, SAVES_BAR_SECOND_IMAGE, SAVES_BAR_HEIGHT),
      prompt(8, 415), ticker(8, 1.0F)
{
}

// the flash of the screen as a save is written, in steps
#define WRITE_SHADE_RISE 2
#define WRITE_SHADE_HOLD 1
#define WRITE_SHADE_FALL 16
#define WRITE_SHADE_PRESET 2

#ifdef NGB_ARM64
// the last row belongs to the question that was shown. a later volume
// reading can refuse that write but must never switch it to an overwrite
int SavePrompt::ask(int place)
{
    slot = system_save.save_order.slots[place];
    create = place == system_save.save_order.count;
    strcpy(directory, save_slots.entries[slot].directory);
    if (create) {
        return SAVES_ASK_SAVE_NEW_TEXT_ID;
    }
    return save_summaries[slot].story_chapter == 1
               ? SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID
               : SAVES_ASK_SAVE_OVER_TEXT_ID;
}

int SavePrompt::confirm(int place)
{
    const SaveOrder &order = system_save.save_order;
    const SaveListEntry &target = save_slots.entries[slot];
    int result = SAVE_CHANGED;
    if (place <= order.count && order.slots[place] == slot &&
        create == (place == order.count) &&
        create == (target.result == SAVE_LIST_EMPTY) &&
        !strcmp(directory, target.directory)) {
        result = create ? save_list_write_new(&save_slots)
                        : save_list_write_over(&save_slots, slot);
    }
    if (result == SAVE_CHANGED && !save_list_rebuild()) {
        result = SAVE_IO_FAILED;
    }
    return save_slots.status = result;
}

// the last index is also the cached decision to display a new row. refresh
// on entry and after writing, never from the per-frame draw
int save_wheel_refresh(WheelCursor &cursor, int place)
{
    int last = system_save.save_order.count;
    if (!save_wheel_has_new_row()) {
        last--;
    }
    cursor.set_last(last);
    cursor.set(place > last ? last : place);
    return system_save.save_order.slots[cursor.current()];
}
#endif

void SaveGameScreen::confirm()
{
    switch (question) {
    case SAVE_QUESTION_NONE: {
        question = SAVE_QUESTION_ASKING;
        bank_sound_start(MENU_ASK_SOUND, SOUND_NO_UNIT);
#ifdef NGB_ARM64
        message = choice.ask(cursor.current());
#else
        if (save_wheel_has_new_row()) {
            int count = system_save.save_order.count;
            if (cursor.current() == count) {
                message = SAVES_ASK_SAVE_NEW_TEXT_ID;
                break;
            }
        }
        int slot = system_save.save_order.slots[cursor.current()];
        message = save_summaries[slot].story_chapter == 1
                      ? SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID
                      : SAVES_ASK_SAVE_OVER_TEXT_ID;
#endif
        break;
    }
    case SAVE_QUESTION_ASKING:
        question = SAVE_QUESTION_WRITING;
        bank_sound_start(MENU_CONFIRM_SOUND, SOUND_NO_UNIT);
#ifdef NGB_ARM64
        written_message =
            choice.create ? SAVES_SAVED_NEW_TEXT_ID : SAVES_SAVED_OVER_TEXT_ID;
        if (choice.confirm(cursor.current()) != SAVE_OK) {
            // a new slot may have appeared or the volume may be full now
            int place =
                choice.create ? system_save.save_order.count : cursor.current();
            slot = save_wheel_refresh(cursor, place);
            save_pictures_take_around(cursor.current(), save_summaries_list,
                                      system_save.save_order.count);
        }
#else
        if (save_wheel_has_new_row()) {
            int count = system_save.save_order.count;
            if (cursor.current() == count) {
                written_message = SAVES_SAVED_NEW_TEXT_ID;
                save_list_write_new(&save_slots);
                screen_shade_track_add(WRITE_SHADE_PRESET, WRITE_SHADE_RISE,
                                       WRITE_SHADE_HOLD, WRITE_SHADE_FALL);
                break;
            }
        }
        written_message = SAVES_SAVED_OVER_TEXT_ID;
        save_list_write_over(&save_slots,
                             system_save.save_order.slots[cursor.current()]);
#endif
        screen_shade_track_add(WRITE_SHADE_PRESET, WRITE_SHADE_RISE,
                               WRITE_SHADE_HOLD, WRITE_SHADE_FALL);
        break;
    case SAVE_QUESTION_FAILED:
        question = SAVE_QUESTION_NONE;
        message = 0;
        break;
    }
}

void SaveGameScreen::cancel()
{
    switch (question) {
    case SAVE_QUESTION_NONE:
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        question = SAVE_QUESTION_CLOSING;
        progress_state_fall(&menu_banner.progress.state);
        progress_state_fall(&progress.state);
        break;
    case SAVE_QUESTION_ASKING:
        bank_sound_start(MENU_BACK_SOUND, SOUND_NO_UNIT);
        question = SAVE_QUESTION_NONE;
        message = 0;
        break;
    }
}

#define SAVE_BANNER_INSET 145 // in pixels

void SaveGameScreen::open()
{
    last_saved_slot = SAVE_SLOT_NONE;
    saves_made = 0;
    question = SAVE_QUESTION_NONE;
    saves_screen_reset();
    for (unsigned char i = 0; i < system_save.save_order.count; i++) {
        int slot = system_save.save_order.slots[i];
        save_summaries[slot].play_time = system_save.slot_play_times[slot];
    }
    cursor.clear();
#ifdef NGB_ARM64
    save_wheel_refresh(cursor, 0);
    if (saved_game.save_slot == SAVED_GAME_NO_SLOT) {
        if (cursor.last() == system_save.save_order.count) {
            cursor.set(system_save.save_order.count);
        }
#else
    if (save_wheel_has_new_row()) {
        cursor.set_last(system_save.save_order.count);
    } else {
        cursor.set_last(system_save.save_order.count - 1);
    }
    if (saved_game.save_slot == SAVED_GAME_NO_SLOT) {
        if (save_wheel_has_new_row()) {
            cursor.set(system_save.save_order.count);
        } else {
            cursor.set(0);
        }
#endif
    } else {
        int wanted = saved_game.save_slot;
        int found = 0;
        for (unsigned int i = 0; i < system_save.save_order.count; i++) {
            if (system_save.save_order.slots[i] == wanted) {
                found = i;
                break;
            }
        }
        cursor.set(found);
    }
    save_pictures_take_around(cursor.current(), save_summaries_list,
                              system_save.save_order.count);
    save_open_wait();
    bar_step = 0;
    message = 0;
    written_message = 0;
    screen_tint_stop(0);
    BannerImages images = {SAVE_BANNER_IMAGE, SAVE_BANNER_BACK_IMAGE,
                           SAVE_BANNER_BESIDE_IMAGE, SAVE_BANNER_EDGE_IMAGE,
                           SAVE_BANNER_INNER_EDGE_IMAGE};
    menu_banner_start(&images, SAVE_BANNER_INSET);
    progress_state_rise(&progress.state);
    slot = system_save.save_order.slots[cursor.current()];
}

#define SAVE_SHADE_ORDER 0x1e0

void SaveGameScreen::draw()
{
    float alpha = progress_value_update();
    unsigned int count = system_save.save_order.count;
    unsigned int rows = count;
#ifdef NGB_ARM64
    if (cursor.last() == (int)count) {
#else
    if (save_wheel_has_new_row()) {
#endif
        rows = count + 1;
        if (rows > SAVE_SLOTS) {
            rows = SAVE_SLOTS;
        }
    }
    save_summaries_draw(&cursor, alpha, rows, count, save_summaries_list);
    if (question == SAVE_QUESTION_WRITING) {
        if (save_slots.status == SAVE_OK) {
            message = written_message;
            question = SAVE_QUESTION_WRITTEN;
            save_written_commit(this);
        } else {
            message = SAVES_SAVE_FAILED_TEXT_ID;
            question = SAVE_QUESTION_FAILED;
        }
    }
    bar_step =
        save_menu_message_bar_step_draw(alpha, message, PICK_PROMPT_TEXT_ID);
    if (question == SAVE_QUESTION_WRITTEN && bar_step == BAR_TOLD) {
        question = SAVE_QUESTION_NONE;
        message = 0;
    }
    save_number_draw(&slot, alpha);
    screen_shade.order = SAVE_SHADE_ORDER;
    screen_shade.bucket = DRAW_LAST;
    screen_shade.tracks_only = 1;
}

void SaveGameScreen::update()
{
    int before = cursor.next();
    if (!question) {
        cursor.update(&pads[player_pads[0]]);
    }
    if (before != cursor.next()) {
        slot = system_save.save_order.slots[cursor.next()];
        save_pictures_take_around(cursor.next(), save_summaries_list,
                                  system_save.save_order.count);
    }
}

void SaveGameScreen::close()
{
    item_slots_release();
    if (saves_made == 1) {
        system_save_write();
    }
}

// offer a new save row if a slot and enough disk space are available. an empty
// list always offers the row, even on a full disk
bool save_wheel_has_new_row(void)
{
#ifdef NGB_ARM64
    int count = system_save.save_order.count;
    return !count || (count < SAVE_SLOTS && save_space_for_new() == SAVE_OK);
#else
    bool room = false;
    if (system_save.save_order.count < SAVE_SLOTS) {
        ULARGE_INTEGER free_bytes;
        // @bug uninitialized: if GetDiskFreeSpaceExA fails, the room test
        // uses whatever the stack held in free_bytes
        GetDiskFreeSpaceExA(saves_root, &free_bytes, 0, 0);
        unsigned int free_blocks =
            (unsigned int)(free_bytes.QuadPart / SAVE_BLOCK_SIZE);
        // @bug arithmetic: XGetDiskClusterSizeA returns 0 on failure.
        // saved_game_blocks then divides by zero
        unsigned int cluster_size = XGetDiskClusterSizeA(saves_root);
        if (free_blocks >= saved_game_blocks(cluster_size)) {
            room = true;
        }
    }
    return room || system_save.save_order.count == 0;
#endif
}

void save_written_commit(SaveGameScreen *screen)
{
    int place = screen->cursor.current();
    int slot = system_save.save_order.slots[place];
#ifdef NGB_ARM64
    save_wheel_refresh(screen->cursor, place);
#else
    int count = system_save.save_order.count;
    // @bug logic: the cursor is given the row for a new saved game without
    // asking save_wheel_has_new_row. on a full disk that row isn't drawn, and a
    // save made there isn't counted in the order
    if (count < SAVE_SLOTS) {
        screen->cursor.set_last(count);
    }
#endif
    system_save.save_chosen = slot;
    saved_game.save_slot = slot;
    play_time_keep();
    save_summaries[slot].state = SAVE_SUMMARY_USED;
    save_summary_fill(&saved_game, &save_summaries[slot], slot);
    // @hack spelling: reread system_save.save_order.count even though count
    // holds the same value
    save_pictures_take_around(place, save_summaries_list,
                              system_save.save_order.count);
    last_saved_slot = slot;
    saves_made = 1;
    system_save_write();
}

void load_game_task(void)
{
    task_work_run(&load_game_screen);
    menu_done = 1;
    task_end_current_inline();
}

void save_game_task(void)
{
    task_work_run(&save_game_screen);
    menu_done = 1;
    task_end_current_inline();
}

#define ROWS_AROUND 3 // drawn on each side of the cursor

// the rows from filled up to count show an empty summary
void save_summaries_draw(WheelCursor *cursor, float alpha, unsigned int count,
                         unsigned int filled, SummaryListFill fill)
{
    SaveSummary *summaries[SAVE_SUMMARIES];
    fill(summaries);
    for (unsigned int i = 0; i < count; i++) {
        int offset = i - cursor->current();
        int top = save_wheel_spacing * offset -
                  (int)(cursor->offset() * save_wheel_spacing);
        float distance = (float)top / (save_wheel_spacing * 2);
        float near = 1.0F - (distance >= 0.0F ? distance : -distance);
        float faded = (near - 1.0F) * save_wheel_fade + near;
        float level = faded < 0.0F ? 0.0F : faded;
        if (abs(offset) <= ROWS_AROUND) {
            if (i < filled) {
                save_summary_draw(top, summaries[i], level * alpha);
            } else {
                SaveSummary empty;
                save_summary_reset(&empty);
                save_summary_draw(top, &empty, level * alpha);
            }
        }
    }
    save_summary_shade_queue(alpha);
}

// take the pictures of the row at and of its neighbours into the item slots
void save_pictures_take_around(int at, SummaryListFill list, unsigned int count)
{
    SaveSummary *summaries[SAVE_SUMMARIES];
    unsigned short ids[3];
    // @hack redundant: taken is a second counter beside i. i and a count of 3
    // cover the job
    unsigned char taken = 0;
    list(summaries);
    for (int i = 0; i < 3; i++) {
        // before row 0, place wraps round and index becomes the last
        unsigned int place = at - 1 + i;
        unsigned int index =
            place > SAVE_SUMMARIES - 1 ? SAVE_SUMMARIES - 1 : place;
        if (index < count) {
            ids[taken] = summaries[index]->picture;
        } else {
            ids[taken] = SAVE_PICTURE_EMPTY;
        }
        taken++;
    }
    item_slots_take(ids, CATALOG_SAVE_IMAGE, 0, taken);
}

void save_summaries_list(SaveSummary **list)
{
    for (unsigned int i = 0; i < system_save.save_order.count; i++) {
        list[i] = &save_summaries[system_save.save_order.slots[i]];
    }
}
