#include <math.h>
#include "lighting/light_group.h"
#include "lighting/light_kinds.h"
#include "lighting/lighting.h"
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"

// face i is bit i of a CLIP_ code and of LightingBox.faces
#define BOX_FACES 6
#define CLIP_ANY                                                               \
    (CLIP_X_ABOVE | CLIP_X_BELOW | CLIP_Y_ABOVE | CLIP_Y_BELOW |               \
     CLIP_Z_ABOVE | CLIP_Z_BELOW)

// start with the box rotation in the current matrix. each helper places the
// centre through the current map frame and builds a transform to the unit cube
// [-1, 1]

// the box is grown by margin on every side
void box_inverse_grown(const OrientedBox *box, float margin);
// save the rotation and scale in *to before translating the box
void box_inverse(Matrix *to, const OrientedBox *box);
// extend LIGHT_BOX_OPEN by source->reach along the selected face normal. face
// is a single CLIP_ bit
void box_inverse_stretched(LightSource *source, unsigned char face);

// write an outward vector of length value for a single CLIP_ face. invalid
// faces give zero
void axis_vector(Vector *out, unsigned char face, float value);
// fill face_distances for a point in the world. the current matrix must be
// what box_inverse copied out, and is left inverted
void box_face_distances(const float *point, const OrientedBox *box);

// signed distance to each face. inside the box, _ABOVE is positive and _BELOW
// negative
float face_distances[BOX_FACES];

// the lit_ pointers refer to these buffers after a lighting box blend
Vector lighting_box_colors[LIGHTING_SET_LIGHTS];
Vector lighting_box_directions[LIGHTING_SET_LIGHTS];
Vector lighting_box_ambient;

// convert DirectionalLight angles to a direction vector
#define LIGHT_DIRECTION_SET(to, light)                                         \
    ((to).x = sin(angle_radians((light).turn - ANGLE_HALF_TURN)) *             \
              cos(angle_radians((light).tilt)),                                \
     (to).y = -sin(angle_radians((light).tilt)),                               \
     (to).z = cos(angle_radians((light).turn - ANGLE_HALF_TURN)) *             \
              cos(angle_radians((light).tilt)))

