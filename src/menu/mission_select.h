// the mission select: a wheel of rows of missions, and a menu of the picked
// mission's difficulties. MENU_TASK_MISSION_SELECT runs it
#ifndef MENU_MISSION_SELECT_H
#define MENU_MISSION_SELECT_H

#include "game/difficulty.h"
#include "menu/entry_menu.h"
#include "menu/menu_text.h"
#include "menu/tween.h"
#include "menu/wheel_cursor.h"
#include "save/system_save.h"

struct Pad;

// a value from low to high. a step past one end goes round to the other end
struct WrappingValue {
    unsigned int value;
    unsigned int low;
    unsigned int high;
    int changed; // 1 when the last step took a repeat, or else 0
};

// step value by pad's repeats: one down for PAD_WAY_LEFT, or else one up for
// PAD_WAY_RIGHT
void wrapping_value_step(WrappingValue *value, const Pad *pad);

// the phases of the mission select
#define MISSION_SELECT_CLOSED 0
#define MISSION_SELECT_CHOOSING 1 // the cursor moves over the grid
#define MISSION_SELECT_DIFFICULTY 2 // the menu of difficulties is open
#define MISSION_SELECT_PHASES 3

// transition duration in steps, indexed by current phase then destination.
// staying in the same phase takes zero steps
extern const unsigned int mission_phase_steps[MISSION_SELECT_PHASES]
                                             [MISSION_SELECT_PHASES];

// all rows have MISSION_GRID_COLUMNS missions except the last, which has one
// mission in column 0
#define MISSION_GRID_COLUMNS 5
#define MISSION_ROWS 10
#define MISSION_LAST_ROW (MISSION_ROWS - 1)

// the mission at each place, row by row. the wheel shows the first 46 places
extern unsigned char mission_grid[MISSIONS];

inline unsigned char mission_grid_at(int row, int column)
{
    int index = row * MISSION_GRID_COLUMNS + column;
    return mission_grid[index];
}

#define MISSION_PLAYABLE_TEXT_ID 0x46
#define MISSION_LOCKED_TEXT_ID 0x47

struct MissionSelect {
    MissionSelect();
    // put the cursor at rest on mission's place, or on the first place when
    // mission_grid doesn't hold mission. for a place the wheel doesn't show,
    // the cursor can end past the last row
    void cursor_put(int mission);

    // nothing reads unk_0 or unk_4, which the constructor sets to 0
    int unk_0;
    int unk_4;
    int phase; // a MISSION_SELECT_ phase
    int next_phase;
    unsigned int phase_steps; // steps left of the change to next_phase
    // the best score of the mission the cursor is on, or is moving to
    TickerText ticker;
    BottomBar bar;
    // MISSION_PLAYABLE_TEXT_ID or MISSION_LOCKED_TEXT_ID, or
    // PICK_PROMPT_TEXT_ID while the menu of difficulties is open
    FadingLine prompt;
    WrappingValue column; // 0 to MISSION_GRID_COLUMNS - 1
    WheelCursor rows; // 0 to MISSION_LAST_ROW
    MenuEntry difficulties[DIFFICULTIES];
    EntryMenu difficulty_menu;
    EntryCursor difficulty_cursor;
    CursorMark difficulty_mark;
    int closing_phase; // the phase a pick was made in
    int closing_steps; // steps left after a pick before the close, or 0
};
extern MissionSelect mission_select; // the only MissionSelect

// how much of select's change of phase is left, from 1 down to 0. with no
// change under way it divides by 0
float mission_phase_fraction(MissionSelect *select);

// mission_state reports whether the player can start a mission. indices at or
// above MISSIONS are locked
#define MISSION_STATE_CLEARED (-1)
#define MISSION_STATE_LOCKED 0
#define MISSION_STATE_OPEN 1 // not cleared yet

inline int mission_state(int mission)
{
    int state = MISSION_STATE_LOCKED;
    if (mission < MISSIONS) {
        unsigned char flags = system_save.missions[mission];
        if (flags & MISSION_CLEARED) {
            state = MISSION_STATE_CLEARED;
        } else if (flags & MISSION_OPEN) {
            state = MISSION_STATE_OPEN;
        }
    }
    return state;
}

// @hack redundant: the loop rebuilds the select pointer byte by byte. select
// itself has the same value
inline MissionSelect *mission_select_rebuilt(MissionSelect *select)
{
#ifdef NGB_ARM64
    return select;
#else
    unsigned int bits = 0;
    for (unsigned int i = 0; i < sizeof(select); i++) {
        bits |= (unsigned int)select & (0xffU << (i * 8));
    }
    return (MissionSelect *)bits;
#endif
}

// run select in the calling task until it closes. next_mode becomes
// MODE_MISSION_PLAY once a mission and its difficulty are picked,
// MODE_MAIN_MENU for back, or MODE_PLAYER_SET_SELECT for PAD_Y.
//
// picking a mission sets saved_game's chapter and difficulty, and its play_mode
// to PLAY_MODE_MISSION. they stay when the player then goes back. it sets
// player_set_chosen only while player_set_select.picked is set.
//
// only mission_select_cursor_reset and cursor_put set the range the cursor
// moves in. call one of them before the first run
void mission_select_run(MissionSelect *select);
// put mission_select's cursor at rest on the first place
void mission_select_cursor_reset(void);
// set select's ticker and prompt for the mission the cursor is on, or is moving
// to. each fades over to its new text
void mission_select_texts_update(MissionSelect *select);

#endif
