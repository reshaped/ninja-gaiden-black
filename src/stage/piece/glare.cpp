// measure glare visibility with two invisible draws of the same mesh. count
// pixels that pass the depth test before the frame starts and again after the
// opaque pass. the second count divided by the first controls flare opacity

#include <d3d8.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "d3d8/push_buffer.h"
#include "game/play.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/glare.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/main.h"

// the most tests and draws the glares of a frame may queue
#define GLARE_TESTS 16
#define GLARE_DRAWS 8

struct GlareTest {
    Mesh *mesh;
    char pad_4[0xc];
    Matrix matrix;
    unsigned int report;
    unsigned int color_write; // D3DRS_COLORWRITEENABLE, to be put back
    char pad_58[8];
};

// a glare's flares, for piece index of stage
struct GlareDraw {
    // the piece's position through the view and the projection. w alone is
    // read, and scales the alphas: 0 at the edge of the glare's bounds, and up
    // to most inside
    Vector point;
    Stage *stage;
    int stage_index; // nothing reads it
    int index;
    char pad_1c[4];
};

// how much nearer the camera than the piece a test is drawn
#define GLARE_TEST_NEARER 5.0F

void glare_flares_draw(GlareDraw *draw);
void glare_report_read(unsigned int index);
void glare_test_draw(GlareTest *test);
void glare_test_begin(GlareTest *test);
void glare_test_states_off(void);
void glare_test_end(GlareTest *test);
void glare_report_mark_passed(unsigned int index);

GlareBounds glare_default_bounds = {
#include "stage/piece/glare/glare_default_bounds.inc"
};

GlareDraw glare_draws[GLARE_DRAWS];

GlareTest glare_tests[GLARE_TESTS];

// by report, 1 from when the chip passes the test's end until
// glare_report_read takes its count. a test is queued only while it is 0
unsigned int glare_reports_passed[GLARE_REPORTS];

// by report, the chip's last count, or 0 once its glare is out of view
unsigned int glare_report_values[GLARE_REPORTS];

// the frame, a system_state.frame_count, that the two counts below are for
int glare_frame = 0;

unsigned int glare_tests_used = 0;

unsigned int glare_draws_used = 0;

static inline GlareTest *glare_test_take(void)
{
    if (glare_tests_used >= GLARE_TESTS) {
        return 0;
    }
    return &glare_tests[glare_tests_used++];
}

static inline GlareDraw *glare_draw_take(void)
{
    if (glare_draws_used >= GLARE_DRAWS) {
        return 0;
    }
    return &glare_draws[glare_draws_used++];
}

static inline void glare_reports_read(const Glare *glare)
{
    if (glare_reports_passed[glare->reports[0]] == 1) {
        glare_report_read(glare->reports[0]);
    }
    if (glare_reports_passed[glare->reports[1]] == 1) {
        glare_report_read(glare->reports[1]);
    }
}

void piece_glare_start(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
    piece->glare = ngb::bind_glare((Pack *)map_file, piece->data);
#endif
    Glare *glare = piece->glare;
    piece->kind = PIECE_GLARE;
    if (!glare->relocated) {
#ifndef NGB_ARM64
        glare->flares = (GlareFlare *)((char *)glare->flares + map_file_base());
        if (glare->bounds) {
            glare->bounds = (const GlareBounds *)((const char *)glare->bounds +
                                                  map_file_base());
        }
#endif
        glare->relocated = 1;
    }
    piece->shown = 0;
    glare_report_values[glare->reports[0]] = 0;
    glare_report_values[glare->reports[1]] = 0;
    piece_glare_step(stage, stage_index, index);
}

#define GLARE_ORDER 1 // the DrawKey.order of its tests and draws

