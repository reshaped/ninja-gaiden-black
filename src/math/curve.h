// cubic interpolation, Bezier and Catmull-Rom curves, and piecewise linear
// approximations
#ifndef MATH_CURVE_H
#define MATH_CURVE_H
#include "math/vector.h"

// the cubic that is y[0] at 0, y[1] at x1, y[2] at x2 and y[3] at 1
struct Curve {
    float y[4];
    float x1;
    float x2;
    float t; // where curve_value reads the curve
};

// a Curve for each of x, y and z, through four points
struct PointCurve {
    Vector points[4];
    Vector point;
    float x1;
    float x2;
    float t;
};

// a Bezier or Catmull-Rom span of four points
struct CurveSpan {
    Vector points[4];
    Vector point;
    float t;
};

// takes a segment's ends, whose w is not to be read, and CurveTrace.context
typedef void (*CurveSegmentHook)(const Vector *from, const Vector *to,
                                 void *context);

struct CurveTrace {
    PointCurve curve;
    int count; // how many segments to trace the curve in
    CurveSegmentHook hook;
    void *context;
};

// the curve's value at its t
float curve_value(const Curve *curve);
// evaluate the point at the curve's current t
void point_curve_evaluate(PointCurve *curve);
// point_curve_evaluate for a Bezier span
void bezier_point(CurveSpan *span);
// set out to the point at s of the Catmull-Rom spline through p0 to p3, from p1
// at an s of 0 to p2 at 1. it returns out
extern "C" Vector *__stdcall catmull_rom_point(Vector *out, const Vector *p0,
                                               const Vector *p1,
                                               const Vector *p2,
                                               const Vector *p3, float s);

// call the trace's hook for each segment in turn, from the curve's first point
// to its last. the segments meet on the curve, at equal steps of t. a count
// below 1 makes one segment, and a null hook does nothing. the curve's t and
// point are overwritten, and a count of 0 becomes 1
void curve_trace(CurveTrace *trace);
// curve_trace along the straight line from the first point to the last
void curve_trace_line(CurveTrace *trace);

#endif
