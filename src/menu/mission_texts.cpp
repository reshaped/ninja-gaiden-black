// the mission select's ticker and prompt

#include "menu/mission_select.h"
#include "menu/wheel_cursor.h"
#include "text/font.h"

static inline unsigned char mission_headed_for(MissionSelect *select)
{
    MissionSelect *again = mission_select_rebuilt(select);
    if (select->rows.next() == MISSION_LAST_ROW) {
        return mission_grid_at(again->rows.next(), 0);
    }
    return mission_grid_at(again->rows.next(), select->column.value);
}

void mission_select_texts_update(MissionSelect *select)
{
    int mission = mission_headed_for(select);
    if (select->ticker.next_value != mission) {
        select->ticker.next_font = FONT_OTHER;
        select->ticker.next_value = mission;
        select->ticker.count = select->ticker.total;
    }
    MissionSelect *again = mission_select_rebuilt(select);
    // @hack redundant: the mission is looked up again though mission holds it
    bool playable =
        mission_state(mission_headed_for(again)) != MISSION_STATE_LOCKED;
    fading_line_change(&again->prompt, playable ? MISSION_PLAYABLE_TEXT_ID
                                                : MISSION_LOCKED_TEXT_ID);
}
