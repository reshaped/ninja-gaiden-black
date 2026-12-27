#include "menu/mission_select.h"
#include "save/system_save.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

void mission_select_texts_update(MissionSelect *select);

// Synthetic. The grid and the unlocked mission are the fixture's. The texts
// must follow the cursor of the select that was passed in.
void check_mission_texts()
{
    assert(mission_select_rebuilt(&mission_select) == &mission_select);
    static MissionSelect select;
    assert(mission_select_rebuilt(&select) == &select);
    constexpr int row = 2, column = 3, mission = 7;
    auto &place = mission_grid[row * MISSION_GRID_COLUMNS + column];
    const auto kept_place = place;
    const auto kept_mission = system_save.missions[mission];
    place = mission;
    select.rows.set_last(MISSION_LAST_ROW);
    select.rows.set(row);
    select.column.value = column;
    for (bool open : {false, true}) {
        system_save.missions[mission] = open ? MISSION_OPEN : 0;
        mission_select_texts_update(&select);
        assert(select.ticker.next_value == mission);
        assert(int(select.prompt.next_id) ==
               (open ? MISSION_PLAYABLE_TEXT_ID : MISSION_LOCKED_TEXT_ID));
    }
    system_save.missions[mission] = kept_mission;
    place = kept_place;
    std::puts("Synthetic mission texts followed the cursor");
}
