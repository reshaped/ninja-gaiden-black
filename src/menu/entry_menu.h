// the entry menu: a column of labels, a cursor over the unlocked ones, and a
// mark that slides under it. a new entry is revealed as the menu opens
#ifndef MENU_ENTRY_MENU_H
#define MENU_ENTRY_MENU_H

#include "input/pad.h"
#include "menu/tween.h"

struct EntryMenu;

struct MenuEntry {
    int unlock; // its number (save/system_save.h)
    unsigned char on; // the cursor may stop on it
    unsigned char shown;
    unsigned char is_new; // revealed as the menu opens
    char pad_7;
};

// the entries, which the menu's owner keeps
struct MenuEntryList {
    MenuEntryList(MenuEntry *entries, unsigned int count)
        : entries(entries), count(count)
    {
    }

    MenuEntry *entries;
    unsigned int count;
};

// how the labels' alpha follows their fade
#define ENTRY_FADE_REST 0
#define ENTRY_FADE_STRAIGHT 1
#define ENTRY_FADE_CUBE 2 // by EASE_IN_CUBIC
#define ENTRY_FADE_SQUARE 3 // the cursor's label fades out last
#define ENTRY_FADE_BACK 4 // as ENTRY_FADE_STRAIGHT, after a back

#define ENTRY_REVEAL_NONE 0
#define ENTRY_REVEAL_WAITING 1 // for the labels to have faded in
#define ENTRY_REVEAL_RUNNING 2
#define ENTRY_REVEAL_SOUND_STEP 20
// the new labels start to dim. until this step the owner neither draws the mark
// nor reads the pad
#define ENTRY_REVEAL_MARK_STEP 36
#define ENTRY_REVEAL_STEPS 66 // the whole reveal

// the labels. entry i's is text first_text + i of group 9
struct EntryLabels {
    EntryLabels(int first_text, unsigned short middle)
    {
        fade.rise = 20;
        fade.fall = 20;
        fade.state.mode = PROGRESS_REST;
        fade.state.elapsed = 0;
        fade.state.value = 0.0F;
        curve = ENTRY_FADE_REST;
        this->first_text = first_text;
        this->middle = middle;
    }

    Progress fade;
    int curve; // an ENTRY_FADE_, ENTRY_FADE_REST once the fade rests
    int first_text;
    unsigned short middle; // the y of the column's middle, in pixels
    char pad_1e[2];
    int reveal; // an ENTRY_REVEAL_
    int reveal_steps;
};

// start the labels fading in, straight or by ENTRY_FADE_CUBE. once they are
// in, they reveal list's new entries
void entry_labels_open(EntryLabels *labels, MenuEntryList *list);
void entry_labels_open_cubic(EntryLabels *labels, MenuEntryList *list);

// start the labels fading out, by an ENTRY_FADE_
inline void entry_labels_close(EntryLabels *labels, int curve)
{
    labels->fade.state.mode = PROGRESS_FALL;
    labels->fade.state.elapsed = 0;
    labels->fade.state.value = 1.0F;
    labels->curve = curve;
}

// take a step of the labels' fade and reveal
void entry_labels_step(EntryLabels *labels);

// draw the labels of the entries shown. the label at index selected pulses.
// it also moves screen_shade to the labels' draw order, with only its tracks
// shown, until the shade's next step (screen/shade.h)
void __stdcall entry_labels_draw(EntryLabels *labels, MenuEntryList *list,
                                 unsigned int selected);

#define ENTRY_CURSOR_REST 0
// the cursor just arrived. holding a direction starts the next move
#define ENTRY_CURSOR_ARRIVED 1
#define ENTRY_CURSOR_PRESSED 2 // moving by a press
#define ENTRY_CURSOR_REPEATING 3 // moving by a held way

// the cursor. the ways it moves by are PAD_WAY_ bits
struct EntryCursor {
    EntryCursor()
        : forward(PAD_WAY_DOWN), back(PAD_WAY_UP),
          move_bits(PAD_WAY_UP | PAD_WAY_DOWN), press_steps(10), hold_steps(5),
          state(ENTRY_CURSOR_REST), left(0), length(0), current(0), next(0)
    {
    }

    unsigned int forward; // the ways to the next entries
    unsigned int back; // and to those before
    unsigned int move_bits; // forward | back
    int press_steps; // move duration in steps after a press
    int hold_steps; // move duration in steps while held
    int state; // an ENTRY_CURSOR_
    unsigned int left; // steps left of the move
    unsigned int length; // the move's steps, 0 at rest
    int current; // the index of the entry it stands on
    int next; // and of the entry it moves to
};

// take a step of the cursor. from rest a press moves it to the nearest
// unlocked entry that way, with a sound
void __stdcall entry_cursor_update(EntryCursor *cursor, Pad pad,
                                   EntryMenu *menu);

// the mark under the cursor's label. a pick has it pulse once
struct CursorMark {
    CursorMark() : steps(0), pulsing(0)
    {
        tween_reset(&level);
    }

    int steps; // the steps the pulse has taken
    int pulsing; // 1 once the pulse has started
    Tween level; // the mark's alpha, which its owner fades in
};

inline void cursor_mark_start(CursorMark *mark)
{
    mark->steps = 0;
    mark->pulsing = 1;
}

// take a step of the mark and queue it at alpha. it stands under cursor's
// label, and slides to the next as the cursor moves. a pulse widens and
// brightens the mark, and flattens it to nothing
void __stdcall cursor_mark_step_queue(MenuEntryList *list, EntryLabels *labels,
                                      CursorMark *mark, EntryCursor *cursor,
                                      float alpha);

struct EntryMenu {
    EntryMenu(MenuEntry *entries, unsigned int count, int first_text,
              unsigned short middle)
        : list(entries, count), labels(first_text, middle)
    {
    }

    MenuEntryList list;
    EntryLabels labels;
};

#endif
