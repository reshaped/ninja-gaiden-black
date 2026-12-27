#include "character/rule.h"
#include "character/surface.h"
#include "math/vector.h"
#include "unit/unit.h"

void unit_axes_take_out(Unit *unit, Vector *to, const Vector *from, int which)
{
    unsigned char surface;
    if (!unit_surface_rule(unit, &surface, 0, which)) {
        surface = SURFACE_RULE_OUT_Y;
    }
    vector_copy3(to, from);
    Vector axis;
    switch (surface) {
    case SURFACE_RULE_UP_MINUS_X:
    case SURFACE_RULE_UP_X:
        to->x = 0.0F;
        break;
    case SURFACE_RULE_OUT_Y:
    case SURFACE_RULE_X_ALONG_HOLD:
    case SURFACE_RULE_Z_TO_UP:
    case SURFACE_RULE_Z_TO_DOWN:
        to->y = 0.0F;
        break;
    case SURFACE_RULE_UP_MINUS_Z:
    case SURFACE_RULE_UP_Z:
        to->z = 0.0F;
        break;
    case SURFACE_RULE_OUT_YZ:
    case SURFACE_RULE_X_TO_HOLD:
        to->y = 0.0F;
        to->z = 0.0F;
        break;
    case SURFACE_RULE_OUT_XY:
        to->x = 0.0F;
        to->y = 0.0F;
        break;
    case SURFACE_RULE_Z_FROM_AWAY:
        to->x = 0.0F;
        to->z = 0.0F;
        break;
    case SURFACE_RULE_X_TO_HOLD_ALONE:
        to->x = 0.0F;
        to->y = 0.0F;
        to->z = 0.0F;
        break;
    case SURFACE_RULE_OUT_Y_MINUS_Z:
        vector_set(&axis, 0.0F, 1.0F, -1.0F, 0.0F);
        vector_scale_along(to, from, &axis, 0.0F);
        break;
    case SURFACE_RULE_OUT_Y_MINUS_X:
        vector_set(&axis, -1.0F, 1.0F, 0.0F, 0.0F);
        vector_scale_along(to, from, &axis, 0.0F);
        break;
    case SURFACE_RULE_OUT_Y_PLUS_Z:
        vector_set(&axis, 0.0F, 1.0F, 1.0F, 0.0F);
        vector_scale_along(to, from, &axis, 0.0F);
        break;
    case SURFACE_RULE_OUT_Y_PLUS_X:
        vector_set(&axis, 1.0F, 1.0F, 0.0F, 0.0F);
        vector_scale_along(to, from, &axis, 0.0F);
        break;
    }
}
