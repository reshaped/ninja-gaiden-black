#include "collision/box.h"
#include "math/box.h"
#include "math/geometry.h"
#include "math/vector.h"

float box_nearest(const AxisBox *box, const Vector *point, Vector *out)
{
    // @hack spelling: keep the coordinate references here. the direct form
    // reads point->x, point->y and point->z at each use
    const float &x = point->x;
    const float &y = point->y;
    const float &z = point->z;
    Vector low;
    Vector high;
    Vector centre;
    Vector offset;
    Vector start;
    Vector end;
    Vector nearest;
    float distance;

    // the point lies between opposite faces if the two signed distances have
    // opposite signs or either distance is zero
    if ((box->corner.x - x) * (box->corner.x + box->size.x - x) <= 0.0F &&
        (box->corner.y - y) * (box->corner.y + box->size.y - y) <= 0.0F &&
        (box->corner.z - z) * (box->corner.z + box->size.z - z) <= 0.0F) {
        vector_copy(out, point);
        return 0.0F;
    }

    // work in coordinates relative to the box centre
    axis_box_centre(box, &centre.x);
    point_set(&offset, x - centre.x, y - centre.y, z - centre.z);
    vector_subtract(&low, &box->corner, &centre);
    vector_set_xyz(&high, box->corner.x + box->size.x - centre.x,
                   box->corner.y + box->size.y - centre.y,
                   box->corner.z + box->size.z - centre.z);

    // outside along one axis, the nearest point lies on that face
    if ((low.x - offset.x) * (high.x - offset.x) <= 0.0F &&
        (low.z - offset.z) * (high.z - offset.z) <= 0.0F) {
        if (offset.y >= high.y) {
            vector_set_xyz(&nearest, offset.x, high.y, offset.z);
            distance = offset.y - high.y;
        } else {
            vector_set_xyz(&nearest, offset.x, low.y, offset.z);
            distance = low.y - offset.y;
        }
    } else if ((low.x - offset.x) * (high.x - offset.x) <= 0.0F &&
               (low.y - offset.y) * (high.y - offset.y) <= 0.0F) {
        if (offset.z >= high.z) {
            vector_set_xyz(&nearest, offset.x, offset.y, high.z);
            distance = offset.z - high.z;
        } else {
            vector_set_xyz(&nearest, offset.x, offset.y, low.z);
            distance = low.z - offset.z;
        }
    } else if ((low.y - offset.y) * (high.y - offset.y) <= 0.0F &&
               (low.z - offset.z) * (high.z - offset.z) <= 0.0F) {
        if (offset.x >= high.x) {
            vector_set_xyz(&nearest, high.x, offset.y, offset.z);
            distance = offset.x - high.x;
        } else {
            vector_set_xyz(&nearest, low.x, offset.y, offset.z);
            distance = low.x - offset.x;
        }
    }
    // outside along two or three axes, check the edges shared by the outer
    // faces
    else if (offset.x >= high.x && offset.z >= high.z) {
        point_set(&start, high.x, high.y, high.z);
        point_set(&end, high.x, low.y, high.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x <= low.x && offset.z >= high.z) {
        point_set(&start, low.x, high.y, high.z);
        point_set(&end, low.x, low.y, high.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x >= high.x && offset.z <= low.z) {
        point_set(&start, high.x, high.y, low.z);
        point_set(&end, high.x, low.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x <= low.x && offset.z <= low.z) {
        point_set(&start, low.x, high.y, low.z);
        point_set(&end, low.x, low.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.y >= high.y && offset.z >= high.z) {
        point_set(&start, high.x, high.y, high.z);
        point_set(&end, low.x, high.y, high.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.y <= low.y && offset.z >= high.z) {
        point_set(&start, high.x, low.y, high.z);
        point_set(&end, low.x, low.y, high.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.y >= high.y && offset.z <= low.z) {
        point_set(&start, high.x, high.y, low.z);
        point_set(&end, low.x, high.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.y <= low.y && offset.z <= low.z) {
        point_set(&start, high.x, low.y, low.z);
        point_set(&end, low.x, low.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x >= high.x && offset.y >= high.y) {
        point_set(&start, high.x, high.y, high.z);
        point_set(&end, high.x, high.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x <= low.x && offset.y >= high.y) {
        point_set(&start, low.x, high.y, high.z);
        point_set(&end, low.x, high.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x >= high.x && offset.y <= low.y) {
        point_set(&start, high.x, low.y, high.z);
        point_set(&end, high.x, low.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    } else if (offset.x <= low.x && offset.y <= low.y) {
        point_set(&start, low.x, low.y, high.z);
        point_set(&end, low.x, low.y, low.z);
        distance = SegmentProjection<Vector>::segment_nearest(&offset, &start,
                                                              &end, &nearest);
    }
    // @bug uninitialized: a NaN can fail every test. vector_add then reads an
    // unset nearest and the function returns an unset distance
    vector_add(out, &nearest, &centre);
    out->w = 1.0F;
    return distance;
}
