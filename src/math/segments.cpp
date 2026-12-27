#include "math/float.h"
#include "math/geometry.h"
#include "math/scalar.h"
#include "math/vector.h"

// for parallel segments, project each endpoint onto the other segment. use the
// first projection that falls inside. otherwise pair the endpoint of p closest
// to the midpoint of q with the nearer endpoint of q
float segments_nearest_parallel(const Vector *p0, const Vector *p1,
                                const Vector *q0, const Vector *q1,
                                Vector *on_p, Vector *on_q);

// project a onto b + t*d and return t. store a - b in r
static inline float along(const Vector *a, const Vector *b, const Vector *d,
                          Vector &r)
{
    r.x = a->x - b->x;
    r.y = a->y - b->y;
    r.z = a->z - b->z;
    return (r.x * d->x + r.y * d->y + r.z * d->z) /
           (d->x * d->x + d->y * d->y + d->z * d->z);
}

template <class Point>
float SegmentProjection<Point>::segment_nearest(const Point *point,
                                                const Point *start,
                                                const Point *end,
                                                Point *nearest)
{
    float dx = end->x - start->x;
    float dy = end->y - start->y;
    float dz = end->z - start->z;
    float px = point->x - start->x;
    float py = point->y - start->y;
    float pz = point->z - start->z;
    float distance;
    if (0.0F == dx && 0.0F == dy && 0.0F == dz) {
        vector_copy3(nearest, start);
    } else {
        float t = (px * dx + py * dy + pz * dz) / (dx * dx + dy * dy + dz * dz);
        if (t <= 0.0F) {
            point_set(nearest, start->x, start->y, start->z);
        } else if (t >= 1.0F) {
            point_set(nearest, end->x, end->y, end->z);
        } else {
            point_set(nearest, start->x + t * dx, start->y + t * dy,
                      start->z + t * dz);
        }
    }
    distance = vector_distance(nearest, point);
    return distance;
}

template float SegmentProjection<Vector>::segment_nearest(const Vector *point,
                                                          const Vector *start,
                                                          const Vector *end,
                                                          Vector *nearest);

#define DETERMINANT_SCALE 100000.0F
#define DETERMINANT_UNIT (1.0F / DETERMINANT_SCALE)

float segments_nearest(const Vector *p0, const Vector *p1, const Vector *q0,
                       const Vector *q1, Vector *on_p, Vector *on_q)
{
    Vector p, q, r;
    vector_subtract(&p, p1, p0);
    vector_subtract(&q, q1, q0);
    vector_subtract(&r, p0, q0);
    float a = p.x * p.x + p.y * p.y + p.z * p.z;
    float e = q.x * q.x + q.y * q.y + q.z * q.z;
    float c = r.x * p.x + r.y * p.y + r.z * p.z;
    float f = r.x * q.x + r.y * q.y + r.z * q.z;
    float b = p.x * q.x + p.y * q.y + p.z * q.z;
    float determinant =
        float_to_int((a * e - b * b) * DETERMINANT_SCALE) * DETERMINANT_UNIT;
    if (0.0F == determinant) {
        return segments_nearest_parallel(p0, p1, q0, q1, on_p, on_q);
    }
    // @bug arithmetic: truncating the determinant to five decimals can nearly
    // double s and t. above about 21474.84 it overflows to -21474.84 and flips
    // both signs. perpendicular segments of length 12.2 with midpoints one unit
    // apart can report 6.18
    float inverse = 1.0F / determinant;
    float s = (b * f - c * e) * inverse;
    float t = (a * f - b * c) * inverse;
    if (s >= 0.0F && s <= 1.0F) {
        if (t >= 0.0F && t <= 1.0F) {
            point_set(on_p, p0->x + s * p.x, p0->y + s * p.y, p0->z + s * p.z);
            point_set(on_q, q0->x + t * q.x, q0->y + t * q.y, q0->z + t * q.z);
            return vector_distance(on_p, on_q);
        }
        if (t < 0.0F) {
            point_set(on_q, q0->x, q0->y, q0->z);
        } else {
            point_set(on_q, q1->x, q1->y, q1->z);
        }
        return SegmentProjection<Vector>::segment_nearest(on_q, p0, p1, on_p);
    }
    if (t >= 0.0F && t <= 1.0F) {
        if (s < 0.0F) {
            point_set(on_p, p0->x, p0->y, p0->z);
        } else {
            point_set(on_p, p1->x, p1->y, p1->z);
        }
        return SegmentProjection<Vector>::segment_nearest(on_p, q0, q1, on_q);
    }
    // @bug logic: clamp only the parameter farther from 0.5 and project that
    // endpoint onto the other segment. a closer pair can exist
    float s_past = ABS(s - 0.5F);
    float t_past = ABS(t - 0.5F);
    if (s_past > t_past) {
        if (s < 0.0F) {
            point_set(on_p, p0->x, p0->y, p0->z);
        } else {
            point_set(on_p, p1->x, p1->y, p1->z);
        }
        return SegmentProjection<Vector>::segment_nearest(on_p, q0, q1, on_q);
    }
    if (t < 0.0F) {
        point_set(on_q, q0->x, q0->y, q0->z);
    } else {
        point_set(on_q, q1->x, q1->y, q1->z);
    }
    return SegmentProjection<Vector>::segment_nearest(on_q, p0, p1, on_p);
}

