#include "math/curve.h"
#include "math/vector.h"

// evaluate the Bezier span at t using only its y control values. x1 and x2 are
// ignored
static inline float curve_bezier_value(const Curve *curve)
{
    float t = curve->t;
    float t2 = t * t;
    float t3 = t2 * t;
    // the weights of the first three control values, (1 - t)^3, 3t(1 - t)^2
    // and 3t^2(1 - t), multiplied out. the fourth's is t^3
    float w0 = -t3 + 3.0F * t2 - 3.0F * t + 1.0F;
    float w1 = 3.0F * t3 - 6.0F * t2 + 3.0F * t;
    float w2 = -3.0F * t3 + 3.0F * t2;
    return w0 * curve->y[0] + w1 * curve->y[1] + w2 * curve->y[2] +
           t3 * curve->y[3];
}

float curve_value(const Curve *curve)
{
    float ys[4];
    float xs[4];
    ys[0] = curve->y[0];
    ys[1] = curve->y[1];
    ys[2] = curve->y[2];
    ys[3] = curve->y[3];
    xs[0] = 0.0F;
    xs[1] = curve->x1;
    xs[2] = curve->x2;
    xs[3] = 1.0F;
    float sum = 0.0F;
    float *x = xs;
    float *y = ys;
    for (int i = 0; i <= 3; i++, x++, y++) {
        float numerator = 1.0F;
        float denominator = 1.0F;
        for (int j = 0; j < 4; j++) {
            if (i != j) {
                numerator *= curve->t - xs[j];
                denominator *= *x - xs[j];
            }
        }
        if (0.0F != denominator) {
            numerator *= *y;
            sum += numerator / denominator;
        }
    }
    return sum;
}

void bezier_point(CurveSpan *span)
{
    Curve curve;
    curve.t = span->t;
    float *p0 = &span->points[0].x;
    float *p1 = &span->points[1].x;
    float *p2 = &span->points[2].x;
    float *p3 = &span->points[3].x;
    float *point = &span->point.x;
    for (unsigned char i = 0; i < 3; i++, p0++, p1++, p2++, p3++, point++) {
        curve.y[0] = *p0;
        curve.y[1] = *p1;
        curve.y[2] = *p2;
        curve.y[3] = *p3;
        *point = curve_bezier_value(&curve);
    }
}