void piece_glare_step(Stage *stage, int stage_index, int index)
{
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    Glare *glare = piece->glare;
    const GlareBounds *bounds;
    if (!glare->bounds) {
        bounds = &glare_default_bounds;
    } else {
        bounds = glare->bounds;
    }
    glare_reports_read(glare);
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_copy_inline(&matrix_current, &matrix_base);
    matrix_product(&matrix_current, &matrix_current, &camera_matrices.view);
    matrix_product(&matrix_current, &matrix_current,
                   &camera_matrices.plain_projection);
    Vector point;
    matrix_transform_point(&matrix_current, &point.x, &piece->position.x);
    if (point.z <= 0.0F) {
        point.w = -1.0F;
    } else {
        float x = point.x / point.z;
        float y = point.y / point.z;
        if (x < -bounds->x || x > bounds->x || y < -bounds->y ||
            y > bounds->y) {
            point.w = -1.0F;
        } else {
            if (x < 0.0F) {
                x = -x;
            }
            float across = 1.0F - x / bounds->x;
            if (y < 0.0F) {
                y = -y;
            }
            float up = 1.0F - y / bounds->y;
            point.w = across < up ? across : up;
            if (point.w > bounds->most) {
                point.w = bounds->most;
            }
        }
    }
    if (point.w <= 0.0F) {
        glare_report_values[glare->reports[0]] = 0;
        glare_report_values[glare->reports[1]] = 0;
    } else {
        Vector *position = &piece->position;
        // @hack redundant: the next copy of matrix_base overwrites the restored
        // matrix before use
        matrix_copy_inline(&matrix_current, &saved);
        if (glare_frame != system_state.frame_count) {
            glare_tests_used = 0;
            glare_draws_used = 0;
            glare_frame = system_state.frame_count;
        }
        Vector nearer;
        nearer.x = camera.position.x - position->x;
        nearer.y = camera.position.y - position->y;
        nearer.z = camera.position.z - position->z;
        vector_set_length(&nearer, &nearer, GLARE_TEST_NEARER);
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_translate_xyz(nearer.x, nearer.y, nearer.z);
        matrix_translate(&position->x);
        matrix_rotate_y(camera.angle_y);
        matrix_rotate_x(-camera.angle_x);
        matrix_scale(glare->scale, glare->scale, 1.0F);
        DrawItem item;
        if (glare_reports_passed[glare->reports[0]] == 0) {
            // @bug memory: glare_test_take and the takes below return null when
            // they run out of entries for the frame. the caller writes through
            // each result without checking for null
            GlareTest *test = glare_test_take();
            test->mesh =
                model_file_mesh(stage->model->file, stage->pieces[index].mesh);
            test->report = glare->reports[0];
            matrix_copy_inline(&test->matrix, &matrix_current);
            item.argument = (DrawArgument)test;
            item.function = DRAW_CALLBACK(glare_test_draw);
            item.key.order = GLARE_ORDER;
            draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FIRST);
        }
        if (glare_reports_passed[glare->reports[1]] == 0) {
            GlareTest *test = glare_test_take();
            test->mesh =
                model_file_mesh(stage->model->file, stage->pieces[index].mesh);
            test->report = glare->reports[1];
            matrix_copy_inline(&test->matrix, &matrix_current);
            item.argument = (DrawArgument)test;
            item.function = DRAW_CALLBACK(glare_test_draw);
            item.key.order = GLARE_ORDER;
            draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
        }
        GlareDraw *draw = glare_draw_take();
        vector_copy(&draw->point, &point);
        draw->stage = stage;
        draw->stage_index = stage_index;
        draw->index = index;
        item.argument = (DrawArgument)draw;
        item.function = DRAW_CALLBACK(glare_flares_draw);
        item.key.order = GLARE_ORDER;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_LAST);
    }
    matrix_copy_inline(&matrix_current, &saved);
}

// place flares along the line between two points measured from the eye.
// place = FLARE_TOWARD_GLARE is toward the light and place = FLARE_AHEAD
// is straight ahead. interpolate linearly between them
#define FLARE_TOWARD_GLARE 0.4F
#define FLARE_START 0.3F // the place that others are worked out from
#define FLARE_AHEAD ((FLARE_TOWARD_GLARE + FLARE_START) / 2.0F)

// opacity rises from zero at FLARE_HIDDEN to full at FLARE_HIDDEN + FLARE_FADE
// as more of the mesh comes into view
#define FLARE_HIDDEN 0.25F
#define FLARE_FADE 0.35F

