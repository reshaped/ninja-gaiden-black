// the difficulty select's one record, difficulty_select (menu/front_end.h)
#ifndef MENU_DIFFICULTY_SELECT_H
#define MENU_DIFFICULTY_SELECT_H

#include "game/difficulty.h"
#include "menu/entry_menu.h"
#include "menu/menu_text.h"
#include "menu/tween.h"

struct DifficultySelect {
    MenuEntry entries[DIFFICULTIES];
    EntryMenu menu;
    EntryCursor cursor;
    CursorMark mark;
    FadingText text; // describes the difficulty under the cursor
    BottomBar bar; // never drawn
    FadingLine line; // the prompt to pick
    ScreenPhase phase;
    Tween fade; // the alpha of the mark and the texts

    DifficultySelect();
};

#endif