float segments_nearest_parallel(const Vector *p0, const Vector *p1,
                                const Vector *q0, const Vector *q1,
                                Vector *on_p, Vector *on_q)
{
    Vector q, p, r;
    Vector p_on_q;
    q.x = q1->x - q0->x;
    q.y = q1->y - q0->y;
    q.z = q1->z - q0->z;
    // @hack redundant: nothing reads these three stores to r
    r.x = 0.0F;
    r.y = 0.0F;
    r.z = 0.0F;
    p.x = p1->x - p0->x;
    p.y = p1->y - p0->y;
    p.z = p1->z - p0->z;
    p_on_q.x = along(p0, q0, &q, r);
    p_on_q.y = along(p1, q0, &q, r);
    float q0_on_p = along(q0, p0, &p, r);
    float q1_on_p = along(q1, p0, &p, r);
    if (p_on_q.x >= 0.0F && p_on_q.x <= 1.0F) {
        point_set(on_p, p0->x, p0->y, p0->z);
        point_set(on_q, q0->x + p_on_q.x * q.x, q0->y + p_on_q.x * q.y,
                  q0->z + p_on_q.x * q.z);
    } else if (p_on_q.y >= 0.0F && p_on_q.y <= 1.0F) {
        point_set(on_p, p1->x, p1->y, p1->z);
        point_set(on_q, q0->x + p_on_q.y * q.x, q0->y + p_on_q.y * q.y,
                  q0->z + p_on_q.y * q.z);
    } else if (q0_on_p >= 0.0F && q0_on_p <= 1.0F) {
        point_set(on_p, p0->x + q0_on_p * p.x, p0->y + q0_on_p * p.y,
                  p0->z + q0_on_p * p.z);
        point_set(on_q, q0->x, q0->y, q0->z);
    } else if (q1_on_p >= 0.0F && q1_on_p <= 1.0F) {
        point_set(on_p, p0->x + q1_on_p * p.x, p0->y + q1_on_p * p.y,
                  p0->z + q1_on_p * p.z);
        point_set(on_q, q1->x, q1->y, q1->z);
    } else {
        float p0_past = ABS(p_on_q.x - 0.5F);
        float p1_past = ABS(p_on_q.y - 0.5F);
        if (p0_past > p1_past) {
            point_set(on_p, p1->x, p1->y, p1->z);
            if (p_on_q.y < 0.0F) {
                point_set(on_q, q0->x, q0->y, q0->z);
            } else {
                point_set(on_q, q1->x, q1->y, q1->z);
            }
        } else {
            point_set(on_p, p0->x, p0->y, p0->z);
            if (p_on_q.x < 0.0F) {
                point_set(on_q, q0->x, q0->y, q0->z);
            } else {
                point_set(on_q, q1->x, q1->y, q1->z);
            }
        }
    }
    return vector_distance(on_p, on_q);
}
