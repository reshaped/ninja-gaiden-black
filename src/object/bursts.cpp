// each object file stores the emitters, sparks and spark vertices. the flashes,
// billboards and glare are shared. sparks draw late, so if two objects queue
// bursts in one frame both draw the last object's sparks

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "contact/contact.h"
#include "d3d8/device.h"
#include "file/pack.h"
#include "game/frame.h"
#include "game/play.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/model.h"
#include "object/feature.h"
#include "object/hit_zones.h"
#include "object/part.h"
#include "object/state.h"
#include "render/draw_queue.h"
#include "render/mesh_pass.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "system/main.h"
#include "unit/unit.h"
#include "object/bursts/values.inc"

#define SPARKS 0x800
#define SPARK_LAYERS 6
#define FLASHES 20
#define GLARE FLASHES // extra slot after the flashes
#define BILLBOARDS 200
#define BURST_SOUNDS 7
#define PLAIN_KINDS 4
#define SPLITTING_KINDS 2
#define SPARKS_SECTION 4
#define SPARK_VERTICES_SECTION 5
#define FLASH_MESH 14
#define BILLBOARD_MESH 9
#define WHITE 0xffffff
// spark kinds are texture indices in the object's model
#define PLAIN_KIND_0 0x39
#define PLAIN_KIND_1 0x3a
#define PLAIN_KIND_2 0x3b
#define PLAIN_KIND_3 0x3c
#define SPLITTING_KIND_0 0x36
#define SPLITTING_KIND_1 0x37

// a run of points in section 1 of the object's file
struct BurstRun {
    unsigned int count;
    int offset; // first point relative to the section start
};

// an active point bursts less often as its timer runs down
struct BurstPoint {
    float point[3]; // in the object's space
    float scatter; // side length of the emission cube
    float angles[3]; // local rotation in degrees, applied y, x, z
    float spread; // maximum deviation from local y in degrees
    unsigned int time; // steps until bursts are rarest. they go on at 0
    int started;
    float speed; // initial spark speed varies by 50% either way
    float spark_count; // sparks per burst, varying by 50% either way
    int fading; // 1 once started in FADING_MOVE
    int fade_steps; // steps with fading set. it fades from burst_fade_start
    int started_all; // 1 once bursts_feature_start_all has started it
    char pad_3c[4];
    // world position at the last reset, used for sound playback
    Vector placed;
};

struct Spark {
    float position[3];
    float velocity[3]; // each step adds it, times frame_step, to position
    char pad_18[4];
    unsigned int life; // the steps left, 0 for a free spark
    float size; // the side of its quad
    int color; // always WHITE
    float alpha; // 0 to 1
    float spin; // added to angle each step
    float angle; // about the view's z, in radians
    int kind; // its texture, and so the layer that draws it
    int splits; // 1 for a spark that ends by splitting into others
    char pad_3c[4];
};

// a corner of a spark's quad
struct SparkVertex {
    float position[3];
    unsigned int color;
    float u;
    float v;
};

// one draw layer per spark kind
struct SparkLayer {
    unsigned int count; // number of sparks to scan
    int kind;
    D3DTexture *texture; // texture bound when queuing this layer
};

// pick each parameter between low and high, or between low and low + range
struct BillboardKind {
    // billboard count per step
    float count_low;
    float count_range;
    float speed_low;
    float speed_high;
    float spread; // maximum deviation from local y in radians
    // local x and z offsets use either sign. y starts between zero and scatter
    float scatter;
    float keep; // fraction of velocity retained per step
    float rise; // vertical acceleration
    unsigned int life_low; // in steps
    unsigned int life_high;
    unsigned int fade_in; // fade-in duration in steps
    unsigned int fade_out; // fade-out duration in steps
    float spin; // maximum initial spin in either direction
    float spin_keep; // fraction of spin retained per step
    float alpha; // between its fades
    float scale_start_low;
    float scale_start_high;
    float scale_end_low;
    float scale_end_high;
};

struct Billboard {
    float position[4];
    Vector velocity;
    unsigned int time; // its age, in steps
    unsigned int life; // in steps
    float angle; // about the view's z, in radians
    float spin; // added to angle each step
    float scale_start;
    float scale_end; // scale at life_high for this kind
    int used;
    BillboardKind *kind;
};

// a flash, or the glare, shown while its time lasts
struct Flash {
    float position[3];
    char pad_c[4];
    unsigned int time; // the steps left
    unsigned int life; // the steps it started with
    float size; // the mesh's scale. nothing reads the glare's
    float angle; // about the view's z, in radians
    float alpha; // as it starts. it falls to 0 over its life
    char pad_24[0xc];
};

void burst_point_step(BurstPoint *point, float spark_count, float size,
                      int unit);
void sparks_step(void);
void spark_layer_draw(SparkLayer *layer);
unsigned int spark_layer_fill_quads(SparkLayer *layer);
void sparks_emit(BurstPoint *point, const float *position, float spark_count,
                 float size);
void spark_quads_draw(D3DTexture *texture, unsigned int count, void *vertices);
void flash_start(const float *position);
void flashes_count_down(void);
void flashes_queue(Model *model);
void billboard_start(Billboard *billboard, BillboardKind *kind);
void billboards_queue(Model *model);
void billboards_draw(Billboard *pool, Material *material);
void billboard_place(Billboard *billboard);
void sparks_split(const float *position, const Vector *velocity);
void glare_queue(Model *model);

// @hack type: convert the integer burst_start_time in place of the float
// literal 50.0F
const int burst_start_steps = 50;

// number of sparks scanned per layer
inline int spark_layer_count(void)
{
    return SPARKS;
}

