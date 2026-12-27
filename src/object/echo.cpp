// the echoes' features, and the copies an echo draws

#include "collision/probe.h"
#include "contact/contact.h"
#include "effect/request.h"
#include "game/play.h"
#include "map/ids.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/echo.h"
#include "object/feature.h"
#include "object/state.h"
#include "render/mesh_queue.h"
#include "save/saved_game.h"
#include "screen/screen.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/kinds.h"
#include "unit/unit.h"

struct EchoQueueFeature {
    int kind;
    float scale; // of the copies
    unsigned int mesh_count;
    int meshes; // the offset in section 1 of a list of the model's meshes
};

// one copy an echo draws. over a span of the echo's age it fades out as it
// grows from nothing
struct EchoCopy {
    // in radians
    float turn_x;
    float turn_y;
    // the span, in steps of the echo's age
    unsigned int start;
    unsigned int length;
    float alpha; // as the span starts
    float scale; // final scale relative to the feature scale
    unsigned int mesh; // mesh index in the feature list
};

void echo_step(int index);
void echo_queue(int index, float scale, unsigned int mesh_count, int *meshes);

// return the first echo that state holds, or null
static inline Echo *echo_find(ObjectState *state)
{
    Echo *echo = echoes;
    for (unsigned int i = 0; i < ECHOES; i++, echo++) {
        if (echo->used && echo->state == state) {
            return echo;
        }
    }
    return 0;
}

// draw copy 0 unless saved_game.tournament exceeds 2, then draw copies 1 and 2
EchoCopy echo_copies[3] = {
#include "object/echo/echo_copies.inc"
};

Echo echoes[ECHOES] = {0};

// the wait both starts share, in frames, and the frame that last lowered it
unsigned int echo_wait = 0;
int echo_wait_frame = 0;

int *echo_feature_step(int index, int *feature)
{
    if (!world_paused) {
        echo_step(index);
    }
    return feature + FEATURE_WORDS;
}

int *echo_feature_queue(int index, int *feature)
{
    EchoQueueFeature *queue = (EchoQueueFeature *)feature;
    float scale = queue->scale;
    unsigned int mesh_count = queue->mesh_count;
    int *meshes =
        (int *)model_file_section_1_at(units[index].file, queue->meshes);
    echo_queue(index, scale, mesh_count, meshes);
    return feature + FEATURE_WORDS;
}

int *echo_feature_take(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Echo *echo = echoes;
    for (unsigned int i = 0; i < ECHOES; i++, echo++) {
        if (!echo->used) {
            echo->used = 1;
            echo->state = state;
            break;
        }
    }
    return feature + FEATURE_WORDS;
}

int *echo_feature_release(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    Echo *echo = echoes;
    for (unsigned int i = 0; i < ECHOES; i++, echo++) {
        if (echo->used && echo->state == state) {
            echo->used = 0;
            break;
        }
    }
    return feature + FEATURE_WORDS;
}

void echo_step(int index)
{
    ObjectState *state = &object_states[units[index].record];
    Echo *echo = echo_find(state);
    // @hack redundant: echo->used tested again, after echo_find
    if (echo && echo->used && echo->age < echo->life) {
        echo->age++;
    }
}

