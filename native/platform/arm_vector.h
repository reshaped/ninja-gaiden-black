// Scalar equivalents of the SSE operations in math/vector.h. Preserve
// aliasing. The three-component operations never read indeterminate w.
#pragma once

inline void vector_add_all(Vector *to, const Vector *a, const Vector *b)
{
    *to = {a->x + b->x, a->y + b->y, a->z + b->z, a->w + b->w};
}

inline void vector_subtract_all(Vector *to, const Vector *a, const Vector *b)
{
    *to = {a->x - b->x, a->y - b->y, a->z - b->z, a->w - b->w};
}

inline void vector_scale(Vector *to, const Vector *from, float scale)
{
    *to = {from->x * scale, from->y * scale, from->z * scale, 0};
}

inline void vector_scale_all(Vector *to, const Vector *from, float scale)
{
    *to = {from->x * scale, from->y * scale, from->z * scale, from->w * scale};
}

inline void vector_cross(Vector *to, const Vector *a, const Vector *b)
{
    *to = {a->y * b->z - a->z * b->y, a->z * b->x - a->x * b->z,
           a->x * b->y - a->y * b->x, 0};
}

inline void vector_cross_inline(Vector *to, const Vector *a, const Vector *b)
{
    vector_cross(to, a, b);
}

inline void vector_copy(Vector *to, const Vector *from)
{
    *to = *from;
}
