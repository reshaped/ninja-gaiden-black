// Unaligned input may alias the output. Keep the Xbox add order, which
// differs for points, directions and homogeneous vectors.
#pragma once

inline void point_transform_inline(float *to, const float *from,
                                   const Matrix *matrix)
{
    float x = from[0], y = from[1], z = from[2];
    for (int i = 0; i < 4; ++i) {
        const float *m = &matrix->m[i];
        to[i] = ((x * m[0] + m[12]) + y * m[4]) + z * m[8];
    }
}

inline void matrix_transform_point(const Matrix *matrix, float *to,
                                   const float *from)
{
    point_transform_inline(to, from, matrix);
}

inline void point_transform_by(float *to, const Matrix *matrix,
                               const float *from)
{
    point_transform_inline(to, from, matrix);
}

inline void matrix_transform_direction(const Matrix *matrix, float *to,
                                       const float *from)
{
    float x = from[0], y = from[1], z = from[2];
    for (int i = 0; i < 3; ++i) {
        const float *m = &matrix->m[i];
        to[i] = (x * m[0] + y * m[4]) + z * m[8];
    }
}

inline void vector_transform_inline(Vector *to, const Vector *from,
                                    const Matrix *matrix)
{
    const auto v = *from;
    auto component = [&](int i) {
        const float *m = &matrix->m[i];
        return ((v.x * m[0] + v.y * m[4]) + v.z * m[8]) + v.w * m[12];
    };
    *to = {component(0), component(1), component(2), component(3)};
}