void echo_queue(int index, float scale, unsigned int mesh_count, int *meshes)
{
    Unit *unit = &units[index];
    ObjectState *state = &object_states[units[index].record];
    Echo *echo = echo_find(state);
    // @hack redundant: echo->used tested again, after echo_find
    if (!echo || !echo->used || echo->age >= echo->life) {
        return;
    }
    matrix_push(0);
    EchoCopy *copy;
    unsigned int count;
    if (saved_game.tournament > 2) {
        copy = &echo_copies[1];
        count = 2;
    } else {
        copy = &echo_copies[0];
        count = 1;
    }
    for (unsigned int i = 0; i < count; i++, copy++) {
        if (copy->mesh >= mesh_count) {
            continue;
        }
        unsigned int age = echo->age;
        if (age < copy->start) {
            continue;
        }
        age -= copy->start;
        if (age > copy->length) {
            continue;
        }
        float alpha = (1.0F - (float)age / (float)copy->length) * copy->alpha;
        float size = 1.0F - (1.0F - (float)age / (float)copy->length) *
                                (1.0F - (float)age / (float)copy->length);
        size *= scale;
        size *= copy->scale;
        matrix_load_base();
        matrix_translate(echo->position);
        matrix_rotate_y_radians(copy->turn_y);
        matrix_rotate_x_radians(copy->turn_x);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 unit->matrices[0].m);
        matrix_multiply_rotation(matrix_current.m, matrix_current.m,
                                 echo->rotation.m);
        matrix_scale(size, size, size);
        mesh_queue(unit->model, 0, meshes[copy->mesh], &matrix_current, alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_pop(1);
}

// a touch's echo: its life in steps, and the wait it sets in frames
#define ECHO_TOUCH_STEPS 140
#define ECHO_TOUCH_IDR_SOUND (SOUND_BANK_OBJECT | SOBJ_GL_IDR06 << 8)
#define ECHO_TOUCH_MDOOR_SOUND (SOUND_BANK_OBJECT | SOBJ_GL_MDOOR01 << 8 | 2)

int *echo_feature_start_on_touch(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    EchoStartFeature *start = (EchoStartFeature *)feature;
    int family = start->touch_family;
    int kind = start->touch_kind;
    float scale = start->scale;
    Unit *unit = &units[index];
    if (echo_wait > 0) {
        if (system_state.frame_count != echo_wait_frame) {
            echo_wait--;
        }
        echo_wait_frame = system_state.frame_count;
        return feature + FEATURE_WORDS;
    }
    ContactPair *pairs = units[index].contacts[0].pairs;
    for (unsigned int i = 0; i < CONTACT_PAIRS; i++) {
        if (pairs[i].used && family == units[pairs[i].other].family &&
            kind == units[pairs[i].other].kind) {
            echo_wait = ECHO_TOUCH_STEPS;
            Echo *echo = echo_find(state);
            if (!echo) {
                return feature + FEATURE_WORDS;
            }
            __declspec(align(16)) Matrix saved;
            matrix_copy_inline(&saved, &matrix_current);
            matrix_load_at(unit->matrices, unit->position);
            matrix_invert_rigid();
            Vector at;
            matrix_transform_point(&matrix_current, &at.x,
                                   &units[0].points[1].x);
            at.z = 0.0F;
            matrix_load_at(unit->matrices, unit->position);
            matrix_transform_point(&matrix_current, &at.x, &at.x);
            floats3_copy(echo->position, &at.x);
            echo->position[3] = 1.0F;
            echo->age = 0;
            echo->life = ECHO_TOUCH_STEPS;
            matrix_copy_inline(&echo->rotation, &matrix_base);
            __declspec(align(16)) Matrix placed;
            matrix_copy_inline(&placed, &matrix_base);
            placed._11 = scale;
            placed._22 = scale;
            placed._33 = scale;
            matrix_product(&placed, unit->matrices, &placed);
            placed._41 = at.x;
            placed._42 = at.y;
            placed._43 = at.z;
            if (unit->kind >= SOBJ_GL_IDR06 && unit->kind <= SOBJ_GL_IDR09) {
                bank_sound_start_at(ECHO_TOUCH_IDR_SOUND, SOUND_NO_UNIT, 0,
                                    (Vector *)echo->position);
            } else if (unit->kind >= SOBJ_GL_MDOOR01 &&
                       unit->kind <= SOBJ_GL_MDOOR04) {
                bank_sound_start_at(ECHO_TOUCH_MDOOR_SOUND, SOUND_NO_UNIT, 0,
                                    (Vector *)echo->position);
            }
            effect_request(EFFECT_RIPPLE_LONG, 0, &placed, 1);
            matrix_copy_inline(&matrix_current, &saved);
            break;
        }
    }
    return feature + FEATURE_WORDS;
}

// a strike's echo: its life in steps, and the wait it sets in frames
#define ECHO_STRIKE_STEPS 30
#define ECHO_STRIKE_REACH 2.0F // scale the touch direction by this factor
#define ECHO_STRIKE_SOUND (SOUND_BANK_MAP | MAP_LIVE_STORY_00 << 8 | 2)
// the load, in percent of a frame, that leaves no time for the effect
#define ECHO_EFFECT_LOAD_LIMIT 95.0F

int *echo_feature_start_at_strike(int index, int *feature)
{
    EchoStartFeature *start = (EchoStartFeature *)feature;
    ObjectState *state = &object_states[units[index].record];
    UnitContacts *contacts = &units[index].contacts[0];
    float scale = start->scale;
    int family = start->touch_family;
    if (echo_wait > 0) {
        if (system_state.frame_count != echo_wait_frame) {
            echo_wait--;
        }
        echo_wait_frame = system_state.frame_count;
        return feature + FEATURE_WORDS;
    }
    int found = 0;
    unsigned int i;
    for (i = 0; i < CONTACT_PAIRS; i++) {
        if (contacts->pairs[i].used &&
            family == units[contacts->pairs[i].other].family &&
            start->touch_kind == units[contacts->pairs[i].other].kind) {
            found = 1;
            break;
        }
    }
    if (found) {
        ContactPair *pair = &contacts->pairs[i];
        Vector *direction;
        Vector hit;
        int met;
        {
            Vector from;
            Vector to;
            vector_copy3(&from, &units[0].points[0]);
            vector_scale(&to, &pair->direction, ECHO_STRIKE_REACH);
            direction = &pair->direction;
            vector_add(&to, &to, &from);
            met = probe_segment(0, &from.x, &to.x, &hit, 0, 0, 0);
        }
        // @hack redundant: pair tested, which is never null
        if (PROBE_OBJECT_INDEX(met) == index && pair) {
            echo_wait = ECHO_STRIKE_STEPS;
            Echo *echo = echo_find(state);
            if (echo) {
                float x = hit.x;
                float y = hit.y;
                float z = hit.z;
                // the effect's matrix, by its axes and its place
                Vector rows[4];
                matrix_copy((Matrix *)rows, &matrix_base);
                rows[1].x = axis_y.x;
                rows[1].y = axis_y.y;
                rows[1].z = axis_y.z;
                rows[2].x = direction->x;
                rows[2].y = direction->y;
                rows[2].z = direction->z;
                vector_cross_inline(&rows[0], &rows[1], &rows[2]);
                vector_normalize(&rows[0], &rows[0]);
                rows[0].x *= scale;
                rows[1].x *= scale;
                rows[2].x *= scale;
                rows[0].y *= scale;
                rows[1].y *= scale;
                rows[2].y *= scale;
                rows[0].z *= scale;
                rows[1].z *= scale;
                rows[2].z *= scale;
                rows[3].x = x;
                rows[3].y = y;
                rows[3].z = z;
                echo->position[0] = x;
                echo->position[1] = y;
                echo->position[2] = z;
                echo->position[3] = 1.0F;
                echo->age = 0;
                echo->life = ECHO_STRIKE_STEPS;
                // @bug logic: rows holds world axes, but echo_queue turns them
                // by the object's rotation too. on a turned object the copies
                // can face another way
                matrix_copy(&echo->rotation, (Matrix *)rows);
                {
                    Matrix *rotation = &echo->rotation;
                    float s, c;
                    sin_cos_single(HALF_TURN_RADIANS, &s, &c);
                    float z0 = rotation->_31;
                    float z1 = rotation->_32;
                    float z2 = rotation->_33;
                    float z0c = z0 * c;
                    rotation->_31 = rotation->_11 * s + z0c;
                    float z1c = z1 * c;
                    rotation->_32 = rotation->_12 * s + z1c;
                    float z2c = z2 * c;
                    rotation->_33 = rotation->_13 * s + z2c;
                    float x0c = rotation->_11 * c;
                    rotation->_11 = (-s) * z0 + x0c;
                    float x1c = rotation->_12 * c;
                    rotation->_12 = (-s) * z1 + x1c;
                    float x2c = rotation->_13 * c;
                    rotation->_13 = (-s) * z2 + x2c;
                }
                bank_sound_start_at(ECHO_STRIKE_SOUND, SOUND_NO_UNIT, 0,
                                    (Vector *)echo->position);
                if (system_state.cpu_load < ECHO_EFFECT_LOAD_LIMIT &&
                    system_state.gpu_load < ECHO_EFFECT_LOAD_LIMIT &&
                    !(screen_flags & SCREEN_CAPTURED)) {
                    effect_request(EFFECT_RIPPLE_SHORT, 0, rows, 1);
                }
            } else {
                // @hack redundant: a return the last return would make
                return feature + FEATURE_WORDS;
            }
        }
    }
    return feature + FEATURE_WORDS;
}