// place the quad corner at texture coordinates u, v using side vectors across
// and up
static inline void spark_corner_set(SparkVertex *vertex, const Spark *spark,
                                    const Vector *across, const Vector *up,
                                    unsigned int color, float u, float v)
{
    float x = u - 0.5F;
    float y = v - 0.5F;
    vertex->position[0] = (up->x * y + spark->position[0]) + across->x * x;
    vertex->position[1] = (up->y * y + spark->position[1]) + across->y * x;
    vertex->position[2] = (up->z * y + spark->position[2]) + across->z * x;
    vertex->color = color;
    vertex->u = u;
    vertex->v = v;
}

extern const int spark_kinds_plain[PLAIN_KINDS] = {
#include "object/bursts/spark_kinds_plain.inc"
};

// equal to SPLIT_COUNT, SPLIT_SPEED and SPLIT_LIFE. nothing reads them
extern const float unread_split_factors[3] = {
#include "object/bursts/unread_split_factors.inc"
};

extern const int spark_kinds_splitting[SPLITTING_KINDS] = {
#include "object/bursts/spark_kinds_splitting.inc"
};

// eleven floats nothing in the game reads
extern const float unread_burst_factors[11] = {
#include "object/bursts/unread_burst_factors.inc"
};

extern const int burst_sounds[BURST_SOUNDS] = {
#include "object/bursts/burst_sounds.inc"
};

// wait burst_fade_start steps before reducing spark count and size. both reach
// zero over the next burst_fade_span steps
unsigned int burst_fade_start = BURST_FADE_START_INITIAL;
unsigned int burst_fade_span = BURST_FADE_SPAN_INITIAL;

// the kinds of billboard a point starts: on its first step, by how it was
// started, and on every step after
BillboardKind billboard_kind_ongoing = {
#include "object/bursts/billboard_kind_ongoing.inc"
};

BillboardKind billboard_kind_started_first = {
#include "object/bursts/billboard_kind_started_first.inc"
};

BillboardKind billboard_kind_started_all_first = {
#include "object/bursts/billboard_kind_started_all_first.inc"
};

BillboardKind billboard_kind_fading_first = {
#include "object/bursts/billboard_kind_fading_first.inc"
};

// one burst in this many plays a sound
unsigned int burst_sound_odds = BURST_SOUND_ODDS_INITIAL;

// the steps over which a strike's shade of the screen falls away
unsigned int strike_shade_fall = STRIKE_SHADE_FALL_INITIAL;

// the sparks of the object whose bursts ran last
Spark *sparks;

Billboard billboards[BILLBOARDS];

// room in the same object's file for the quads of one layer
void *spark_vertices;

// @hack type: the glare occupies the last element of flashes rather than a
// separate Flash
Flash flashes[FLASHES + 1];

// the BurstPoint.time a start gives
float burst_start_time = (float)burst_start_steps;

SparkLayer spark_layers[SPARK_LAYERS] = {
    {spark_layer_count(), PLAIN_KIND_0, 0},
    {spark_layer_count(), PLAIN_KIND_1, 0},
    {spark_layer_count(), PLAIN_KIND_2, 0},
    {spark_layer_count(), PLAIN_KIND_3, 0},
    {spark_layer_count(), SPLITTING_KIND_0, 0},
    {spark_layer_count(), SPLITTING_KIND_1, 0},
};

int *bursts_feature_reset(int index, int *feature)
{
    Unit *unit = &units[index];
    if (object_states[units[index].record].move_steps != 0) {
        return feature + FEATURE_WORDS;
    }
    ModelFile *file = unit->file;
    sparks = (Spark *)model_file_section(file, SPARKS_SECTION);
    spark_vertices = model_file_section(file, SPARK_VERTICES_SECTION);
    unsigned int run_count = feature[1];
    int runs_offset = feature[2];
    BurstRun *runs;
    char *section = model_file_section_1(file);
    if (section) {
        runs = (BurstRun *)(section + runs_offset);
    } else {
        runs = WORD_AS_POINTER(BurstRun *, runs_offset);
    }
    for (unsigned int i = 0; i < run_count; i++) {
        ModelFile *run_file = unit->file;
        unsigned int count = runs[i].count;
        int offset = runs[i].offset;
        section = model_file_section_1(run_file);
        BurstPoint *points;
        if (section) {
            points = (BurstPoint *)(section + offset);
        } else {
            points = WORD_AS_POINTER(BurstPoint *, offset);
        }
        for (unsigned int j = 0; j < count; j++) {
            points[j].time = 0;
            points[j].started = 0;
            points[j].fading = 0;
            points[j].fade_steps = 0;
            points[j].started_all = 0;
            matrix_stack_push();
            matrix_load_at(&unit->matrices[0], unit->position);
            matrix_current_transform_point(&points[j].placed.x,
                                           points[j].point);
            matrix_stack_pop();
        }
    }
    // @bug memory: model_file_section returns null for a file without section
    // SPARKS_SECTION, and the loop writes through it
    for (unsigned int i = 0; i < SPARKS; i++) {
        sparks[i].life = 0;
    }
    Flash *flash = flashes;
    for (unsigned int i = 0; i < FLASHES; i++, flash++) {
        flash->time = 0;
    }
    flashes[GLARE].time = 0;
    for (unsigned int i = 0; i < BILLBOARDS; i++) {
        billboards[i].used = 0;
    }
    // a scale of 0 counts the billboards' mesh as in view wherever it stands
    model_file_mesh_sphere_scale(unit->model->file, BILLBOARD_MESH, 0.0F);
    return feature + FEATURE_WORDS;
}

#define SPARK_SIZE 0.05F