int lighting_box_add(const Vector *point, LightSource *source)
{
    LightingBox *box = source->box;
    unsigned int code;
    matrix_push(&map_frames[map_frame_current].to_world);
    // neither the matrix nor its copy in inverse is read back
    matrix_scale(2.0F / (box->box.size[0] + source->reach * 2.0F),
                 2.0F / (box->box.size[1] + source->reach * 2.0F),
                 2.0F / (box->box.size[2] + source->reach * 2.0F));
    matrix_rotate_y(box->turn);
    matrix_invert_rigid();
    Matrix inverse;
    matrix_copy_inline(&inverse, &matrix_current);
    // @bug logic: using the identity instead of to_world leaves the map's
    // rotation out of the box's. translation also breaks box_face_distances
    // because it uses the map-space centre
    matrix_copy_inline(&matrix_current, &matrix_base);
    Matrix turned;
    matrix_rotate_degrees_copy(&turned, box->box.angles);
    box_inverse_grown(&box->box, source->reach);
    point_clip_code(&point->x, &code);
    if (code & CLIP_ANY) {
        matrix_pop(1);
        return 0;
    }
    matrix_copy_inline(&matrix_current, &turned);
    box_inverse(&turned, &box->box);
    point_clip_code(&point->x, &code);
    // the square of the point's distance from the box, 0 inside it
    float distance_squared = 0.0F;
    if (code & CLIP_ANY) {
        matrix_copy_inline(&matrix_current, &turned);
        box_face_distances(&point->x, &box->box);
        if (code & CLIP_X_ABOVE) {
            distance_squared = face_distances[0] * face_distances[0];
        }
        if (code & CLIP_X_BELOW) {
            distance_squared += face_distances[1] * face_distances[1];
        }
        if (code & CLIP_Y_ABOVE) {
            distance_squared += face_distances[2] * face_distances[2];
        }
        if (code & CLIP_Y_BELOW) {
            distance_squared += face_distances[3] * face_distances[3];
        }
        if (code & CLIP_Z_ABOVE) {
            distance_squared += face_distances[4] * face_distances[4];
        }
        if (code & CLIP_Z_BELOW) {
            distance_squared += face_distances[5] * face_distances[5];
        }
    }
    matrix_stack_pop();
    Vector direction;
    if (source->reach * source->reach >= distance_squared) {
        Vector color;
        float lit_share;
        float set_share;
        if (source->reach != 0.0F) {
            lit_share = sqrt(distance_squared) / source->reach;
            set_share = 1.0F - lit_share;
        } else {
            lit_share = 0.0F;
            set_share = 1.0F;
        }
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            if (box->set.lights[i].on) {
                Vector *blended = &lighting_box_directions[i];
                Vector *blended_color = &lighting_box_colors[i];
                LIGHT_DIRECTION_SET(direction, box->set.lights[i]);
                vector_set_length(&direction, &direction, set_share);
                floats3_copy(&blended->x, &lit_directions[i]->x);
                vector_set_length(blended, blended, lit_share);
                vector_add(blended, blended, &direction);
                vector_normalize(blended, blended);
                floats3_copy(&blended_color->x, lit_colors[i]);
                floats3_copy(&color.x, box->set.lights[i].color);
                vector_scale(blended_color, blended_color, lit_share);
                vector_scale(&color, &color, set_share);
                vector_add(blended_color, blended_color, &color);
                lit_directions[i] = blended;
                lit_colors[i] = &blended_color->x;
            }
        }
        Vector *ambient = &lighting_box_ambient;
        floats3_copy(&ambient->x, lit_ambient);
        floats3_copy(&color.x, box->set.ambient);
        vector_scale(ambient, ambient, lit_share);
        vector_scale(&color, &color, set_share);
        vector_add(ambient, ambient, &color);
        lit_ambient = &ambient->x;
        lighting_box_share = set_share;
    } else if (source->reach == 0.0F) {
        // unreachable. zero reach leaves the box unchanged, so any point inside
        // has distance zero
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            if (box->set.lights[i].on) {
                LIGHT_DIRECTION_SET(lighting_box_directions[i],
                                    box->set.lights[i]);
                lit_colors[i] = box->set.lights[i].color;
            }
        }
        lighting_box_share = 1.0F;
    }
    return 0;
}

