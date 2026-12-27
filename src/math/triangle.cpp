#include <math.h>
#include "math/geometry.h"
#include "math/vector.h"

float segment_point_distance(Vector *nearest, const Vector *start,
                             const Vector *end, const Vector *point)
{
    Vector along;
    Vector to_point;
    float distance;
    vector_subtract(&along, end, start);
    vector_subtract(&to_point, point, start);
    float from_start = vector_dot_inline(&along, &to_point);
    if (from_start <= 0.0F) {
        vector_copy3(nearest, start);
        distance = sqrt(vector_dot_inline(&to_point, &to_point));
    } else {
        vector_subtract(&along, start, end);
        vector_subtract(&to_point, point, end);
        float from_end = vector_dot_inline(&along, &to_point);
        if (from_end <= 0.0F) {
            vector_copy3(nearest, end);
            distance = sqrt(vector_dot_inline(&to_point, &to_point));
        } else {
            Vector part;
            vector_scale(&part, &along, from_end / (from_end + from_start));
            vector_add(nearest, end, &part);
            // the part of to_point square to the segment
            vector_scale_along(&part, &to_point, &along, 0.0F);
            distance = sqrt(vector_dot_inline(&part, &part));
        }
    }
    return distance;
}

void triangle_normal(Vector *to, const Vector *points)
{
    Vector work[3];
    // @bug uninitialized: the edges' w are never set, and the cross product
    // reads them. to's w comes out 0, or a NaN where those stack words multiply
    // to an infinity or a NaN. a triangle of next to no area leaves to's w
    // alone
    vector_subtract(&work[1], &points[1], &points[0]);
    vector_subtract(&work[0], &points[2], &points[0]);
    vector_cross_inline(&work[2], &work[1], &work[0]);
    vector_normalize(to, &work[2]);
}

int column_meets_triangle(const float *normal_in, float *depth_out,
                          float *distance_out, float *direction_out,
                          const float *column, const Vector *triangle,
                          unsigned char open_edges)
{
    Vector normal;
    Vector direction;
    float distance = 0.0F;
    int i;
    direction.x = 0.0F;
    direction.y = 1.0F;
    direction.z = 0.0F;
    if (normal_in) {
        float nx = normal_in[0], ny = normal_in[1], nz = normal_in[2];
        normal.x = nx;
        normal.y = ny;
        normal.z = nz;
    } else {
        const Vector *vertices = triangle;
        Vector *face = &normal;
        triangle_normal(face, vertices);
    }
    if (normal.y <= 0.0F) {
        return 0;
    }
    {
        Vector offset;
        float end = column[1];
        offset.x = 0.0F;
        offset.y = end;
        offset.z = 0.0F;
        offset.w = 0.0F;
        vector_subtract(&offset, &offset, &triangle[0]);
        if (vector_dot_inline(&offset, &normal) > 0.0F) {
            return 0;
        }
    }
    float height;
    {
        Vector offset;
        float end = column[0];
        offset.x = 0.0F;
        offset.y = end;
        offset.z = 0.0F;
        offset.w = 0.0F;
        vector_subtract(&offset, &offset, &triangle[0]);
        height = vector_dot_inline(&offset, &normal);
    }
    if (height < 0.0F) {
        return 0;
    }
    float depth = height / normal.y;
    Vector edges[3];
    unsigned char edges_past[3];
    for (i = 0; i < 3; i++) {
        int next = (i + 1) % 3;
        edges_past[i] = 0;
        vector_subtract(&edges[i], &triangle[next], &triangle[i]);
        float length = length_xz(edges[i].x, edges[i].z);
        // the edge's normal into the triangle, one long, seen from above
        float toward_x = edges[i].z / length;
        float toward_z = -edges[i].x / length;
        // how far the column's axis lies outside the edge, seen from above,
        // below 0 inside it
        float outside = (triangle[i].x * toward_x) + (triangle[i].z * toward_z);
        if (outside > column[2]) {
            return 0;
        }
        int mask = 1 << i;
        int open = open_edges & mask;
        if (!open && outside > 0.0F) {
            return 0;
        }
        if (outside > distance) {
            distance = outside;
            direction.x = toward_x;
            direction.y = 0.0F;
            direction.z = toward_z;
        }
    }
    // project the axis onto both edges at corner k in the xz plane. if both
    // projections fall past k, that corner is closest to the axis
    for (i = 0; i < 3; i++) {
        int next = (i + 1) % 3;
        if (vector_dot_xz(&triangle[i], &edges[i]) > 0.0F) {
            edges_past[i]++;
        }
        float x = triangle[next].x;
        if (edges[i].x * x + (edges[i].z * triangle[next].z) < 0.0F) {
            edges_past[next]++;
        }
    }
    if (column[2] <= 0.0F) {
        for (i = 0; i < 3; i++) {
            unsigned char count = edges_past[i];
            if (count >= 2) {
                return 0;
            }
        }
    }
    for (i = 0; i < 3; i++) {
        unsigned char count = edges_past[i];
        if (count >= 2) {
            float length = sqrtf(triangle[i].x * triangle[i].x +
                                 triangle[i].z * triangle[i].z);
            if (length > column[2]) {
                return 0;
            }
            distance = length;
            float x = triangle[i].x, z = triangle[i].z;
            direction.x = x;
            direction.y = 0.0F;
            direction.z = z;
            break;
        }
    }
    if (depth_out) {
        *depth_out = depth;
    }
    if (distance_out) {
        *distance_out = distance;
    }
    if (direction_out) {
        float dx = direction.x, dy = direction.y, dz = direction.z;
        direction_out[0] = dx;
        direction_out[1] = dy;
        direction_out[2] = dz;
    }
    return 1;
}
