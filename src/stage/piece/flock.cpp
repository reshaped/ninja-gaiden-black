// flocks circle a ring. sways circle rings that rock

#include <math.h>
#include <stdlib.h>
#include "camera/view.h"
#include "game/play.h"
#include "game/world.h"
#include "lighting/fog.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "render/mesh_queue.h"
#include "scene/scene.h"
#include "sound/play.h"
#include "stage/piece.h"
#include "stage/piece/flock.h"
#include "stage/piece/motion.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "stage/piece/flock/values.inc"

#define FLOCK_MEMBERS 75 // of all the flocks together
#define SWAYS 14 // of all the sets together

struct FlockMember {
    int angle; // its place on the ring
    float distance_fraction; // where it lies from the flock's near to far
    float height_fraction; // where it lies from the flock's low to high
    float speed_factor; // its own scale of its speed, from 0.5 to 1.5
    unsigned int frame; // of FlockState.meshes
    float bob_height;
    int bob_angle;
    int bob_step; // added to bob_angle each step
};

// one of a set's meshes, which goes round a ring. its angles are in radians
struct Sway {
    // the ring's turns about x, y and z. it rocks about x and z on two waves
    float angles[4];
    float scale; // the ring's stretch along x
    float distance; // the ring's radius
    float angle; // its place on the ring
    float turn; // added to angle each step
    unsigned int frame; // of SwayState.meshes
    int phase_x; // how far each wave is ahead of SwayState.time
    int phase_z;
    int period; // of both waves, in steps
};

// a set of sways' settings, read at the start and by every step and draw.
// angles in radians
struct SwaySettings {
    // the set is drawn while this is in view, or always where w is 0
    Vector sphere;
    int started;
    unsigned int count; // of its sways, from first
    unsigned int first;
    // the piece whose wobble turns the whole set, by the scales. it is an
    // offset in the map file's data until started is set
    WobbleState *wobbler;
    float scale_x;
    float scale_y;
    float scale_z;
    char pad_2c[4];
    float amplitude_x; // the most a ring rocks about x
    char pad_34[4];
    float amplitude_z; // the most a ring rocks about z
    char pad_3c[4];
    // random ranges for each sway. alternate the signs of distance and turn
    float scale_range[2];
    float distance_range[2];
    float turn_range[2];
};

