#include <string.h>
#include "character/current.h"
#include "character/hold.h"
#include "character/state.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "character/hold_place/values.inc"

#define HOLD_PLACES 10

// host part and local rotation of the attachment
struct HoldPlace {
    unsigned char part;
    char pad_1[3];
    int angle_x;
    int angle_y;
    int angle_z;
};

HoldPlace hold_places[HOLD_PLACES] = {
#include "character/hold_place/hold_places.inc"
};

// active entries in hold_places
int hold_place_count = HOLD_PLACE_COUNT_INITIAL;

// offset in the rotated attachment frame
float hold_place_offset[3] = {
#include "character/hold_place/hold_place_offset.inc"
};

static inline int unit_kept_at_places(const Unit *unit)
{
    return unit->kind == CHAR_MIST || unit->kind == CHAR_MIMIC;
}

int hold_place_set(Hold *hold)
{
    int result = 0;
    Unit *other;
    if (!hold->state || !(other = hold->unit)) {
        return 0;
    }
    if (hold->kind == HOLD_PLACE_HOST && unit_kept_at_places(other) &&
        character_states[other->record].hold.state) {
        hold->part = current_state->hold.part;
        matrix_copy(&hold->matrix, &current_state->hold.matrix);
        result = 1;
    } else if (hold->kind == HOLD_PLACE_HOST && unit_kept_at_places(other)) {
        // reserve part numbers across all hosts, including unrelated units
        int taken[UNIT_PARTS];
        memset(taken, 0, sizeof(taken));
        int found = 0;
        int best = 0;
        float least_square = 0.0F;
        int i = 0;
        while (i < UNITS) {
            // @hack redundant: character_in_range_signed(i) repeats the loop's
            // range check. the loop can call character_at(i) directly
            Unit *character = character_in_range_signed(i);
            if (character && unit_kept_at_places(character)) {
                CharacterState *state = &character_states[character->record];
                if (state->hold.state && state->hold.kind == HOLD_AT_PLACE) {
                    taken[state->hold.part] = 1;
                }
            }
            i++;
        }
        // choose the closest free attachment using last step's positions
        for (int place = 0; place < hold_place_count; place++) {
            int part = hold_places[place].part;
            if (!taken[part]) {
                Unit *current = current_unit;
                matrix_stack_push();
                matrix_load_at(&current->matrices[1], current->position_before);
                // @hack redundant: part comes from an unsigned byte and cannot
                // be negative
                if (part >= 0) {
                    matrix_product(&matrix_current,
                                   &current->matrices[UNIT_OWN_MATRICES + part],
                                   &matrix_current);
                }
                Vector apart;
                floats3_copy(&apart.x, &matrix_current._41);
                matrix_pop(1);
                // @hack redundant: read hold->unit instead of using other
                vector_subtract(&apart, &apart, &hold->unit->positions[1]);
                float square = vector_length_squared(&apart);
                if (!found || square < least_square) {
                    found = 1;
                    best = place;
                    least_square = square;
                }
            }
        }
        // @hack redundant: best is already 0 when the search fails
        if (!found) {
            best = 0;
        }
        hold->part = hold_places[best].part;
        matrix_push_base();
        matrix_rotate_y(ANGLE_HALF_TURN);
        matrix_rotate_y(hold_places[best].angle_y);
        matrix_rotate_x(hold_places[best].angle_x);
        matrix_rotate_z(hold_places[best].angle_z);
        matrix_translate(hold_place_offset);
        matrix_copy_inline(&hold->matrix, &matrix_current);
        matrix_pop(1);
        result = 1;
    } else if (hold->kind == HOLD_AT_PLACE &&
               unit_kept_at_places(current_unit) && current_state->hold.state) {
        hold->part = current_state->hold.part;
        matrix_copy(&hold->matrix, &current_state->hold.matrix);
        result = 1;
    }
    return result;
}
