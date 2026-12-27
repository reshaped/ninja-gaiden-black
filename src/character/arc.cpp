#include <math.h>
#include "character/actions.h"
#include "character/arc.h"
#include "character/state.h"
#include "math/vector.h"
#include "unit/unit.h"

int unit_arc_landing(Unit *unit, float *to, const float *position,
                     const float *velocity, float *steps, float height)
{
    int reaches = 0;
    // @hack spelling: repeat the gravity checks instead of calling unit_gravity
    float gravity = UNIT_GRAVITY;
    if (unit && unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        switch (character_states[unit->record].action) {
        case ACTION_ADVANCE_UNLESS_IN_REACH:
        case ACTION_VERTICAL_JUMP:
            gravity = UNIT_GRAVITY_STRONG;
            break;
        case ACTION_DROP:
            gravity = UNIT_GRAVITY_STRONGEST;
            break;
        }
    }
    // time to the apex, then total flight time in steps
    float arc_steps = velocity[1] * (1.0F / gravity);
    // drop from apex to landing
    float drop = (velocity[1] - arc_steps * gravity * 0.5F) * arc_steps +
                 (position[1] - height);
    if (drop >= 0.0F) {
        arc_steps += sqrt((1.0F / gravity) * drop * 2.0F);
        if (to) {
            // @hack spelling: copy the result from a temporary Vector instead
            // of writing to the output directly
            Vector landing;
            landing.x = position[0];
            landing.y = height;
            landing.z = position[2];
            landing.x += velocity[0] * arc_steps;
            landing.z += velocity[2] * arc_steps;
            to[0] = landing.x;
            to[1] = landing.y;
            to[2] = landing.z;
        }
        if (steps) {
            *steps = arc_steps;
        }
        reaches = 1;
    }
    return reaches;
}

float unit_gravity(Unit *unit)
{
    float gravity = UNIT_GRAVITY;
    if (unit && unit->family == UNIT_CHARACTER && unit->record < CHARACTERS) {
        CharacterState *state = &character_states[unit->record];
        switch (state->action) {
        case ACTION_ADVANCE_UNLESS_IN_REACH:
        case ACTION_VERTICAL_JUMP:
            gravity = UNIT_GRAVITY_STRONG;
            break;
        case ACTION_DROP:
            gravity = UNIT_GRAVITY_STRONGEST;
            break;
        }
    }
    return gravity;
}

void unit_jump_velocity(Vector *to, Unit *unit, const Vector *way, float height,
                        float distance)
{
    if (!to || !way) {
        return;
    }
    // ascent and descent take equal time
    float steps = sqrt(height * 2.0F / unit_gravity(unit));
    Vector velocity;
    vector_set_length(&velocity, way, distance / (steps + steps));
    // @hack redundant: unit_gravity already supplied this value
    velocity.y += unit_gravity(unit) * steps;
    vector_copy3(to, &velocity);
}
