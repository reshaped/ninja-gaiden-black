#include <math.h>
#include "math/geometry.h"
#include "math/vector.h"

// treat b as on the axis through a when every component of axis cross (b - a)
// falls within this tolerance
#define ALONG_AXIS_LIMIT 0.01F

bool axis_circle_point(Vector *out, const Vector *a, const Vector *b,
                       const Vector *c, const Vector *axis)
{
    Vector ab;
    vector_subtract(&ab, b, a);
    Vector cross;
    vector_cross_inline(&cross, axis, &ab);
    if (!(cross.x < -ALONG_AXIS_LIMIT || cross.x > ALONG_AXIS_LIMIT ||
          cross.y < -ALONG_AXIS_LIMIT || cross.y > ALONG_AXIS_LIMIT ||
          cross.z < -ALONG_AXIS_LIMIT || cross.z > ALONG_AXIS_LIMIT)) {
        return false;
    }
    // the way b lies from a, square to axis
    Vector n;
    vector_cross_inline(&n, &cross, axis);
    vector_normalize(&n, &n);
    // slice the sphere centred on a through b with the plane through c
    // perpendicular to axis. h is the signed plane offset. move c along n by
    // the slice radius minus its distance from the slice centre
    float h = vector_offset_along(a, c, axis);
    float h_squared = h * h;
    float ab_squared = vector_distance_squared_inline(a, b);
    float ac_squared = vector_distance_squared_inline(a, c);
    if (h_squared > ab_squared) {
        point_set(out, c->x, c->y, c->z);
        return true;
    }
    float move = sqrt(ab_squared - h_squared) - sqrt(ac_squared - h_squared);
    vector_scale(&n, &n, move);
    vector_add(out, &n, c);
    return true;
}