int *bursts_feature_step(int index, int *feature)
{
    Unit *unit = &units[index];
    if (world_paused) {
        return feature + FEATURE_WORDS;
    }
    ModelFile *file = unit->file;
    sparks = (Spark *)model_file_section(file, SPARKS_SECTION);
    spark_vertices = model_file_section(file, SPARK_VERTICES_SECTION);
    sparks_step();
    flashes_count_down();
    if (flashes[GLARE].time > 0 && --flashes[GLARE].time == 0) {
        frame_rate_request_60();
    }
    Billboard *billboard = billboards;
    for (int i = 0; i < BILLBOARDS; i++, billboard++) {
        if (!billboard->used) {
            continue;
        }
        if (++billboard->time >= billboard->life) {
            billboard->used = 0;
            continue;
        }
        // @hack spelling: update the position through a pointer and the spin
        // through a reference. billboard->position and billboard->spin name
        // them directly
        float *position = billboard->position;
        position[0] += billboard->velocity.x;
        position[1] += billboard->velocity.y;
        position[2] += billboard->velocity.z;
        BillboardKind *kind = billboard->kind;
        billboard->velocity.y += kind->rise;
        vector_scale(&billboard->velocity, &billboard->velocity, kind->keep);
        float &spin = billboard->spin;
        billboard->angle += spin;
        spin *= kind->spin_keep;
    }
    unsigned int run_count = feature[1];
    int runs_offset = feature[2];
    BurstRun *runs;
    char *section = model_file_section_1(unit->file);
    if (section) {
        runs = (BurstRun *)(section + runs_offset);
    } else {
        runs = WORD_AS_POINTER(BurstRun *, runs_offset);
    }
    for (unsigned int i = 0; i < run_count; i++) {
        ModelFile *run_file = unit->file;
        unsigned int count = runs[i].count;
        int offset = runs[i].offset;
        section = model_file_section_1(run_file);
        BurstPoint *points;
        if (section) {
            points = (BurstPoint *)(section + offset);
        } else {
            points = WORD_AS_POINTER(BurstPoint *, offset);
        }
        for (unsigned int j = 0; j < count; j++) {
            BurstPoint *point = &points[j];
            if (!point->started ||
                point->fade_steps >= burst_fade_start + burst_fade_span) {
                continue;
            }
            float spark_count = point->spark_count;
            float size = SPARK_SIZE;
            if (point->fade_steps >= burst_fade_start) {
                float left =
                    1.0F - (float)(point->fade_steps - burst_fade_start) /
                               (float)burst_fade_span;
                spark_count *= left;
                size = left * SPARK_SIZE;
            }
            burst_point_step(point, spark_count, size, index);
        }
    }
    return feature + FEATURE_WORDS;
}

int *bursts_feature_queue(int index, int *feature)
{
    ModelFile *file = units[index].file;
    sparks = (Spark *)model_file_section(file, SPARKS_SECTION);
    spark_vertices = model_file_section(file, SPARK_VERTICES_SECTION);
    Vector seen;
    matrix_transform_point(&camera_matrices.view, &seen.x,
                           &units[index].positions[0].x);
    for (unsigned int i = 0; i < SPARK_LAYERS; i++) {
        spark_layers[i].texture =
            model_file_texture(units[index].model->file, spark_layers[i].kind);
        DrawItem item;
        item.argument = (DrawArgument)&spark_layers[i];
        item.function = DRAW_CALLBACK(spark_layer_draw);
        item.key.depth = seen.z;
        draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_FAR_FIRST);
    }
    flashes_queue(units[index].model);
    glare_queue(units[index].model);
    billboards_queue(units[index].model);
    return feature + FEATURE_WORDS;
}

#define STRIKE_REACH 100.0F // a strike starts no point farther than this
#define STRIKE_GLARE_STEPS 20
#define STRIKE_GLARE_SIZE 10.0F
#define STRIKE_GLARE_ALPHA 0.5F
// the shade a strike flashes the screen with, and its rise and hold in steps
#define STRIKE_SHADE_PRESET 2
#define STRIKE_SHADE_RISE 2
#define STRIKE_SHADE_HOLD 1

// start the point nearest what strikes the object, but never a run's first
int *bursts_feature_start_at_strike(int index, int *feature)
{
    Unit *unit = &units[index];
    sparks = (Spark *)model_file_section(unit->file, SPARKS_SECTION);
    spark_vertices = model_file_section(unit->file, SPARK_VERTICES_SECTION);
    unsigned int run_count = feature[1];
    BurstRun *runs =
        (BurstRun *)model_file_section_1_at(unit->file, feature[2]);
    BurstPoint *nearest = 0;
    float distance = STRIKE_REACH;
    for (unsigned int i = 0; i < run_count; i++) {
        unsigned int count = runs[i].count;
        ModelFile *run_file = unit->file;
        BurstPoint *points =
            (BurstPoint *)model_file_section_1_at(run_file, runs[i].offset);
        if (!player_in_object_box(unit)) {
            return feature + FEATURE_WORDS;
        }
        ContactStrike *slot = object_new_strike(unit);
        if (!slot) {
            return feature + FEATURE_WORDS;
        }
        // transform the striker's position into object space
        Vector striker;
        vector_copy3(&striker, &units[slot->striker].positions[0]);
        matrix_push_base();
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_invert_rigid();
        point_transform_inline(&striker.x, &striker.x, &matrix_current);
        matrix_stack_pop();
        for (unsigned int j = 1; j < count; j++) {
            Vector between;
            between.x = striker.x - points[j].point[0];
            between.y = striker.y - points[j].point[1];
            between.z = striker.z - points[j].point[2];
            float length = sqrt(vector_dot_inline(&between, &between));
            if (length < distance) {
                distance = length;
                nearest = &points[j];
            }
        }
    }
    if (nearest) {
        nearest->started = 1;
        nearest->time = (unsigned int)FLOAT_WORD(burst_start_time);
        Vector glare;
        matrix_push_base();
        matrix_load_at(&unit->matrices[0], unit->position);
        point_transform_inline(&glare.x, nearest->point, &matrix_current);
        matrix_stack_pop();
        flashes[GLARE].position[0] = glare.x;
        flashes[GLARE].position[1] = glare.y;
        flashes[GLARE].position[2] = glare.z;
        flashes[GLARE].life = STRIKE_GLARE_STEPS;
        flashes[GLARE].time = STRIKE_GLARE_STEPS;
        flashes[GLARE].size = STRIKE_GLARE_SIZE;
        flashes[GLARE].angle = random_fraction() * TURN_RADIANS;
        flashes[GLARE].alpha = STRIKE_GLARE_ALPHA;
        frame_rate_request_30();
        screen_shade_track_add(STRIKE_SHADE_PRESET, STRIKE_SHADE_RISE,
                               STRIKE_SHADE_HOLD, strike_shade_fall);
    }
    return feature + FEATURE_WORDS;
}