void box_inverse_grown(const OrientedBox *box, float margin)
{
    Vector position;
    floats3_copy(&position.x, box->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    // @hack redundant: position's w set, which nothing reads
    position.w = 0.0F;
    matrix_scale(2.0F / (box->size[0] + margin * 2.0F),
                 2.0F / (box->size[1] + margin * 2.0F),
                 2.0F / (box->size[2] + margin * 2.0F));
    matrix_current.m[12] = position.x;
    matrix_current.m[13] = position.y;
    matrix_current.m[14] = position.z;
    matrix_invert_rigid();
}

int lighting_box_open_add(const Vector *point, LightSource *source)
{
    LightingBox *box = source->box;
    unsigned int code;
    matrix_push(&map_frames[map_frame_current].to_world);
    Matrix turned;
    matrix_rotate_degrees_copy(&turned, box->box.angles);
    for (unsigned int i = 0; i < BOX_FACES; i++) {
        unsigned char face = (1 << i) & box->faces;
        if (face) {
            matrix_copy_inline(&matrix_current, &turned);
            box_inverse_stretched(source, face);
            point_clip_code(&point->x, &code);
            if (!(code & CLIP_ANY)) {
                goto held;
            }
        }
    }
leave:
    matrix_stack_pop();
    return 0;
held:
    matrix_copy_inline(&matrix_current, &turned);
    Matrix scaled;
    box_inverse(&scaled, &box->box);
    point_clip_code(&point->x, &code);
    float distance_squared = 0.0F;
    if (code & CLIP_ANY) {
        matrix_copy_inline(&matrix_current, &scaled);
        box_face_distances(&point->x, &box->box);
        if (code & CLIP_X_ABOVE) {
            distance_squared = face_distances[0] * face_distances[0];
        }
        if (code & CLIP_X_BELOW) {
            distance_squared += face_distances[1] * face_distances[1];
        }
        if (code & CLIP_Y_ABOVE) {
            distance_squared += face_distances[2] * face_distances[2];
        }
        if (code & CLIP_Y_BELOW) {
            distance_squared += face_distances[3] * face_distances[3];
        }
        if (code & CLIP_Z_ABOVE) {
            distance_squared += face_distances[4] * face_distances[4];
        }
        if (code & CLIP_Z_BELOW) {
            distance_squared += face_distances[5] * face_distances[5];
        }
    }
    Vector direction;
    if (source->reach * source->reach >= distance_squared) {
        Vector color;
        float lit_share;
        float set_share;
        if (source->reach != 0.0F) {
            lit_share = sqrt(distance_squared) / source->reach;
            set_share = 1.0F - lit_share;
        } else {
            lit_share = 0.0F;
            set_share = 1.0F;
        }
        for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
            if (box->set.lights[i].on) {
                Vector *blended = &lighting_box_directions[i];
                Vector *blended_color = &lighting_box_colors[i];
                LIGHT_DIRECTION_SET(direction, box->set.lights[i]);
                vector_set_length(&direction, &direction, set_share);
                floats3_copy(&blended->x, &lit_directions[i]->x);
                vector_set_length(blended, blended, lit_share);
                vector_add(blended, blended, &direction);
                vector_normalize(blended, blended);
                floats3_copy(&blended_color->x, lit_colors[i]);
                floats3_copy(&color.x, box->set.lights[i].color);
                vector_scale(blended_color, blended_color, lit_share);
                vector_scale(&color, &color, set_share);
                vector_add(blended_color, blended_color, &color);
                lit_directions[i] = blended;
                lit_colors[i] = &blended_color->x;
            }
        }
        Vector *ambient = &lighting_box_ambient;
        floats3_copy(&ambient->x, lit_ambient);
        floats3_copy(&color.x, box->set.ambient);
        // @hack redundant: a statement that only names color.z
        (void)color.z;
        vector_scale(ambient, ambient, lit_share);
        vector_scale(&color, &color, set_share);
        vector_add(ambient, ambient, &color);
        lit_ambient = &ambient->x;
        lighting_box_share = set_share;
        matrix_stack_pop();
        return 0;
    }
    if (source->reach != 0.0F) {
        goto leave;
    }
    // unreachable. zero reach leaves the box unchanged, so any point inside has
    // distance zero
    for (unsigned int i = 0; i < LIGHTING_SET_LIGHTS; i++) {
        if (box->set.lights[i].on) {
            LIGHT_DIRECTION_SET(lighting_box_directions[i], box->set.lights[i]);
            lit_colors[i] = box->set.lights[i].color;
        }
    }
    lighting_box_share = 1.0F;
    matrix_stack_pop();
    return 0;
}

