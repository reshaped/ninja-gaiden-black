#include "math/curve.h"
#include "math/vector.h"

void point_curve_evaluate(PointCurve *curve)
{
    Curve axis_curve;
    axis_curve.x1 = curve->x1;
    axis_curve.x2 = curve->x2;
    axis_curve.t = curve->t;
    float *p0 = &curve->points[0].x;
    float *p1 = &curve->points[1].x;
    float *p2 = &curve->points[2].x;
    float *p3 = &curve->points[3].x;
    float *point = &curve->point.x;
    for (int i = 0; i < 3; i++, p0++, p1++, p2++, p3++, point++) {
        axis_curve.y[0] = *p0;
        axis_curve.y[1] = *p1;
        axis_curve.y[2] = *p2;
        axis_curve.y[3] = *p3;
        *point = curve_value(&axis_curve);
    }
}

void curve_trace(CurveTrace *trace)
{
    if (!trace->hook) {
        return;
    }
    Vector to;
    Vector from;
    vector_copy3(&to, &trace->curve.points[0]);
    vector_copy3(&from, &to);
    if (trace->count == 0) {
        trace->count = 1;
    }
    for (int i = 1; i < trace->count; i++) {
        trace->curve.t = (float)i / (float)trace->count;
        point_curve_evaluate(&trace->curve);
        vector_copy3(&to, &trace->curve.point);
        trace->hook(&from, &to, trace->context);
        vector_copy3(&from, &to);
    }
    vector_copy3(&to, &trace->curve.points[3]);
    trace->hook(&from, &to, trace->context);
}

void curve_trace_line(CurveTrace *trace)
{
    if (!trace->hook) {
        return;
    }
    Vector to;
    Vector offset;
    Vector from;
    Vector delta;
    vector_subtract(&delta, &trace->curve.points[3], &trace->curve.points[0]);
    vector_copy3(&to, &trace->curve.points[0]);
    vector_copy3(&from, &to);
    if (trace->count == 0) {
        trace->count = 1;
    }
    for (int i = 1; i < trace->count; i++) {
        trace->curve.t = (float)i / (float)trace->count;
        offset.x = delta.x;
        offset.y = delta.y;
        offset.z = delta.z;
        vector_scale(&offset, &offset, trace->curve.t);
        vector_add(&offset, &trace->curve.points[0], &offset);
        to.x = offset.x;
        to.y = offset.y;
        to.z = offset.z;
        trace->hook(&from, &to, trace->context);
        from.x = to.x;
        from.y = to.y;
        from.z = to.z;
    }
    to.x = trace->curve.points[3].x;
    to.y = trace->curve.points[3].y;
    to.z = trace->curve.points[3].z;
    trace->hook(&from, &to, trace->context);
}
