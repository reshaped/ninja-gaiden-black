#include "character/actions.h"
#include "character/file.h"
#include "character/hold.h"
#include "character/links.h"
#include "character/query.h"
#include "character/state.h"
#include "character/move.h"
#include "game/world.h"
#include "scene/scene.h"
#include "system/task.h"
#include "unit/unit.h"

#define MOTIONS_TASK 7 // motions_task's index in tasks

int unit_can_act(Unit *unit)
{
    if (!unit || unit->family != UNIT_CHARACTER || unit->record >= CHARACTERS) {
        return 0;
    }
    CharacterState *state = &character_states[unit->record];
    if (state->action == ACTION_INACTIVE) {
        return 0;
    }
    if (state->hang.hung) {
        return 0;
    }
    if (scene_is_playing() && scene_as_in_play == 0) {
        return 0;
    }
    if (unit->move_class != MOVE_CLASS_GROUND &&
        unit->move_class != MOVE_CLASS_KEPT_ON_REST) {
        return 0;
    }
    if (state->position_mode == POSITION_APPLY_OFFSETS &&
        task_current == MOTIONS_TASK) {
        return 0;
    }
    if (unit_has_trait(unit, TRAIT_NO_REST)) {
        return 0;
    }
    if (state->hold.state && (state->hold.kind == HOLD_BLOCK_GROUND_7 ||
                              state->hold.kind == HOLD_BLOCK_GROUND_8 ||
                              state->hold.kind == HOLD_AT_PLACE)) {
        return 0;
    }
    return 1;
}