void box_inverse(Matrix *to, const OrientedBox *box)
{
    Vector position;
    floats3_copy(&position.x, box->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    // @hack redundant: position's w set, which nothing reads
    position.w = 0.0F;
    matrix_scale(2.0F / box->size[0], 2.0F / box->size[1], 2.0F / box->size[2]);
    matrix_copy_inline(to, &matrix_current);
    matrix_current.m[12] = position.x;
    matrix_current.m[13] = position.y;
    matrix_current.m[14] = position.z;
    matrix_invert_rigid();
}

void box_inverse_stretched(LightSource *source, unsigned char face)
{
    OrientedBox *box = &source->box->box;
    Vector position;
    floats3_copy(&position.x, box->position);
    point_transform_inline(&position.x, &position.x,
                           &map_frames[map_frame_current].to_world);
    // @hack redundant: position's w set, which nothing reads
    position.w = 0.0F;
    Vector stretch;
    axis_vector(&stretch, face, source->reach);
    // the centre moves out by half the stretch, along the box axes
    //
    // @hack spelling: the halves are worked out z, y, x, and the x and z
    // products added before y, not in x, y, z order
    float z = stretch.z * 0.5F;
    float y = stretch.y * 0.5F;
    float x = stretch.x * 0.5F;
    matrix_current.m[12] = (matrix_current.m[0] * x + matrix_current.m[8] * z) +
                           matrix_current.m[4] * y + position.x;
    matrix_current.m[13] = (matrix_current.m[1] * x + matrix_current.m[9] * z) +
                           matrix_current.m[5] * y + position.y;
    matrix_current.m[14] =
        (matrix_current.m[2] * x + matrix_current.m[10] * z) +
        matrix_current.m[6] * y + position.z;
    matrix_scale(2.0F / (box->size[0] + ABS(stretch.x)),
                 2.0F / (box->size[1] + ABS(stretch.y)),
                 2.0F / (box->size[2] + ABS(stretch.z)));
    matrix_invert_rigid();
}

void axis_vector(Vector *out, unsigned char face, float value)
{
    switch (face) {
    case CLIP_X_ABOVE:
        vector_set(out, value, 0.0F, 0.0F, 0.0F);
        break;
    case CLIP_X_BELOW:
        vector_set(out, -value, 0.0F, 0.0F, 0.0F);
        break;
    case CLIP_Y_ABOVE:
        vector_set(out, 0.0F, value, 0.0F, 0.0F);
        break;
    case CLIP_Y_BELOW:
        vector_set(out, 0.0F, -value, 0.0F, 0.0F);
        break;
    case CLIP_Z_ABOVE:
        vector_set(out, 0.0F, 0.0F, value, 0.0F);
        break;
    case CLIP_Z_BELOW:
        vector_set(out, 0.0F, 0.0F, -value, 0.0F);
        break;
    default:
        vector_set(out, 0.0F, 0.0F, 0.0F, 0.0F);
        break;
    }
}

void box_face_distances(const float *point, const OrientedBox *box)
{
    Vector local;
    // @bug logic: only the map translation reaches the centre. rotating the map
    // leaves the distance test centred on the wrong point
    Vector centre;
    floats3_copy(&centre.x, box->position);
    Vector size;
    floats3_copy(&size.x, box->size);
    floats3_subtract(&local.x, point, &centre.x);
    // undoing the size factor leaves twice the local offset because the unit
    // cube spans two units per axis
    matrix_invert_rigid();
    point_transform_inline(&local.x, &local.x, &matrix_current);
    local.x *= size.x;
    local.y *= size.y;
    local.z *= size.z;
    face_distances[0] = (box->size[0] - local.x) * 0.5F;
    face_distances[1] = (-box->size[0] - local.x) * 0.5F;
    face_distances[2] = (box->size[1] - local.y) * 0.5F;
    face_distances[3] = (-box->size[1] - local.y) * 0.5F;
    face_distances[4] = (box->size[2] - local.z) * 0.5F;
    face_distances[5] = (-box->size[2] - local.z) * 0.5F;
}

int turned_bounds_contain(TurnedBounds *box, const float *point)
{
    Vector centre;
    centre.x = (box->low[0] + box->high[0]) * 0.5F;
    centre.y = (box->low[1] + box->high[1]) * 0.5F;
    centre.z = (box->low[2] + box->high[2]) * 0.5F;
    // @hack redundant: centre.w set, which point_transform_inline overwrites
    centre.w = 0.0F;
    Vector half;
    half.x = (box->high[0] - box->low[0]) * 0.5F;
    half.y = (box->high[1] - box->low[1]) * 0.5F;
    half.z = (box->high[2] - box->low[2]) * 0.5F;
    // @hack redundant: vector_dot_inline ignores half.w
    half.w = 0.0F;
    point_transform_inline(&centre.x, &centre.x,
                           &map_frames[map_frame_current].to_world);
    float half_diagonal_squared = vector_dot_inline(&half, &half);
    Vector offset;
    floats3_subtract(&offset.x, &centre.x, point);
    if (vector_dot_inline(&offset, &offset) > half_diagonal_squared) {
        return 0;
    }
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_rotate_y(box->angle_y);
    matrix_rotate_x(box->angle_x);
    float scale_z = 1.0F / half.z;
    matrix_scale(1.0F / half.x, 1.0F / half.y, scale_z);
    matrix_current.m[12] = centre.x;
    matrix_current.m[13] = centre.y;
    matrix_current.m[14] = centre.z;
    matrix_invert_rigid();
    int outside;
    point_outside_unit_cube(point, &outside);
    matrix_pop(1);
    return outside == 0;
}