// a PIECE_SWAY piece's data. settings and meshes are offsets in the map file's
// data until started is set, and addresses after
struct SwayState {
    int started;
    SwaySettings *settings;
    unsigned int frames; // of meshes
    int *meshes; // a mesh of the stage's model for each frame of a sway
    int fog; // the fog they draw in, in the map's fog file
    int time; // the steps the waves are at
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<SwaySettings, 1> sway_settings_record = {
    88, {{28, offsetof(SwaySettings, wobbler), 144}}};
extern constexpr ngb::PackedRecord<SwayState, 2> sway_state_record = {
    24,
    {{4, offsetof(SwayState, settings), 88},
     {12, offsetof(SwayState, meshes), 4, 8}}};
#endif

void flock_fill(Stage *stage, int index);
void flock_step(Stage *stage, int index);
void flock_draw(Stage *stage, int index);
void sways_start(SwayState *state);
void sways_step(SwayState *state);
void sways_draw(Model *model, SwayState *state);
void sway_point(float *to, const Sway *sway);

// wait flock_call_wait_least plus a random number below flock_call_wait_spread
unsigned int flock_call_wait_least = FLOCK_CALL_WAIT_LEAST_INITIAL;

unsigned int flock_call_wait_spread = FLOCK_CALL_WAIT_SPREAD_INITIAL;

unsigned int flock_calls = FLOCK_CALLS_INITIAL; // the calls it picks among

Vector flock_centre; // of the flock filled last

FlockMember flock_members[FLOCK_MEMBERS];

Sway sways[SWAYS];

#define FLOCK_NEAR 20.0F

// flock_centre, brought to within FLOCK_NEAR of the camera. nothing reads it
Vector flock_near_point;

void piece_flock_start(Stage *stage, int stage_index, int index)
{
    if (stage->pieces[index].used) {
        piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
        stage->pieces[index].flock =
            ngb::bind_flock((Pack *)map_file, stage->pieces[index].data);
#endif
        FlockState *state = stage->pieces[index].flock;
        stage->pieces[index].kind = PIECE_FLOCK;
        stage->pieces[index].shown = 0;
        if (!state->started) {
#ifndef NGB_ARM64
            state->flock = (Flock *)((char *)state->flock + map_file_base());
            state->meshes = (int *)((char *)state->meshes + map_file_base());
#endif
            state->started = 1;
            Flock *flock = state->flock;
            if (!flock->started) {
                flock_fill(stage, index);
                flock->started = 1;
                flock->wait =
                    rand() % flock_call_wait_spread + flock_call_wait_least;
                piece_flock_step(stage, stage_index, index);
            }
        }
    }
}

#define FLOCK_BOB_STEP_END (ANGLE_TURN / 360) // a bob_step is below this

// randomize the flock and cap its size at the available member count
void flock_fill(Stage *stage, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    FlockState *state = stage->pieces[index].flock;
    Flock *flock = state->flock;
    if (flock->first > FLOCK_MEMBERS) {
        flock->first = FLOCK_MEMBERS;
    }
    if (flock->count + flock->first > FLOCK_MEMBERS) {
        flock->count = FLOCK_MEMBERS - flock->first;
    }
    RandomTables tables;
    model_file_random_tables(&tables, stage->model->file);
    if (flock->random) {
        flock->int_index = rand() & tables.ints_mask;
        flock->float_index = rand() & tables.floats_mask;
    }
    FlockMember *member = &flock_members[flock->first];
    if (tables.ints && tables.floats) {
        for (unsigned int i = 0; i < flock->count; i++, member++) {
            member->frame = i % state->frames;
            flock->float_index = (flock->float_index + 1) & tables.floats_mask;
            member->distance_fraction = tables.floats[flock->float_index];
            flock->float_index = (flock->float_index + 1) & tables.floats_mask;
            member->height_fraction = tables.floats[flock->float_index];
            member->speed_factor = random_fraction() + 0.5F;
            flock->int_index = (flock->int_index + 1) & tables.ints_mask;
            member->angle =
                (tables.ints[flock->int_index] * 2) & (ANGLE_TURN - 1);
            member->bob_height = random_fraction();
            member->bob_angle = (rand() * 2) & (ANGLE_TURN - 1);
            member->bob_step = rand() % FLOCK_BOB_STEP_END;
        }
    } else {
        for (unsigned int i = 0; i < flock->count; i++, member++) {
            member->frame = i % state->frames;
            member->distance_fraction = random_fraction();
            member->height_fraction = random_fraction();
            member->speed_factor = random_fraction() + 0.5F;
            member->angle = (rand() * 2) & (ANGLE_TURN - 1);
            member->bob_height = random_fraction();
            member->bob_angle = (rand() * 2) & (ANGLE_TURN - 1);
            member->bob_step = rand() % FLOCK_BOB_STEP_END;
        }
    }
    flock_near_point = flock_centre = flock->sphere;
    {
        float eye_x = camera.position.x;
        float eye_y = camera.position.y;
        float eye_z = camera.position.z;
        Vector away;
        away.x = flock_centre.x - eye_x;
        away.y = flock_centre.y - eye_y;
        away.z = flock_centre.z - eye_z;
        if (sqrt(vector_dot_inline(&away, &away)) > FLOCK_NEAR) {
            flock_near_point.x -= eye_x;
            flock_near_point.y -= eye_y;
            flock_near_point.z -= eye_z;
            vector_set_length(&flock_near_point, &flock_near_point, FLOCK_NEAR);
            flock_near_point.x += eye_x;
            flock_near_point.y += eye_y;
            flock_near_point.z += eye_z;
        }
    }
}

void piece_flock_step(Stage *stage, int stage_index, int index)
{
    if (stage->pieces[index].used) {
        flock_step(stage, index);
        flock_draw(stage, index);
    }
}

#define FLOCK_CALL_1 (SOUND_BANK_MAP | SOUND_KEPT | 1)
#define FLOCK_CALL_2 (SOUND_BANK_MAP | SOUND_KEPT | 2)
#define FLOCK_CALL_3 (SOUND_BANK_MAP | SOUND_KEPT | 3)

void flock_step(Stage *stage, int index)
{
    if (!stage->pieces[index].used || world_paused) {
        return;
    }
    FlockState *state = stage->pieces[index].flock;
    Flock *flock = state->flock;
    FlockMember *member = &flock_members[flock->first];
    for (unsigned int i = 0; i < flock->count; i++, member++) {
        member->frame++;
        member->frame %= state->frames;
        float wave = (cos(angle_radians(member->angle * 2)) + 1.0F) * 0.5F;
        member->angle = (int)((wave * flock->speed_wave + flock->speed) *
                                  member->speed_factor * flock->speed_scale +
                              member->angle);
        member->bob_angle += member->bob_step;
    }
    if (scene_current == SCENE_NONE || scene_as_in_play == 1) {
        if (flock->sounding && --flock->wait == 0) {
            switch (rand() % flock_calls) {
            case 0:
                channels_stop(FLOCK_CALL_1);
                bank_sound_start_at(FLOCK_CALL_1, SOUND_NO_UNIT, 0,
                                    &flock->sphere);
                break;
            case 1:
                channels_stop(FLOCK_CALL_2);
                bank_sound_start_at(FLOCK_CALL_2, SOUND_NO_UNIT, 0,
                                    &flock->sphere);
                break;
            case 2:
                channels_stop(FLOCK_CALL_3);
                bank_sound_start_at(FLOCK_CALL_3, SOUND_NO_UNIT, 0,
                                    &flock->sphere);
                break;
            }
            flock->wait =
                rand() % flock_call_wait_spread + flock_call_wait_least;
        }
    }
}

void flock_draw(Stage *stage, int index)
{
    __declspec(align(16)) Matrix placed;
    if (!stage->pieces[index].used) {
        return;
    }
    FlockState *state = stage->pieces[index].flock;
    Flock *flock = state->flock;
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_copy_inline(&matrix_current, &matrix_base);
    // @hack redundant: sphere_visible given &depth, which nothing reads, not a
    // null pointer
    float depth;
    if (!sphere_visible(&matrix_current, &flock->sphere, &depth)) {
        // @bug logic: matrix_base stays current, as saved is not put back
        return;
    }
    Model *model = stage->model;
    FlockMember *member = &flock_members[flock->first];
    Vector at;
#ifdef NGB_ARM64
    // the xbox value is unknown. the turn makes the same of any finite one
    at.y = 0.0F;
#endif
    Vector next;
    for (unsigned int i = 0; i < flock->count; i++, member++) {
        float distance =
            (flock->far - flock->near) * member->distance_fraction +
            flock->near;
        int angle = member->angle & (ANGLE_TURN - 1);
        at.x = sin(angle_radians(angle)) * distance;
        at.z = cos(angle_radians(angle)) * distance;
        at.z *= flock->squash;
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_rotate_y(flock->turn);
        // @bug uninitialized: at.y is unset for the first member. for any other
        // it still holds the height of the member before. the turn scales it
        // by 0, so it shows only as a NaN or an infinity
        point_transform_inline(&at.x, &at.x, &matrix_current);
        float height =
            (flock->high - flock->low) * member->height_fraction +
            sinf(angle_radians(member->bob_angle & (ANGLE_TURN - 1))) *
                member->bob_height +
            flock->low;
        at.y = height;
        at.x += flock->sphere.x;
        at.z += flock->sphere.z;
        // @hack redundant: at's w made 1, which nothing reads
        at.w = 1.0F;
        // face the next position
        int ahead =
            (int)(((((cos(angle_radians(member->angle * 2)) + 1.0F) * 0.5F) *
                        flock->speed_wave +
                    flock->speed) *
                   member->speed_factor * flock->speed_scale) +
                  member->angle) &
            (ANGLE_TURN - 1);
        next.x = sin(angle_radians(ahead)) * distance;
        next.z = cos(angle_radians(ahead)) * distance;
        next.z *= flock->squash;
        next.y = height;
        point_transform_inline(&next.x, &next.x, &matrix_current);
        next.x += flock->sphere.x;
        next.z += flock->sphere.z;
        float step_x = next.x - at.x;
        float step_z_negated = at.z - next.z;
        matrix_copy_inline(&placed, &matrix_base);
        float yaw = atan2(step_z_negated, step_x);
        placed.m[12] = at.x;
        placed.m[13] = at.y;
        placed.m[14] = at.z;
        matrix_rotate_y_angle_in(&placed, ANGLE_TURN / 4 -
                                              (int)(yaw * -RADIANS_TO_ANGLE));
        mesh_queue(model, 0, state->meshes[member->frame], &placed, 1.0F,
                   DRAW_GROUP_FRAME);
    }
    {
        Vector centre = flock_centre;
        float eye_x = camera.position.x;
        float eye_y = camera.position.y;
        float eye_z = camera.position.z;
        Vector to;
        to.x = centre.x - eye_x;
        to.y = centre.y - eye_y;
        to.z = centre.z - eye_z;
        if (sqrt(vector_dot_inline(&to, &to)) > FLOCK_NEAR) {
            centre.x -= eye_x;
            centre.y -= eye_y;
            centre.z -= eye_z;
            vector_set_length(&centre, &centre, FLOCK_NEAR);
            centre.x += eye_x;
            centre.y += eye_y;
            centre.z += eye_z;
            flock_near_point = centre;
        } else {
            flock_near_point = flock_centre;
        }
    }
    matrix_copy_inline(&matrix_current, &saved);
}

void piece_sway_start(Stage *stage, int stage_index, int index)
{
    if (stage->pieces[index].used) {
        piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
        stage->pieces[index].sway = ngb::bind_record<sway_state_record>(
            (Pack *)map_file, stage->pieces[index].data);
#endif
        SwayState *state = stage->pieces[index].sway;
        stage->pieces[index].kind = PIECE_SWAY;
        stage->pieces[index].shown = 0;
        if (!state->started) {
            state->settings =
                (SwaySettings *)((char *)state->settings + map_file_base());
            state->meshes = (int *)((char *)state->meshes + map_file_base());
#ifdef NGB_ARM64
            state->settings = ngb::bind_record<sway_settings_record>(
                (Pack *)map_file, state->settings);
#endif
            state->started = 1;
            SwaySettings *settings = state->settings;
            if (!settings->started) {
                if (settings->wobbler) {
                    settings->wobbler =
                        (WobbleState *)((char *)settings->wobbler +
                                        map_file_base());
#ifdef NGB_ARM64
                    settings->wobbler = ngb::bind_record<wobble_state_record>(
                        (Pack *)map_file, settings->wobbler);
#endif
                }
                settings->started = 1;
                sways_start(state);
                piece_sway_step(stage, stage_index, index);
            }
        }
    }
}

#define SWAY_PERIOD 1800

// randomize the sways and cap the set at the available count
void sways_start(SwayState *state)
{
    SwaySettings *settings = state->settings;
    if (settings->first > SWAYS) {
        settings->first = SWAYS;
    }
    if (settings->count + settings->first > SWAYS) {
        settings->count = SWAYS - settings->first;
    }
    Sway *sway = &sways[settings->first];
    for (unsigned int i = 0; i < settings->count; i++, sway++) {
        float sign = i % 2 == 0 ? 1.0F : -1.0F;
        sway->angles[0] =
            RANDOM_RANGE(-settings->amplitude_x, settings->amplitude_x);
        sway->angles[1] =
            (float)i / (float)settings->count * QUARTER_TURN_RADIANS;
        sway->angles[2] =
            RANDOM_RANGE(-settings->amplitude_z, settings->amplitude_z);
        sway->scale =
            RANDOM_RANGE(settings->scale_range[0], settings->scale_range[1]);
        sway->distance = RANDOM_RANGE(settings->distance_range[0],
                                      settings->distance_range[1]) *
                         sign;
        sway->angle = (float)i / (float)settings->count * QUARTER_TURN_RADIANS;
        sway->turn =
            RANDOM_RANGE(settings->turn_range[0], settings->turn_range[1]) *
            sign;
        // @bug arithmetic: a state of one frame divides by 0 here, and no sway
        // starts at a state's last frame
        sway->frame = rand() % (state->frames - 1);
        sway->phase_x = rand();
        sway->phase_z = rand();
        sway->period = SWAY_PERIOD;
    }
    state->time = 0;
}

void piece_sway_step(Stage *stage, int stage_index, int index)
{
    if (stage->pieces[index].used) {
        SwayState *state = stage->pieces[index].sway;
        if (!world_paused) {
            sways_step(state);
        }
        if (scene_current != SCENE_HELL_AYANE) {
            sways_draw(stage->model, state);
        }
    }
}

void sways_step(SwayState *state)
{
    SwaySettings *settings = state->settings;
    Sway *sway = &sways[settings->first];
    for (unsigned int i = 0; i < settings->count; i++, sway++) {
        sway->frame++;
        sway->frame %= state->frames;
        sway->angle += sway->turn;
        // @hack spelling: sin of each angle cast to double, not sinf
        float wave_x = sin((double)((float)(sway->phase_x + state->time) /
                                    (float)sway->period * TURN_RADIANS));
        float wave_z = sin((double)((float)(sway->phase_z + state->time) /
                                    (float)sway->period * TURN_RADIANS));
        sway->angles[0] = wave_x * settings->amplitude_x;
        sway->angles[2] = wave_z * settings->amplitude_z;
    }
    state->time++;
}

void sways_draw(Model *model, SwayState *state)
{
    SwaySettings *settings = state->settings;
    if (settings->sphere.w > 0.0F &&
        !camera_sphere_visible(&settings->sphere)) {
        return;
    }
    matrix_stack_push();
    Sway *sway = &sways[settings->first];
    PassStates *list = 0;
    stage_fog_queue(&list, state->fog);
    for (unsigned int i = 0; i < settings->count; i++, sway++) {
        __declspec(align(16)) Matrix matrix;
        matrix_copy_inline(&matrix, &matrix_base);
        sway_point(&matrix.m[12], sway);
        matrix_stack_push();
        matrix_copy_inline(&matrix_current, &matrix_base);
        matrix_rotate_y_radians(sway->angles[1]);
        matrix_rotate_x_radians(sway->angles[0]);
        matrix_rotate_z_radians(sway->angles[2]);
        matrix_rotate_y_radians(sway->angle);
        matrix_copy_rotation(matrix.m, matrix_current.m);
        matrix_stack_pop();
        matrix_copy_inline(&matrix_current, &matrix_base);
        // @bug memory: wobbler goes untested here. piece_sway_start leaves a
        // missing one null
        matrix_rotate_z_radians(settings->wobbler->wobble->turns[2] *
                                settings->scale_z);
        matrix_rotate_x_radians(settings->wobbler->wobble->turns[0] *
                                settings->scale_x);
        matrix_rotate_y_radians(settings->wobbler->wobble->turns[1] *
                                settings->scale_y);
        matrix_product(&matrix_current, &matrix, &matrix_current);
        mesh_queue(model, list, state->meshes[sway->frame], &matrix_current,
                   1.0F, DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

void sway_point(float *to, const Sway *sway)
{
    matrix_push_base();
    matrix_rotate_y_radians(sway->angles[1]);
    matrix_rotate_x_radians(sway->angles[0]);
    matrix_rotate_z_radians(sway->angles[2]);
    matrix_scale(sway->scale, 1.0F, 1.0F);
    matrix_rotate_y_radians(sway->angle);
    matrix_translate_xyz(-sway->distance, 0.0F, 0.0F);
    matrix_transform_point(&matrix_current, to, &vector_zero.x);
    matrix_pop(1);
}