#define ALL_GLARE_STEPS 60
#define ALL_GLARE_SIZE 40.0F
#define FADING_MOVE 10 // the points started in it fade

int *bursts_feature_start_all(int index, int *feature)
{
    ObjectState *state = &object_states[units[index].record];
    ModelFile *file = units[index].file;
    sparks = (Spark *)model_file_section(file, SPARKS_SECTION);
    spark_vertices = model_file_section(file, SPARK_VERTICES_SECTION);
    if (state->move_steps == 0) {
        unsigned int run_count = feature[1];
        BurstRun *runs =
            (BurstRun *)model_file_section_1_at(units[index].file, feature[2]);
        for (unsigned int i = 0; i < run_count; i++) {
            unsigned int count = runs[i].count;
            BurstPoint *points = (BurstPoint *)model_file_section_1_at(
                units[index].file, runs[i].offset);
            for (unsigned int j = 0; j < count; j++) {
                points[j].started = 1;
                points[j].time = (unsigned int)FLOAT_WORD(burst_start_time);
                points[j].started_all = 1;
                if (units[index].move == FADING_MOVE) {
                    points[j].fading = 1;
                }
            }
        }
        flashes[GLARE].position[0] = camera.target.x;
        flashes[GLARE].position[1] = camera.target.y;
        flashes[GLARE].position[2] = camera.target.z;
        flashes[GLARE].life = ALL_GLARE_STEPS;
        flashes[GLARE].time = ALL_GLARE_STEPS;
        flashes[GLARE].size = ALL_GLARE_SIZE;
        flashes[GLARE].angle = random_fraction() * TURN_RADIANS;
        flashes[GLARE].alpha = 1.0F;
        frame_rate_request_30();
    }
    return feature + FEATURE_WORDS;
}

// a point bursts on every step while its time is BURST_SURE_TIME or more. the
// chance then falls to one step in BURST_ODDS_LAST at a time of 0
#define BURST_ODDS_LAST 20.0F
#define BURST_SURE_TIME 40.0F
#define FLASH_RISE 0.1F // how far above its burst a flash starts

// start billboards and check for a burst. flash probability drops with the
// ratio of spark_count to point->spark_count
void burst_point_step(BurstPoint *point, float spark_count, float size,
                      int unit)
{
    __declspec(align(16)) Matrix saved;
    matrix_copy_inline(&saved, &matrix_current);
    matrix_push(&saved);
    matrix_translate_xyz_inline(point->point[0], point->point[1],
                                point->point[2]);
    matrix_rotate_y_radians(DEGREES_RADIANS(point->angles[1]));
    matrix_rotate_x_radians(DEGREES_RADIANS(point->angles[0]));
    matrix_rotate_z_radians(DEGREES_RADIANS(point->angles[2]));
    float level = level_clamp((float)point->time * (1.0F / BURST_SURE_TIME));
    unsigned int odds =
        (unsigned int)FLOAT_WORD(((1.0F - level) * BURST_ODDS_LAST + level));
    if (rand() % odds == 0) {
        if (rand() % burst_sound_odds == 0) {
            // @hack type: explicitly cast BURST_SOUNDS to unsigned even though
            // the cast is optional
            sound_start(burst_sounds[rand() % (unsigned int)BURST_SOUNDS], unit,
                        0, &point->placed);
        }
        Vector at;
        at.x = (random_fraction() - 0.5F) * point->scatter;
        at.y = (random_fraction() - 0.5F) * point->scatter;
        at.z = (random_fraction() - 0.5F) * point->scatter;
        matrix_transform_point(&matrix_current, &at.x, &at.x);
        sparks_emit(point, &at.x, spark_count, size);
        float share = spark_count / point->spark_count;
        if (random_fraction() < share * share) {
            Vector up;
            vector_set_xyz(&up, 0.0F, FLASH_RISE, 0.0F);
            matrix_transform_direction(&matrix_current, &up.x, &up.x);
            Vector flash;
            vector_add(&flash, &up, &at);
            flash_start(&flash.x);
        }
    }
    BillboardKind *kind = &billboard_kind_ongoing;
    if (point->time == (unsigned int)FLOAT_WORD(burst_start_time)) {
        if (point->fading) {
            kind = &billboard_kind_fading_first;
        } else if (point->started_all) {
            kind = &billboard_kind_started_all_first;
        } else {
            kind = &billboard_kind_started_first;
        }
    }
    unsigned int count = (unsigned int)FLOAT_WORD(
        (random_fraction() * kind->count_range + kind->count_low));
    if (count > 0) {
        for (unsigned int i = 0; i < BILLBOARDS; i++) {
            Billboard *billboard = &billboards[i];
            if (!billboard->used) {
                billboard_start(billboard, kind);
                if (--count == 0) {
                    break;
                }
            }
        }
    }
    matrix_stack_pop();
    if (point->time > 0) {
        point->time--;
    }
    if (point->fading) {
        point->fade_steps++;
    }
}

