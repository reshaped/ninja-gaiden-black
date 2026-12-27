#include "character/actions.h"
#include "character/blow.h"
#include "character/current.h"
#include "character/decision_block.h"
#include "character/snapshot.h"
#include "character/state.h"
#include "character/move.h"
#include "math/angle.h"
#include "unit/kinds.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// maximum slope for grounded reactions
#define GROUNDED_TILT_MOST (ANGLE_TURN / 6)

unsigned char current_blow_class(void)
{
    unsigned char result = BLOW_CLASS_OTHER;
    switch (current_unit->move_class) {
    case MOVE_CLASS_GROUND:
        if (current_state->surroundings.found &&
            current_state->surroundings.tilt <= GROUNDED_TILT_MOST) {
            result = BLOW_CLASS_GROUNDED;
        }
        break;
    case MOVE_CLASS_KEPT_ON_REST:
        if (current_state->surroundings.found &&
            current_state->surroundings.tilt <= GROUNDED_TILT_MOST) {
            result = BLOW_CLASS_GROUNDED_AT_REST;
        }
        break;
    case MOVE_CLASS_HOLD_TARGET:
        result = BLOW_CLASS_HOLD_TARGET;
        break;
    case MOVE_CLASS_AFLOAT:
        result = BLOW_CLASS_AFLOAT;
        break;
    case MOVE_CLASS_UNDERWATER:
        result = BLOW_CLASS_UNDERWATER;
        break;
    }
    if (current_state->decision.snapshot.position_mode ==
        POSITION_APPLY_OFFSETS) {
        result = BLOW_CLASS_OTHER;
    }
    return result;
}

int current_attacker_index(void)
{
    int index = UNIT_NONE;
    switch (current_state->contact.kind) {
    case CONTACT_STRUCK: {
        Unit *struck_by = current_state->contact.unit;
        unsigned char carrier = struck_by->carrier;
        Unit *carrier_unit = carrier < UNITS ? character_at(carrier) : 0;
        if (struck_by->kind != ITEM_D_WAVE && carrier_unit) {
            index = carrier;
        } else {
            index = current_state->contact.index;
        }
        break;
    }
    case CONTACT_HIT:
        if (!current_state->blow.pending &&
            (current_state->contact.index != current_state->blow.attacker ||
             current_state->action == ACTION_HOLD_HIT_OWNER ||
             current_unit->move_subclass != MOVE_SUBCLASS_STRUCK)) {
            index = current_state->contact.index;
        }
        break;
    }
    return unit_hang_root_index(index);
}
