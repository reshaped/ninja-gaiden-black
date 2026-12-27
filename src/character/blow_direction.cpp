#include "character/blow.h"
#include "character/current.h"
#include "character/state.h"
#include "character/strike_effects.h"
#include "item/category.h"
#include "item/unit.h"
#include "math/vector.h"
#include "unit/lookup.h"
#include "unit/unit.h"

// ignore directions at or below this squared length
#define WAY_LEAST_SQUARED 0.0001F

void blow_direction(Vector *to, Blow *blow)
{
    Vector way = {0.0F};
    Unit *attacker = blow->attacker_unit;
    if (!attacker) {
        vector_scale(&way, (const Vector *)&current_state->body_space._31,
                     -1.0F);
    } else {
        // [1] is one step ago, at impact, and [2] the step before that
        switch (attacker->family) {
        case UNIT_CHARACTER: {
            unsigned char kind = blow->kind;
            CharacterState *state = current_state;
            if (STRIKE_ALONG_ATTACKER_Z(kind)) {
                vector_copy3(&way, (const Vector *)&attacker->matrices[1]._31);
            } else {
                int moved = 0;
                if (STRIKE_ALONG_TRAVEL(kind)) {
                    if (state->contact.kind) {
                        Unit *mover = state->contact.unit;
                        vector_subtract(&way, &mover->positions[1],
                                        &mover->positions[2]);
                    } else {
                        vector_subtract(&way, &attacker->positions[1],
                                        &attacker->positions[2]);
                    }
                    moved = !(WAY_LEAST_SQUARED >= vector_length_squared(&way));
                }
                if (!moved) {
                    vector_subtract(&way, &state->decision.snapshot.unit_point,
                                    &attacker->positions[1]);
                }
            }
            if (vector_length_squared(&way) <= WAY_LEAST_SQUARED) {
                vector_scale(&way, (const Vector *)&state->body_space._31,
                             -1.0F);
            }
            break;
        }
        case UNIT_ITEM:
            switch (item_unit_blow_way_mode(attacker)) {
            case ITEM_BLOW_WAY_ALONG_VELOCITY:
                vector_copy3(&way, &attacker->velocities[1]);
                if (!(WAY_LEAST_SQUARED >= vector_length_squared(&way))) {
                    break;
                }
                // fall through
            case ITEM_BLOW_WAY_ALONG_Z:
                vector_copy3(&way, (const Vector *)&attacker->matrices[1]._31);
                break;
            default:
                if (current_index == unit_carrier_before_last(blow->attacker)) {
                    vector_copy3(&way, &current_state->smoothed_travel);
                } else {
                    vector_subtract(
                        &way, &current_state->decision.snapshot.unit_point,
                        &attacker->positions[1]);
                }
                if (vector_length_squared(&way) <= WAY_LEAST_SQUARED) {
                    vector_scale(&way,
                                 (const Vector *)&current_state->body_space._31,
                                 -1.0F);
                }
                break;
            }
            break;
        default:
            vector_scale(&way, (const Vector *)&current_state->body_space._31,
                         -1.0F);
            break;
        }
    }
    vector_normalize(to, &way);
}