#define SPARK_FALL 0.005F // what a step adds to the fall, times frame_step
#define SPARK_FADE_STEPS 5 // the last steps of life, over which it fades
#define SPLIT_STEPS 2 // a spark splits once it has fewer steps left

void sparks_step(void)
{
#ifdef NGB_ARM64
    Spark *spark = sparks;
    for (int i = 0; i < SPARKS; i++, spark++) {
#else
    // @hack type: an integer cursor walks the sparks at velocity[1] in each
    // one, rather than a pointer to each Spark
    const unsigned int velocity_y = offsetof(Spark, velocity[1]);
    unsigned int cursor = (unsigned int)sparks + velocity_y;
    for (int i = 0; i < SPARKS; i++, cursor += sizeof(Spark)) {
        Spark *spark = (Spark *)(cursor - velocity_y);
#endif
        if (spark->life == 0) {
            continue;
        }
        spark->position[0] += spark->velocity[0] * frame_step;
        spark->position[1] += spark->velocity[1] * frame_step;
        spark->position[2] += spark->velocity[2] * frame_step;
        spark->life--;
        spark->velocity[1] -= frame_step * SPARK_FALL;
        spark->angle += spark->spin;
        spark->color = WHITE;
        if (spark->life < SPARK_FADE_STEPS) {
            if (spark->splits && spark->life < SPLIT_STEPS) {
                // copied, since a new spark may take this one's place
                Vector position;
                Vector velocity;
                spark->life = 0;
                position.x = spark->position[0];
                position.y = spark->position[1];
                position.z = spark->position[2];
                velocity.x = spark->velocity[0];
                velocity.y = spark->velocity[1];
                velocity.z = spark->velocity[2];
                sparks_split(&position.x, &velocity);
            } else {
                spark->alpha =
                    spark->life * spark->alpha * (1.0F / SPARK_FADE_STEPS);
            }
        }
        if (spark->kind != SPLITTING_KIND_0 &&
            spark->kind != SPLITTING_KIND_1) {
            spark->kind = spark_kinds_plain[rand() & (PLAIN_KINDS - 1)];
        }
    }
}

void spark_layer_draw(SparkLayer *layer)
{
    unsigned int count = spark_layer_fill_quads(layer);
    if (count > 0) {
        spark_quads_draw(layer->texture, count, spark_vertices);
    }
}

// fill spark_vertices with a quad that faces the camera for each spark of the
// layer's kind, and return how many
unsigned int spark_layer_fill_quads(SparkLayer *layer)
{
    unsigned int quads = 0;
    SparkVertex *vertex = (SparkVertex *)spark_vertices;
    unsigned int i = 0;
    if (layer->count > 0) {
        Spark *array = sparks;
        do {
            Spark *spark = &array[i];
            if (spark->life && spark->kind == layer->kind) {
                Vector across;
                Vector up;
                unsigned int color =
                    (int)(spark->alpha * 255.0F) << 24 | spark->color;
                across.x = spark->size;
                across.y = 0.0F;
                across.z = 0.0F;
                up.x = 0.0F;
                up.y = spark->size;
                up.z = 0.0F;
                matrix_push_base();
                matrix_product(&matrix_current, &camera_matrices.rotation,
                               &matrix_current);
                matrix_rotate_z_radians(spark->angle);
                matrix_transform_direction(&matrix_current, &across.x,
                                           &across.x);
                matrix_transform_direction(&matrix_current, &up.x, &up.x);
                matrix_stack_pop();
                // @hack spelling: the first three corners write out their sums,
                // each in its own order. the fourth uses spark_corner_set,
                // which fits the other three too
                {
                    float u = 1.0F;
                    float v = 1.0F;
                    float x = u - 0.5F;
                    float y = v - 0.5F;
                    vertex->position[0] =
                        (across.x * x + up.x * y) + spark->position[0];
                    vertex->position[1] =
                        (across.y * x + up.y * y) + spark->position[1];
                    vertex->position[2] =
                        (across.z * x + up.z * y) + spark->position[2];
                    vertex->color = color;
                    vertex->u = u;
                    vertex->v = v;
                    ++vertex;
                }
                {
                    float u = 1.0F;
                    float v = 0.0F;
                    unsigned int *out = &vertex->color;
                    float x = u - 0.5F;
                    float y = v - 0.5F;
                    SparkVertex *tex = vertex;
                    vertex->position[0] =
                        (across.x * x + spark->position[0]) + up.x * y;
                    vertex->position[1] =
                        (across.y * x + spark->position[1]) + up.y * y;
                    vertex->position[2] =
                        (across.z * x + spark->position[2]) + up.z * y;
                    *out = color;
                    tex->u = u;
                    tex->v = v;
                    ++vertex;
                }
                {
                    float u = 0.0F;
                    float v = 0.0F;
                    float x = u - 0.5F;
                    float y = v - 0.5F;
                    // @hack redundant: products by 0 added to the position
                    vertex->position[0] = (spark->position[0] + 0.0F * x) +
                                          across.x * x + up.x * y;
                    vertex->position[1] = (spark->position[1] + 0.0F * x) +
                                          across.y * x + up.y * y;
                    // @hack spelling: a one-pass loop holds the last stores and
                    // steps vertex. the loop could go, leaving the stores
                    // followed by the step
                    for (int pass = 0; pass != 1; ++vertex, ++pass) {
                        vertex->position[2] = (spark->position[2] + 0.0F * x) +
                                              across.z * x + up.z * y;
                        vertex->color = color;
                        vertex->u = u;
                        vertex->v = v;
                    }
                }
                spark_corner_set(vertex++, spark, &across, &up, color, 0.0F,
                                 1.0F);
                quads++;
            }
        } while (++i < layer->count);
    }
    return quads;
}

// initial alpha, life and spin vary by 50% in either direction. cap alpha at 1
#define SPARK_ALPHA 0.8F
#define SPARK_LIFE 20.0F // in steps
#define SPARK_SPIN DEGREES_RADIANS(20.0F)

// one spark in this many splits. it must be a power of two
#define SPLITTING_ODDS 8

// emit around local y within the point's spread angle. spark count, speed and
// size each vary by 50% either way
void sparks_emit(BurstPoint *point, const float *position, float spark_count,
                 float size)
{
    unsigned int count =
        (unsigned int)FLOAT_WORD(((random_fraction() + 0.5F) * spark_count));
    Spark *spark = sparks;
    unsigned int index = 0;
    for (unsigned int i = 0; i < count; i++) {
        while (index < SPARKS && spark->life > 0) {
            index++;
            spark++;
        }
        if (index == SPARKS) {
            return;
        }
        spark->position[0] = position[0];
        spark->position[1] = position[1];
        spark->position[2] = position[2];
        float spread = DEGREES_RADIANS(point->spread);
        float turn = random_fraction() * TURN_RADIANS;
        float climb = random_fraction() * spread;
        Vector direction;
        direction.x = cos(turn) * sin(climb);
        direction.y = cos(climb);
        direction.z = sin(turn) * sin(climb);
        vector_scale(&direction, &direction,
                     (random_fraction() + 0.5F) * point->speed);
        matrix_current_transform_direction_in_place(&direction.x);
        spark->velocity[0] = direction.x;
        spark->velocity[1] = direction.y;
        spark->velocity[2] = direction.z;
        spark->color = WHITE;
        spark->alpha = (random_fraction() + 0.5F) * SPARK_ALPHA;
        if (spark->alpha > 1.0F) {
            spark->alpha = 1.0F;
        }
        spark->life =
            (unsigned int)FLOAT_WORD(((random_fraction() + 0.5F) * SPARK_LIFE));
        spark->size = (random_fraction() + 0.5F) * size;
        spark->angle = random_fraction() * TURN_RADIANS;
        spark->spin = (random_fraction() + 0.5F) * SPARK_SPIN;
        if ((rand() & (SPLITTING_ODDS - 1)) == 0) {
            spark->kind = spark_kinds_splitting[rand() & (SPLITTING_KINDS - 1)];
            spark->splits = 1;
        } else {
            spark->kind = spark_kinds_plain[rand() & (PLAIN_KINDS - 1)];
            spark->splits = 0;
        }
    }
}

// add each spark's colour to the frame, weighted by source alpha. only vertex
// blending and culling return to their previous settings. the world transform,
// vertex shader, stages 1 to 3, and stage 0's arguments, texture transform and
// coordinate index keep the draw settings. the remaining states reset to fixed
// values
void spark_quads_draw(D3DTexture *texture, unsigned int count, void *vertices)
{
    matrix_push_base();
    // send the world transform to Direct3D even when state_cache holds
    // matrix_current. the pointer stays fixed as the matrix changes
    state_cache.transforms[D3DTS_WORLD] = &matrix_current;
    D3DDevice::SetTransform(D3DTS_WORLD, (const D3DMATRIX *)&matrix_current);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 0);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_OCCLUSIONCULLENABLE, 0);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    texture_set_cached(0, texture);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXTURETRANSFORMFLAGS,
                                          D3DTTFF_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_TEXCOORDINDEX, 0);
    for (unsigned int stage = 1; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    unsigned int blend = state_cache.render_states[D3DRS_VERTEXBLEND];
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    unsigned int cull = state_cache.render_states[D3DRS_CULLMODE];
    render_state_set_cached_inline(D3DRS_CULLMODE, D3DCULL_NONE);
    D3DDevice_DrawVerticesUP(D3DPT_QUADLIST, count * 4, vertices,
                             sizeof(SparkVertex));
    render_state_set_cached(D3DRS_VERTEXBLEND, blend);
    render_state_set_cached_inline(D3DRS_CULLMODE, cull);
    texture_set_cached(0, 0);
    texture_stage_state_set_cached_inline(0, D3DTSS_COLOROP, D3DTOP_DISABLE);
    texture_stage_state_set_cached_inline(0, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    render_state_set_cached(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    render_state_set_cached(D3DRS_LIGHTING, 1);
    render_state_set_cached(D3DRS_FOGENABLE, 1);
    render_state_set_cached(D3DRS_ZWRITEENABLE, 1);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
    render_state_set_cached(D3DRS_OCCLUSIONCULLENABLE, 1);
    matrix_pop(1);
}

// each flash scales its lifetime and size independently by 0.5 to 1.5
#define FLASH_LIFE 5.0F // in steps
#define FLASH_SIZE 0.3F

// start a flash at position, if one is free
void flash_start(const float *position)
{
    Flash *flash = flashes;
    for (unsigned int i = 0; i < FLASHES; i++, flash++) {
        // @hack spelling: time is unsigned, so the <= 0 test means == 0
        if (flash->time <= 0) {
            flash->position[0] = position[0];
            flash->position[1] = position[1];
            flash->position[2] = position[2];
            flash->life = (unsigned int)FLOAT_WORD(
                ((random_fraction() + 0.5F) * FLASH_LIFE));
            flash->time = flash->life;
            flash->size = (random_fraction() + 0.5F) * FLASH_SIZE;
            flash->angle = random_fraction() * TURN_RADIANS;
            flash->alpha = 1.0F;
            return;
        }
    }
}

void flashes_count_down(void)
{
    Flash *flash = flashes;
    for (int i = 0; i < FLASHES; i++, flash++) {
        if (flash->time) {
            flash->time--;
        }
    }
}

// queue each flash that shows, facing the camera
void flashes_queue(Model *model)
{
    matrix_stack_push();
    Flash *flash = flashes;
    for (int i = 0; i < FLASHES; i++, flash++) {
        if (!flash->time) {
            continue;
        }
        matrix_load_base();
        matrix_current.m[12] = flash->position[0];
        matrix_current.m[13] = flash->position[1];
        matrix_current.m[14] = flash->position[2];
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_z_radians(flash->angle);
        matrix_scale(flash->size, flash->size, flash->size);
        mesh_queue(model, 0, FLASH_MESH, &matrix_current,
                   (float)flash->time / (float)flash->life * flash->alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_stack_pop();
}

// start billboard near the origin of the current matrix, headed up its y
void billboard_start(Billboard *billboard, BillboardKind *kind)
{
    billboard->position[0] = RANDOM_RANGE(-kind->scatter, kind->scatter);
    billboard->position[1] = kind->scatter * random_fraction();
    billboard->position[2] = RANDOM_RANGE(-kind->scatter, kind->scatter);
    matrix_transform_point(&matrix_current, billboard->position,
                           billboard->position);
    vector_random_about_y(&billboard->velocity, kind->spread);
    vector_scale(&billboard->velocity, &billboard->velocity,
                 RANDOM_RANGE(kind->speed_low, kind->speed_high));
    matrix_transform_direction(&matrix_current, &billboard->velocity.x,
                               &billboard->velocity.x);
    billboard->angle = random_fraction() * TURN_RADIANS;
    billboard->spin = (random_fraction() - 0.5F) * kind->spin * 2.0F;
    billboard->scale_start =
        RANDOM_RANGE(kind->scale_start_low, kind->scale_start_high);
    billboard->scale_end =
        RANDOM_RANGE(kind->scale_end_low, kind->scale_end_high);
    billboard->life =
        rand() % (kind->life_high - kind->life_low) + kind->life_low;
    billboard->time = 0;
    billboard->used = 1;
    billboard->kind = kind;
}

// queue the shared mesh below the world so it stays out of sight when no
// billboard moves it. alpha below 1 puts it in the transparent pass
#define BILLBOARD_MESH_DROP 1000.0F
#define BILLBOARD_MESH_ALPHA 0.5F

// queue the billboards' mesh once. it calls billboards_draw to draw them all
void billboards_queue(Model *model)
{
    PassStates *list = 0;
    PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return;
    }
    command->kind = STATE_CALL_WITH_MATERIAL;
    command->stage = STATE_STAGE_MATERIAL;
    command->first = (StateWord)STATE_MATERIAL_CALLBACK(billboards_draw);
    command->second = (StateWord)billboards;
    command->next = states->draw;
    states->draw = command;
    command++;
    state_command_count = command - state_commands;
    if (state_command_count >= STATE_COMMANDS) {
        return;
    }
    matrix_push_base();
    matrix_translate_xyz(0.0F, -BILLBOARD_MESH_DROP, 0.0F);
    mesh_queue(model, list, BILLBOARD_MESH, &matrix_current,
               BILLBOARD_MESH_ALPHA, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

// draw the used billboards of pool with material's strip. the last is only
// placed, since material_draw draws the strip once more after this call. the
// vertex blend and specular are left off
void billboards_draw(Billboard *pool, Material *material)
{
    Billboard *billboard = pool;
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    render_state_set_cached_inline(D3DRS_COLORVERTEX, 0);
    render_state_set_cached_inline(D3DRS_OCCLUSIONCULLENABLE, 0);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 0);
    render_state_set_cached_inline(D3DRS_SPECULARENABLE, 0);
    unsigned int i;
    for (i = 0; i < BILLBOARDS; i++, billboard++) {
        if (billboard->used) {
            billboard_place(billboard);
            break;
        }
    }
    for (billboard++, i++; i < BILLBOARDS; i++, billboard++) {
        if (billboard->used) {
            material_strip_draw(material);
            billboard_place(billboard);
        }
    }
    render_state_set_cached_inline(D3DRS_COLORVERTEX, 1);
    render_state_set_cached_inline(D3DRS_OCCLUSIONCULLENABLE, 1);
    render_state_set_cached_inline(D3DRS_STENCILENABLE, 1);
}

// set Direct3D up to draw billboard: its world, which faces the camera, and its
// alpha in the texture factor
void billboard_place(Billboard *billboard)
{
    BillboardKind *kind = billboard->kind;
    float fade = 1.0F;
    if (billboard->life - billboard->time < kind->fade_out) {
        fade =
            (float)(billboard->life - billboard->time) / (float)kind->fade_out;
    } else if (billboard->time < kind->fade_in) {
        fade = (float)billboard->time / (float)kind->fade_in;
    }
    if (fade > 1.0F) {
        fade = 1.0F;
    } else if (0.0F > fade) {
        fade = 0.0F;
    }
    // @hack type: range copies the scale endpoints into an array. lerp can take
    // scale_start and scale_end directly
    float range[2] = {billboard->scale_start, billboard->scale_end};
    float alpha = kind->alpha * fade;
    float scale = (range[1] - range[0]) *
                      ((float)billboard->time / (float)kind->life_high) +
                  range[0];
    matrix_push_base();
    matrix_load_at(&camera_matrices.rotation, billboard->position);
    matrix_rotate_z_radians(billboard->angle);
    matrix_scale(scale, scale, scale);
    // send the world transform to Direct3D even when state_cache holds
    // matrix_current. the pointer stays fixed as the matrix changes
    state_cache.transforms[D3DTS_WORLD] = &matrix_current;
    D3DDevice::SetTransform(D3DTS_WORLD, (const D3DMATRIX *)&matrix_current);
    matrix_pop(1);
    unsigned int color = (int)(alpha * 255.0F) << 24 | WHITE;
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, color);
}

// split count, speed, life and size vary by 50% either way
#define SPLIT_COUNT 4.0F
#define SPLIT_SPEED 0.05F
#define SPLIT_LIFE 10.0F // in steps
#define SPLIT_SIZE 0.05F

// start a split's sparks at position, heading every way with velocity added
void sparks_split(const float *position, const Vector *velocity)
{
    unsigned int count =
        (unsigned int)FLOAT_WORD(((random_fraction() + 0.5F) * SPLIT_COUNT));
    Spark *spark = sparks;
    unsigned int index = 0;
    for (unsigned int i = 0; i < count; i++) {
        while (index < SPARKS && spark->life > 0) {
            index++;
            spark++;
        }
        if (index == SPARKS) {
            return;
        }
        spark->position[0] = position[0];
        spark->position[1] = position[1];
        spark->position[2] = position[2];
        float turn = random_fraction() * TURN_RADIANS;
        float climb = random_fraction() * HALF_TURN_RADIANS;
        Vector direction;
        direction.x = cos(turn) * sin(climb);
        direction.y = cos(climb);
        direction.z = sin(turn) * sin(climb);
        vector_scale(&direction, &direction,
                     (random_fraction() + 0.5F) * SPLIT_SPEED);
        vector_add(&direction, velocity, &direction);
        spark->velocity[0] = direction.x;
        spark->velocity[1] = direction.y;
        spark->velocity[2] = direction.z;
        spark->color = WHITE;
        spark->alpha = (random_fraction() + 0.5F) * SPARK_ALPHA;
        if (spark->alpha > 1.0F) {
            spark->alpha = 1.0F;
        }
        spark->life =
            (unsigned int)FLOAT_WORD(((random_fraction() + 0.5F) * SPLIT_LIFE));
        spark->size = (random_fraction() + 0.5F) * SPLIT_SIZE;
        spark->angle = random_fraction() * TURN_RADIANS;
        spark->spin = (random_fraction() + 0.5F) * SPARK_SPIN;
        spark->kind = spark_kinds_plain[rand() & (PLAIN_KINDS - 1)];
        spark->splits = 0;
    }
}

#define GLARE_DISTANCE 0.2F // from the camera, on the way to its position

// queue the glare while its time lasts. it flickers, at half its alpha on every
// other pair of frames
void glare_queue(Model *model)
{
    matrix_stack_push();
    // @hack redundant: the view's inverse, in a local that nothing reads
    __declspec(align(16)) Matrix view;
    matrix_copy_inline(&view, &camera_matrices.view);
    matrix_inverse_rigid(&view, &view);
    if (flashes[GLARE].time > 0) {
        Vector toward;
        toward.x = flashes[GLARE].position[0] - camera.position.x;
        toward.y = flashes[GLARE].position[1] - camera.position.y;
        toward.z = flashes[GLARE].position[2] - camera.position.z;
        vector_set_length(&toward, &toward, GLARE_DISTANCE);
        vector_add(&toward, &camera.position, &toward);
        matrix_load_base();
        matrix_current.m[12] = toward.x;
        matrix_current.m[13] = toward.y;
        matrix_current.m[14] = toward.z;
        matrix_product(&matrix_current, &camera_matrices.rotation,
                       &matrix_current);
        matrix_rotate_z_radians(flashes[GLARE].angle);
        float alpha = (float)flashes[GLARE].time / (float)flashes[GLARE].life *
                      flashes[GLARE].alpha;
        if (!(system_state.frame_count & 2)) {
            alpha *= 0.5F;
        }
        PassStates *list = 0;
        PassStates *states = pass_states_find_or_add(&list, PASS_STATES_MESH);
        // @bug memory: this return and the two below leave the matrix pushed
        // above on the stack until the next matrix_stack_reset. once enough
        // of them spend the stack's slots, the pushes write below the
        // slots
        if (!states) {
            return;
        }
        StateCommand *command = state_command_next();
        if (!command) {
            return;
        }
        // @bug memory: state_command_next finds one command free, and four
        // are written. those past the pool's end go over the start of the
        // frame's pool of PassStates
        command->kind = STATE_RENDER_STATE;
        command->stage = STATE_STAGE_NONE;
        command->first = D3DRS_ZENABLE;
        command->second = 0;
        command->next = states->draw;
        states->draw = command;
        command++;
        command->kind = STATE_RENDER_STATE;
        command->stage = STATE_STAGE_NONE;
        command->first = D3DRS_STENCILENABLE;
        command->second = 0;
        command->next = states->draw;
        states->draw = command;
        command++;
        command->kind = STATE_RENDER_STATE;
        command->stage = STATE_STAGE_NONE;
        command->first = D3DRS_ZENABLE;
        command->second = 1;
        command->next = states->after;
        states->after = command;
        command++;
        command->kind = STATE_RENDER_STATE;
        command->stage = STATE_STAGE_NONE;
        command->first = D3DRS_STENCILENABLE;
        command->second = 1;
        command->next = states->after;
        states->after = command;
        command++;
        state_command_count = command - state_commands;
        if (state_command_count >= STATE_COMMANDS) {
            return;
        }
        // @bug logic: the mesh is queued without the list, so the commands
        // that turn the depth and stencil tests off for it never run
        mesh_queue(model, 0, FLASH_MESH, &matrix_current, alpha,
                   DRAW_GROUP_FRAME);
    }
    matrix_pop(1);
}
