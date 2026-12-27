#include "math/vector.h"

void vector_scale_along(Vector *to, const Vector *from, const Vector *direction,
                        float scale)
{
    if (1.0F == scale) {
        return;
    }
    Vector along;
    vector_normalize(&along, direction);
    float dot = vector_dot_inline(&along, from);
    vector_scale(&along, &along, (scale - 1.0F) * dot);
    vector_add(to, from, &along);
}
