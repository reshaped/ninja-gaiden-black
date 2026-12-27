#include "collision/probe.h"
#include "collision/push_out.h"
#include "contact/settle.h"
#include "math/vector.h"

// sum the normals weighted by penetration depth and scale the result to the
// deepest hit. opposing hits can cancel to zero and still return true
bool sphere_push_out(Vector *out, const float *sphere);
bool sphere_push_out_facing(Vector *out, const float *sphere,
                            const float *direction);

bool sphere_push_out_rounds(const float *sphere, Vector *total,
                            unsigned char rounds)
{
    bool touched = false;
    Vector moved = {sphere[0], sphere[1], sphere[2], sphere[3]};
    Vector push = {0.0F, 0.0F, 0.0F, 1.0F};
    point_set(total, 0.0F, 0.0F, 0.0F);
    for (unsigned char i = 0; i < rounds; i++) {
        vector_add(&moved, &moved, &push);
        if (!sphere_push_out(&push, &moved.x)) {
            break;
        }
        float share = 1.0F / (i + 1);
        push.x *= share;
        push.y *= share;
        push.z *= share;
        vector_add(total, total, &push);
        total->w = 1.0F;
        touched = true;
    }
    return touched;
}

bool sphere_push_out_rounds_facing(const float *sphere, Vector *total,
                                   const float *direction, unsigned char rounds)
{
    bool touched = false;
    Vector moved = {sphere[0], sphere[1], sphere[2], sphere[3]};
    Vector push = {0.0F, 0.0F, 0.0F, 1.0F};
    point_set(total, 0.0F, 0.0F, 0.0F);
    for (unsigned char i = 0; i < rounds; i++) {
        vector_add(&moved, &moved, &push);
        if (!sphere_push_out_facing(&push, &moved.x, direction)) {
            break;
        }
        float share = 1.0F / (i + 1);
        push.x *= share;
        push.y *= share;
        push.z *= share;
        vector_add(total, total, &push);
        total->w = 1.0F;
        touched = true;
    }
    return touched;
}

bool sphere_push_out(Vector *out, const float *sphere)
{
    bool touched = false;
    float deepest = 0.0F;
    Vector sum = {0.0F};
    int count = probe_sphere_sight_all(sphere, 0, touch_points, touch_normals,
                                       touch_depths, touch_surfaces);
    if (count > 0) {
        int i = 0;
        do {
            if (touch_depths[i] > deepest) {
                deepest = touch_depths[i];
            }
            if (0.0F != touch_normals[i].x || 0.0F != touch_normals[i].y ||
                0.0F != touch_normals[i].z) {
                vector_set_length(&touch_normals[i], &touch_normals[i],
                                  touch_depths[i]);
            }
            vector_add_all(&sum, &sum, &touch_normals[i]);
        } while (++i < count);
        touched = true;
    }
    point_set(out, 0.0F, 0.0F, 0.0F);
    if (touched && (0.0F != sum.x || 0.0F != sum.y || 0.0F != sum.z)) {
        vector_set_length(out, &sum, deepest);
    }
    return touched;
}

bool sphere_push_out_facing(Vector *out, const float *sphere,
                            const float *direction)
{
    bool touched = false;
    float deepest = 0.0F;
    Vector sum = {0.0F};
    int count = probe_sphere_facing(sphere, 0, touch_points, touch_normals,
                                    touch_depths, touch_surfaces, direction);
    if (count > 0) {
        int i = 0;
        do {
            if (touch_depths[i] > deepest) {
                deepest = touch_depths[i];
            }
            if (0.0F != touch_normals[i].x || 0.0F != touch_normals[i].y ||
                0.0F != touch_normals[i].z) {
                vector_set_length(&touch_normals[i], &touch_normals[i],
                                  touch_depths[i]);
            }
            vector_add_all(&sum, &sum, &touch_normals[i]);
        } while (++i < count);
        touched = true;
    }
    point_set(out, 0.0F, 0.0F, 0.0F);
    if (touched && (0.0F != sum.x || 0.0F != sum.y || 0.0F != sum.z)) {
        vector_set_length(out, &sum, deepest);
    }
    return touched;
}