// draw the flares, facing the camera
void glare_flares_draw(GlareDraw *draw)
{
    Stage *stage = draw->stage;
    StagePiece *piece = &stage->pieces[draw->index];
    Glare *glare = piece->glare;
    GlareFlare *flare = glare->flares;
    if (!piece->used) {
        return;
    }
    glare_reports_read(glare);
    Vector way;
    Vector span;
    Vector start;
    Vector per_place;
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    Vector eye;
    eye.x = camera.position.x;
    eye.y = camera.position.y;
    eye.z = camera.position.z;
    eye.w = 0.0F;
    matrix_copy_inline(&matrix_current, &matrix_base);
    matrix_rotate_y(camera.angle_y);
    matrix_rotate_x(-camera.angle_x);
    __declspec(align(16)) Matrix turn;
    matrix_copy_inline(&turn, &matrix_current);
    Vector ahead;
    vector_subtract(&ahead, &camera.target, &camera.position);
    ahead.w = 0.0F;
    vector_normalize(&ahead, &ahead);
    float distance = vector_distance(&eye, &piece->position);
    if (distance != 0.0F) {
        vector_subtract(&way, &piece->position, &eye);
        vector_scale(&way, &way, FLARE_TOWARD_GLARE / distance);
        Vector near;
        vector_add(&near, &way, &eye);
        vector_scale(&ahead, &ahead, FLARE_AHEAD);
        vector_add(&way, &ahead, &eye);
        vector_subtract(&span, &way, &near);
        vector_scale(&span, &span, 2.0F);
        vector_add(&start, &span, &near);
        vector_subtract(&per_place, &near, &start);
        vector_scale(&per_place, &per_place,
                     1.0F / (FLARE_TOWARD_GLARE - FLARE_START));
        // @bug logic: matrix_current is left as turn. saved isn't put back
        if (!glare_report_values[glare->reports[0]]) {
            return;
        }
        float shown = ((float)glare_report_values[glare->reports[1]] /
                           (float)glare_report_values[glare->reports[0]] -
                       FLARE_HIDDEN) *
                      (1.0F / FLARE_FADE);
        // @hack spelling: shown clamped by !(shown > 0.0F) and !(shown < 1.0F),
        // not shown <= 0.0F and shown >= 1.0F
        if (!(shown > 0.0F)) {
            shown = 0.0F;
        } else if (!(shown < 1.0F)) {
            shown = 1.0F;
        }
        for (; flare->mesh != FLARE_END; flare++) {
            Vector at;
            vector_copy3(&at, &per_place);
            vector_scale(&at, &at, flare->place - FLARE_START);
            vector_add(&at, &at, &start);
            float alpha =
                world_paused
                    ? (flare->alpha - (flare->spread * 0.5F)) * draw->point.w
                    : (flare->alpha - flare->spread * RANDOM_FRACTION()) *
                          draw->point.w;
            alpha *= shown;
            matrix_copy_inline(&matrix_current, &matrix_base);
            matrix_translate(&at.x);
            matrix_product(&matrix_current, &turn, &matrix_current);
            matrix_scale(flare->width, flare->height, 1.0F);
            Mesh *mesh = model_file_mesh(stage->model->file, flare->mesh);
            // @bug memory: where matrix_pool is spent, matrix_pool_add gives
            // null, and mesh_draw hands it to SetTransform, which reads
            // through it
            mesh_draw(mesh, matrix_pool_add(&matrix_current), 0, alpha);
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

// return 1 until the GPU writes the pixel count. insert a fence if none has
// followed the test yet. once ready, store the count in *value and return 0
static inline int glare_report_pending(unsigned int index, unsigned int *value)
{
    D3DDevice *device = D3D__pDevice;
    VisibilityReport *report =
        &device->reports[index / VISIBILITY_PAGE][index % VISIBILITY_PAGE];
    if (report->status == REPORT_UNWRITTEN) {
        if (report->time == device->time) {
            fence_insert(0);
        }
        return 1;
    }
    *value = report->value;
    return 0;
}

// take a report's count if it is written, so its test may be queued again
void glare_report_read(unsigned int index)
{
    unsigned int value;
    if (!glare_report_pending(index, &value)) {
        glare_report_values[index] = value;
        glare_reports_passed[index] = 0;
    }
}

// draw the test's mesh, unseen, with the chip's count begun and ended around
// it. nothing is drawn once the frame's pools are spent
void glare_test_draw(GlareTest *test)
{
    PassStates *list = 0;
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: the pool check covers one of three commands. one or two
    // remaining slots let the writes spill into PassStates
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    STATE_COMMAND_PUSH(states->before, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(glare_test_begin),
                       (StateWord)test);
    command++;
    STATE_COMMAND_PUSH(
        states->draw, command, STATE_CALL_WITH_MATERIAL, STATE_STAGE_MATERIAL,
        (StateWord)STATE_MATERIAL_CALLBACK(glare_test_states_off),
        (StateWord)test);
    command++;
    STATE_COMMAND_PUSH(states->after, command, STATE_CALL, STATE_STAGE_NONE,
                       (StateWord)STATE_CALLBACK(glare_test_end),
                       (StateWord)test);
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
    if (state_command_count >= STATE_COMMANDS) {
        return;
    }
    mesh_draw(test->mesh, &test->matrix, list, 1.0F);
}

void glare_test_begin(GlareTest *test)
{
    D3DDevice_BeginVisibilityTest();
    test->color_write = state_cache.render_states[D3DRS_COLORWRITEENABLE];
}

// keep the test's mesh out of the colour, the depth and the stencil
void glare_test_states_off(void)
{
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, FALSE);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, FALSE);
}

void glare_test_end(GlareTest *test)
{
    // @bug memory: the callback is queued even if the report page allocation
    // fails. glare_report_read then dereferences null
    D3DDevice_EndVisibilityTest(test->report);
    D3DDevice_InsertCallback(glare_report_mark_passed, test->report);
    render_state_set_cached_inline(D3DRS_COLORWRITEENABLE, test->color_write);
}

// the chip's callback as it passes the end of a report's test
void glare_report_mark_passed(unsigned int index)
{
    glare_reports_passed[index] = 1;
}
