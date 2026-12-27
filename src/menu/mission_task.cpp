// the mission select's object and its task

#include <winbase.h>
#include "game/mode.h"
#include "input/pad.h"
#include "math/float_word.h"
#include "menu/front_end.h"
#include "menu/mission_select.h"
#include "menu/request.h"
#include "menu/wheel_cursor.h"
#include "system/task.h"
#include "ui/draw_list.h"

extern const unsigned int mission_phase_steps[MISSION_SELECT_PHASES]
                                             [MISSION_SELECT_PHASES] = {
#include "menu/mission_task/mission_phase_steps.inc"
};

extern const int unread_3e9cc0[5][2] = {
#include "menu/mission_task/unread_3e9cc0.inc"
};

MissionSelect mission_select;

void panel_set_alpha(Panel *panel, float alpha)
{
    for (int i = 0; i < 4; i++) {
        panel->colors[i] = (panel->colors[i] & 0xffffff) |
                           ((unsigned char)FLOAT_WORD((alpha * 255.0F)) << 24);
    }
}

float mission_phase_fraction(MissionSelect *select)
{
    return (float)select->phase_steps /
           (float)mission_phase_steps[select->phase][select->next_phase];
}

void mission_select_task(void)
{
    mission_select_run(&mission_select);
    menu_done = 1;
    task_end_current_inline();
}

void menu_task_finish(void)
{
    menu_done = 1;
    task_end_current_inline();
}

void mission_select_cursor_reset(void)
{
    mission_select.column.changed = 0;
    mission_select.column.low = 0;
    mission_select.column.high = MISSION_GRID_COLUMNS - 1;
    mission_select.column.value = 0;
    WheelCursor *rows = &mission_select.rows;
    rows->clear();
    rows->set(0);
    rows->set_last(MISSION_LAST_ROW);
}

void wrapping_value_step(WrappingValue *value, const Pad *pad)
{
    value->changed = 0;
    if (pad->repeated & PAD_WAY_LEFT) {
        if (value->value > value->low) {
            value->value--;
        } else {
            value->value = value->high;
        }
        value->changed = 1;
    } else if (pad->repeated & PAD_WAY_RIGHT) {
        if (value->value < value->high) {
            value->value++;
        } else {
            value->value = value->low;
        }
        value->changed = 1;
    }
}
