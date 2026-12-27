// bubbles: starting, stepping and drawing the entries that the pieces name

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "camera/water.h"
#include "file/pack.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "math/float_word.h"
#ifdef NGB_ARM64
#include "map/file.h"
#include "model_bindings.h"
#include "pack_bindings.h"
#endif
#include "map/frame.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/random.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/material.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "stage/piece.h"
#include "stage/piece/bubbles.h"
#include "stage/piece/store.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "system/main.h"
#include "stage/piece/bubbles/values.inc"

// the rows of bubbles_handlers. BUBBLES_WITH_TABLES is added for a request with
// both random tables
#define BUBBLES_START 0
#define BUBBLES_STEP 1
#define BUBBLES_QUEUE 2
#define BUBBLES_WITH_TABLES 3
#define BUBBLES_ROWS 6

#define BUBBLES_DEFAULTS 8 // the default entries. entry 0 can't be named
#define BUBBLES_DEFAULT_COUNT 0x80 // the bubbles of each

// motion and growth per frame. angles use the units in math/angle.h
struct Bubble {
    Vector position; // from its request's position
    // it moves and draws while this is below its request's age_limit, and then
    // waits to start again
    unsigned int age;
    float rise; // added to y, besides a bob
    float width;
    float height;
    float width_swing; // the most that width and height change by
    float height_swing;
    // cos(angles[0]) drives x drift, sin(angles[1]) drives z drift.
    // angle 0 also controls bob and width, angle 1 controls height
    int angles[2];
    int turns[2]; // per-frame rates. 1 in 64 chance to reroll
    float drift; // the most it moves along x or z
    float drift_step; // added to drift
};

// a cloud of bubbles, which every piece that names it shares
struct BblEntry {
    int relocated;
    unsigned int count;
    // an offset from the entry until relocated is set
    union {
#ifdef NGB_ARM64
        FileAddress bubbles_address;
#else
        int bubbles_address;
#endif
        Bubble *bubbles;
    };
    char pad_c[4];
    int frame; // system_state.frame_count as it was last stepped
    char pad_14[0xc];
};

// a size and speed of bubble, and whether it leans, along bubble_lean_first or
// bubble_lean_second
enum BubbleKind {
    BUBBLES_SMALL,
    BUBBLES_LARGE,
    BUBBLES_LARGE_FAST,
    BUBBLES_SMALL_LEAN_FIRST,
    BUBBLES_LARGE_LEAN_FIRST,
    BUBBLES_LARGE_FAST_LEAN_FIRST,
    BUBBLES_SMALL_LEAN_SECOND,
    BUBBLES_LARGE_LEAN_SECOND,
    BUBBLES_LARGE_FAST_LEAN_SECOND,
    BUBBLES_KINDS
};

// a PIECE_BUBBLES piece's data
struct BblRequest {
    // spawn at the bottom of the sphere around the piece, raised by radius
    Vector position;
    int started; // startup sets this if clear. no other readers
    int random; // nonzero for a random int_index and float_index
    unsigned int count; // the bubbles it runs, no more than the entry has
    // the entry of the file, or from -1 to -7 for a default entry
    int index;
    float sphere_radius; // the node is scaled to give its mesh this radius
    int kind; // a BubbleKind
    unsigned int age_limit; // the frames a bubble lasts
    float top; // the height in the map's space above which none is drawn
    // how many may start each frame: the least, and how many more at random
    float starts_least;
    float starts_range;
    float radius; // how far from position a bubble starts, at most
    BblEntry *entry; // each step finds it again
    // the stage model's random tables, or null for one that isn't of
    // RANDOM_TABLE_MASK + 1 numbers. nothing reads their numbers
    int *ints;
    float *floats;
    int int_index;
    int float_index;
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<BblEntry, 1> bbl_entry_record = {
    32, {{8, offsetof(BblEntry, bubbles), sizeof(Bubble), 4}}};
extern constexpr ngb::PackedRecord<BblRequest, 3> bbl_request_record = {
    80,
    {{60, offsetof(BblRequest, entry)},
     {64, offsetof(BblRequest, ints)},
     {68, offsetof(BblRequest, floats)}}};
#endif

// a kind's start, step or queue, for piece index of stage
typedef void (*BblHandler)(BblEntry *entry, BblRequest *request, Stage *stage,
                           int stage_index, int index);

void bubbles_kind_start(BblEntry *entry, BblRequest *request, Stage *stage,
                        int stage_index, int index);
void bubbles_random_take(Stage *stage, int index, BblRequest *request);
void bubbles_expire(BblEntry *entry, BblRequest *request, Stage *stage,
                    int stage_index, int index);
void bubbles_step(BblEntry *entry, BblRequest *request, Stage *stage,
                  int stage_index, int index);
void bubbles_queue(BblEntry *entry, BblRequest *request, Stage *stage,
                   int stage_index, int index);
void bubbles_draw(void *data, Material *material);
void bubbles_draw_leaning_first(void *data, Material *material);
void bubbles_draw_leaning_second(void *data, Material *material);
void camera_fog_apply(void);
void camera_fog_restore(void);

// the stage model's BBL1 file, or null for a model without one
static inline Pack *bubbles_file(Stage *stage)
{
    Pack *extras = pack_child(&stage->model->file->pack, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return pack_child(extras, MODEL_EXTRA_BUBBLES);
}

static void bubbles_handler_none(BblEntry *entry, BblRequest *request,
                                 Stage *stage, int stage_index, int index)
{
}

BblHandler bubbles_handlers[BUBBLES_ROWS][BUBBLES_KINDS] = {
    {bubbles_expire, bubbles_expire, bubbles_expire, bubbles_expire,
     bubbles_expire, bubbles_expire, bubbles_expire, bubbles_expire,
     bubbles_expire},
    {bubbles_step, bubbles_step, bubbles_step, bubbles_step, bubbles_step,
     bubbles_step, bubbles_step, bubbles_step, bubbles_step},
    {bubbles_queue, bubbles_queue, bubbles_queue, bubbles_queue, bubbles_queue,
     bubbles_queue, bubbles_queue, bubbles_queue, bubbles_queue},
    {bubbles_handler_none, bubbles_handler_none, bubbles_handler_none,
     bubbles_handler_none, bubbles_handler_none, bubbles_handler_none,
     bubbles_handler_none, bubbles_handler_none, bubbles_handler_none},
    {bubbles_handler_none, bubbles_handler_none, bubbles_handler_none,
     bubbles_handler_none, bubbles_handler_none, bubbles_handler_none,
     bubbles_handler_none, bubbles_handler_none, bubbles_handler_none},
    {bubbles_queue, bubbles_queue, bubbles_queue, bubbles_queue, bubbles_queue,
     bubbles_queue, bubbles_queue, bubbles_queue, bubbles_queue},
};

// rise speed for small bubbles. large bubbles use 1.5 times this and fast
// bubbles twice this
float bubble_rise = BUBBLE_RISE_INITIAL;

// each lean is a direction in the map's space, a scale and a height
// (bubbles_draw_leaning_first)
Vector bubble_lean_first = {
#include "stage/piece/bubbles/bubble_lean_first.inc"
};

float bubble_lean_first_scale = BUBBLE_LEAN_FIRST_SCALE_INITIAL;

float bubble_lean_first_height = BUBBLE_LEAN_FIRST_HEIGHT_INITIAL;

Vector bubble_lean_second = {
#include "stage/piece/bubbles/bubble_lean_second.inc"
};

float bubble_lean_second_scale = BUBBLE_LEAN_SECOND_SCALE_INITIAL;

float bubble_lean_second_height = BUBBLE_LEAN_SECOND_HEIGHT_INITIAL;

float unread_42c098 = BUBBLES_UNREAD_INITIAL;

// the fog states as camera_fog_apply found them
unsigned int camera_fog_kept_enable;
unsigned int camera_fog_kept_mode;
unsigned int camera_fog_kept_end;
unsigned int camera_fog_kept_start;
unsigned int camera_fog_kept_color;
unsigned int camera_fog_kept_density;

Bubble bubbles_default_bubbles[BUBBLES_DEFAULTS][BUBBLES_DEFAULT_COUNT] = {0};

BblEntry bubbles_defaults[BUBBLES_DEFAULTS] = {0};

// the BBL1 file's magic, as Pack.magic_words
#define BBL_MAGIC 0x314c4242
#define BBL_VERSION 0x31303030

// return null for a missing entry or too few bubbles. the file index has no
// upper bound check
BblEntry *bubbles_entry_find(BblRequest *request, Stage *stage)
{
    int index = request->index;
    if (index >= 0) {
        Pack *file = bubbles_file(stage);
        if (!file) {
            return 0;
        }
        if (file->magic_words[0] != BBL_MAGIC) {
            return 0;
        }
        if (file->magic_words[1] != BBL_VERSION) {
            return 0;
        }
#ifdef NGB_ARM64
        BblEntry *entry = ngb::bind_extra<bbl_entry_record>(
            stage->model->file, MODEL_EXTRA_BUBBLES, index);
#else
        BblEntry *entry = (BblEntry *)pack_child_at(file, index);
#endif
        if (!entry) {
            return 0;
        }
        if (!entry->relocated) {
#ifdef NGB_ARM64
            entry->bubbles_address += (FileAddress)pack_child_at(file, index);
#else
            entry->bubbles_address += (int)entry;
#endif
            entry->relocated = 1;
        }
        return request->count <= entry->count ? entry : 0;
    } else {
        if (ABS(index) >=
            sizeof(bubbles_defaults) / sizeof(bubbles_defaults[0])) {
            return 0;
        }
        BblEntry *entry = &bubbles_defaults[ABS(index)];
        if (!entry->relocated) {
            entry->bubbles = bubbles_default_bubbles[ABS(index)];
            entry->count = BUBBLES_DEFAULT_COUNT;
            entry->relocated = 1;
        }
        return request->count <= entry->count ? entry : 0;
    }
}

void piece_bubbles_start(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    piece_store(stage->pieces, stage_index, index);
#ifdef NGB_ARM64
    piece->bubbles =
        ngb::bind_record<bbl_request_record>((Pack *)map_file, piece->data);
#endif
    BblRequest *request = piece->bubbles;
    piece->kind = PIECE_BUBBLES;
    if (!request->started) {
        request->started = 1;
    }
    // @bug memory: entry goes untested. where none is found, bubbles_expire,
    // the start of a request without random tables, reads through null
    BblEntry *entry = bubbles_entry_find(request, stage);
    request->entry = entry;
    request->position.x = piece->position.x;
    request->position.y =
        piece->position.y - request->sphere_radius + request->radius;
    request->position.z = piece->position.z;
    request->position.w = 1.0F;
    bubbles_random_take(stage, index, request);
    bubbles_kind_start(entry, request, stage, stage_index, index);
    piece_bubbles_step(stage, stage_index, index);
}

void bubbles_kind_start(BblEntry *entry, BblRequest *request, Stage *stage,
                        int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    if (request->random) {
        request->int_index = rand() & RANDOM_TABLE_MASK;
        request->float_index = rand() & RANDOM_TABLE_MASK;
    }
    if (request->ints && request->floats) {
        bubbles_handlers[BUBBLES_WITH_TABLES + BUBBLES_START][request->kind](
            entry, request, stage, stage_index, index);
    } else {
        bubbles_handlers[BUBBLES_START][request->kind](entry, request, stage,
                                                       stage_index, index);
    }
}

void piece_bubbles_step(Stage *stage, int stage_index, int index)
{
    if (!stage->pieces[index].used) {
        return;
    }
    StagePiece *piece = &stage->pieces[index];
    BblRequest *request = piece->bubbles;
    bubbles_random_take(stage, index, request);
    Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
    ModelNode *node = piece->node;
    if (!node->matrix) {
        return;
    }
    if (mesh) {
        node->scale = request->sphere_radius / mesh->sphere.w;
    }
    BblEntry *entry = bubbles_entry_find(request, stage);
    if (!entry) {
        return;
    }
    request->entry = entry;
    request->position.x = piece->position.x;
    request->position.y =
        piece->position.y - request->sphere_radius + request->radius;
    request->position.z = piece->position.z;
    request->position.w = 1.0F;
    Vector sphere;
    // @hack redundant: nothing reads depth. sphere_visible can take null there
    float depth;
    // @bug memory: mesh is read untested, though the scale above tests it
    vector_scale_all(&sphere, &mesh->sphere, node->scale);
    if (!sphere_visible(node->matrix, &sphere, &depth)) {
        return;
    }
    if (request->ints && request->floats) {
        if (!world_paused && system_state.frame_count != entry->frame) {
            bubbles_handlers[BUBBLES_WITH_TABLES + BUBBLES_STEP][request->kind](
                entry, request, stage, stage_index, index);
            entry->frame = system_state.frame_count;
        }
        bubbles_handlers[BUBBLES_WITH_TABLES + BUBBLES_QUEUE][request->kind](
            entry, request, stage, stage_index, index);
    } else {
        if (!world_paused && system_state.frame_count != entry->frame) {
            bubbles_handlers[BUBBLES_STEP][request->kind](entry, request, stage,
                                                          stage_index, index);
            entry->frame = system_state.frame_count;
        }
        bubbles_handlers[BUBBLES_QUEUE][request->kind](entry, request, stage,
                                                       stage_index, index);
    }
}

// use the model's random tables if present, keeping the old tables otherwise
void bubbles_random_take(Stage *stage, int index, BblRequest *request)
{
    if (!stage->pieces[index].used) {
        return;
    }
    RandomTables tables;
    if (model_file_random_tables(&tables, stage->model->file)) {
        request->ints = tables.ints_mask == RANDOM_TABLE_MASK ? tables.ints : 0;
        request->floats =
            tables.floats_mask == RANDOM_TABLE_MASK ? tables.floats : 0;
    }
}

// the start without random tables: make each bubble of a default entry wait to
// start. a file's bubbles go on as the file has them
void bubbles_expire(BblEntry *entry, BblRequest *request, Stage *stage,
                    int stage_index, int index)
{
    Bubble *bubble = entry->bubbles;
    if (request->index < 0) {
        for (unsigned int i = 0; i < request->count; i++, bubble++) {
            bubble->age = request->age_limit;
        }
    }
}

#define BUBBLE_WIDTH_SWING 0.0232F
#define BUBBLE_HEIGHT_SWING 0.0171F

// the least a bubble turns a frame. it turns up to twice this, either way
#define BUBBLE_TURN 436.5F

// start bubble at random within request's radius. nothing reads origin
void bubble_start(BblRequest *request, Bubble *bubble, const float *origin)
{
    float size;
    float drift_step;
    float rise;
    rand(); // a number drawn and never used
    float random_first = RANDOM_FRACTION();
    float random_second = RANDOM_FRACTION();
    switch (request->kind) {
    case BUBBLES_SMALL:
    case BUBBLES_SMALL_LEAN_FIRST:
    case BUBBLES_SMALL_LEAN_SECOND:
        rise = bubble_rise;
        drift_step = 1.0F / 30000.0F;
        size = random_second * 0.3F + 0.25F;
        break;
    case BUBBLES_LARGE:
    case BUBBLES_LARGE_LEAN_FIRST:
    case BUBBLES_LARGE_LEAN_SECOND:
        rise = bubble_rise * 1.5F;
        drift_step = 0.0001F;
        size = (random_second + 1.0F) * 0.5F;
        break;
    case BUBBLES_LARGE_FAST:
    case BUBBLES_LARGE_FAST_LEAN_FIRST:
    case BUBBLES_LARGE_FAST_LEAN_SECOND:
        rise = bubble_rise * 2.0F;
        drift_step = 0.0001F;
        size = (random_second + 1.0F) * 0.5F;
        break;
    }
    float distance = RANDOM_FRACTION() * request->radius;
    float turn = RANDOM_FRACTION() * TURN_RADIANS;
    float climb = RANDOM_FRACTION() * TURN_RADIANS;
    bubble->position.x = sin(turn) * cos(climb) * distance;
    bubble->position.y = sin(climb) * distance;
    bubble->position.z = cos(turn) * cos(climb) * distance;
    bubble->width = size;
    bubble->height = size;
    bubble->width_swing = BUBBLE_WIDTH_SWING;
    bubble->height_swing = BUBBLE_HEIGHT_SWING;
    bubble->drift = 0.0F;
    bubble->drift_step = drift_step;
    // @bug logic: both angles start in the first half turn, since RAND_MAX is
    // below ANGLE_HALF_TURN. the drift along z starts at 0 or more
    bubble->angles[0] = rand() & (ANGLE_TURN - 1);
    bubble->angles[1] = rand() & (ANGLE_TURN - 1);
    if (rand() & 1) {
        bubble->turns[0] = (int)((random_first + 1.0F) * BUBBLE_TURN);
        bubble->turns[1] = (int)((random_second + 1.0F) * BUBBLE_TURN);
    } else {
        bubble->turns[0] = (int)-((random_first + 1.0F) * BUBBLE_TURN);
        bubble->turns[1] = (int)-((random_second + 1.0F) * BUBBLE_TURN);
    }
    bubble->rise = rise;
    bubble->age = 0;
}

// a bubble draws new turns on a frame whose rand() has none of these bits
#define BUBBLE_TURNS_AGAIN_MASK 0x3f

#define BUBBLE_BOB 0.005F

// the step without random tables: move the live bubbles a frame, and start as
// many of the rest as request allows
void bubbles_step(BblEntry *entry, BblRequest *request, Stage *stage,
                  int stage_index, int index)
{
    // @hack redundant: origin, which nothing reads
    const float *origin = &stage->pieces[index].position.x;
    unsigned int starts = (unsigned int)FLOAT_WORD(
        ((RANDOM_FRACTION() * request->starts_range) + request->starts_least));
    Bubble *bubble = entry->bubbles;
    for (unsigned int i = 0; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit) {
            if ((rand() & BUBBLE_TURNS_AGAIN_MASK) == 0) {
                float random_first = rand() * (1.0F / (RAND_MAX + 1));
                float random_second = rand() * (1.0F / (RAND_MAX + 1));
                if (rand() & 1) {
                    bubble->turns[0] =
                        (int)((random_first + 1.0F) * BUBBLE_TURN);
                    bubble->turns[1] =
                        (int)((random_second + 1.0F) * BUBBLE_TURN);
                } else {
                    bubble->turns[0] =
                        (int)-((random_first + 1.0F) * BUBBLE_TURN);
                    bubble->turns[1] =
                        (int)-((random_second + 1.0F) * BUBBLE_TURN);
                }
                bubble->drift = 0.0F;
            }
            float cosine = cos(angle_radians(bubble->angles[0]));
            Vector move;
            move.x = cosine * bubble->drift;
            move.y = (cosine + 1.0F) * BUBBLE_BOB + bubble->rise;
            move.z = sin(angle_radians(bubble->angles[1])) * bubble->drift;
            bubble->position.x += move.x;
            bubble->position.y += move.y;
            bubble->position.z += move.z;
            bubble->drift += bubble->drift_step;
            bubble->width +=
                cos(angle_radians((bubble->angles[0] & (ANGLE_TURN / 4 - 1)) *
                                  4)) *
                bubble->width_swing;
            bubble->height +=
                sin(angle_radians((bubble->angles[1] & (ANGLE_TURN / 4 - 1)) *
                                  4)) *
                bubble->height_swing;
            bubble->angles[0] =
                (bubble->angles[0] + bubble->turns[0]) & (ANGLE_TURN - 1);
            bubble->angles[1] =
                (bubble->angles[1] + bubble->turns[1]) & (ANGLE_TURN - 1);
            bubble->age++;
        } else if (starts > 0) {
            bubble_start(request, bubble, origin);
            starts--;
        }
    }
}

#define BUBBLES_SORT_KEY 50

// queue the water fog and bubble draws on the last step of the frame.
// choose the mesh and first part's pass by camera depth only if at least
// one command slot remains after queueing
void bubbles_queue(BblEntry *entry, BblRequest *request, Stage *stage,
                   int stage_index, int index)
{
    // @hack spelling: node comes from stage->pieces[index] before the code
    // takes and tests piece. reading piece->node can wait until after the test
    ModelNode *node = stage->pieces[index].node;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (steps_left().count) {
        return;
    }
    PassStates *states =
        pass_states_find_or_add(&node->states, PASS_STATES_MESH);
    if (!states) {
        return;
    }
    // @bug memory: state_commands_take(0) reserves no space for the three
    // writes. with one or two slots left, they overwrite the first PassStates
    StateCommand *command = state_commands_take(0);
    if (!command) {
        return;
    }
    switch (request->kind) {
    case BUBBLES_SMALL:
    case BUBBLES_LARGE:
    case BUBBLES_LARGE_FAST:
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(camera_fog_apply);
        command->second = (StateWord)request;
        command->next = states->before;
        states->before = command;
        command++;
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first = (StateWord)STATE_MATERIAL_CALLBACK(bubbles_draw);
        command->second = (StateWord)request;
        command->next = states->draw;
        states->draw = command;
        command++;
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(camera_fog_restore);
        command->second = (StateWord)request;
        command->next = states->after;
        states->after = command;
        command++;
        break;
    case BUBBLES_SMALL_LEAN_FIRST:
    case BUBBLES_LARGE_LEAN_FIRST:
    case BUBBLES_LARGE_FAST_LEAN_FIRST:
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(camera_fog_apply);
        command->second = (StateWord)request;
        command->next = states->before;
        states->before = command;
        command++;
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first =
            (StateWord)STATE_MATERIAL_CALLBACK(bubbles_draw_leaning_first);
        command->second = (StateWord)request;
        command->next = states->draw;
        states->draw = command;
        command++;
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(camera_fog_restore);
        command->second = (StateWord)request;
        command->next = states->after;
        states->after = command;
        command++;
        break;
    case BUBBLES_SMALL_LEAN_SECOND:
    case BUBBLES_LARGE_LEAN_SECOND:
    case BUBBLES_LARGE_FAST_LEAN_SECOND:
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(camera_fog_apply);
        command->second = (StateWord)request;
        command->next = states->before;
        states->before = command;
        command++;
        command->kind = STATE_CALL_WITH_MATERIAL;
        command->stage = STATE_STAGE_MATERIAL;
        command->first =
            (StateWord)STATE_MATERIAL_CALLBACK(bubbles_draw_leaning_second);
        command->second = (StateWord)request;
        command->next = states->draw;
        states->draw = command;
        command++;
        command->kind = STATE_CALL;
        command->stage = STATE_STAGE_NONE;
        command->first = (StateWord)STATE_CALLBACK(camera_fog_restore);
        command->second = (StateWord)request;
        command->next = states->after;
        states->after = command;
        command++;
        break;
    }
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
    if (state_command_count >= STATE_COMMANDS) {
        return;
    }
    Mesh *mesh = model_file_mesh(stage->model->file, piece->mesh);
    MeshPart *part =
        &model_file_mesh(stage->model->file, piece->mesh)->parts[0];
    if (camera_is_underwater()) {
        mesh->passes = MESH_PASS_FAR;
        part->pass = MESH_PASS_FAR;
        part->sort_key = 0;
    } else {
        mesh->passes = MESH_PASS_MIDDLE;
        part->pass = MESH_PASS_MIDDLE;
        part->sort_key = BUBBLES_SORT_KEY;
    }
}

// draw camera-facing strips for live bubbles below top. each pass draws the
// previous strip, leaving the final one to the part's own draw. with no live
// bubbles in range, that draw uses the node matrix.
//
// alternate two matrices because world_set_cached compares addresses. leave
// fog enabled and the first unused texture stage disabled
void bubbles_draw(void *data, Material *material)
{
    BblRequest *request = (BblRequest *)data;
    BblEntry *entry = request->entry;
    Vector in_frame;
    point_transform(&in_frame.x, &request->position.x,
                    &map_frames[map_frame_current].from_world);
    float top = request->top - in_frame.y;
    unsigned int texture_stage = material->stage_count;
    if (texture_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(texture_stage, 0);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    render_state_set_cached_inline(D3DRS_FOGENABLE, TRUE);
    // @bug memory: state_cache retains a stack address. after an even number
    // of visible bubbles the next part can reuse that address and draw its
    // first bubble at the previous part's last position
    __declspec(align(16)) Matrix matrices[2];
    int which = 0;
    unsigned int i = 0;
    Bubble *bubble = entry->bubbles;
    for (; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit && top > bubble->position.y) {
            Matrix *matrix = &matrices[which];
            which ^= 1;
            matrix_copy(matrix, &camera_matrices.rotation);
            matrix->m[12] = bubble->position.x + request->position.x;
            matrix->m[13] = bubble->position.y + request->position.y;
            matrix->m[14] = bubble->position.z + request->position.z;
            matrix_scale_xy_in(matrix, bubble->width, bubble->height);
            world_set_cached(matrix);
            // @bug logic: the break doesn't move past this bubble, so the loop
            // below draws it twice
            break;
        }
    }
    for (; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit && top > bubble->position.y) {
            D3DDevice_DrawIndexedVertices(
                D3DPT_TRIANGLESTRIP, material->index_bytes >> 1,
                MATERIAL_INDICES(material->run->indices, material->index_offset,
                                 material->index_bytes));
            Matrix *matrix = &matrices[which];
            which ^= 1;
            matrix_copy(matrix, &camera_matrices.rotation);
            matrix->m[12] = bubble->position.x + request->position.x;
            // @hack redundant: a barrier between the first two stores
            _WriteBarrier();
            matrix->m[13] = bubble->position.y + request->position.y;
            float &z = matrix->m[14];
            z = bubble->position.z + request->position.z;
            float height = bubble->height;
            float width = bubble->width;
            matrix->m[0] *= width;
            matrix->m[4] = (((matrix->m[4] * height)));
            matrix->m[1] *= width;
            matrix->m[5] = (matrix->m[5] * height);
            matrix->m[2] *= width;
            matrix->m[6] *= height;
            world_set_cached(matrix);
        }
    }
}

// bubbles_draw with each bubble moved along bubble_lean_first, in x and z
// alone. the move is the bubble's height above request's position times
// bubble_lean_first_scale, times a factor. the factor is 1 where the bubble is
// bubble_lean_first_height above the lowest start, and less above and below
void bubbles_draw_leaning_first(void *data, Material *material)
{
    BblRequest *request = (BblRequest *)data;
    BblEntry *entry = request->entry;
    Vector in_frame;
    unsigned char frame = map_frame_current;
    point_transform(&in_frame.x, &request->position.x,
                    &map_frames[frame].from_world);
    float top = request->top - in_frame.y;
    Vector lean;
    floats4_transform(&lean.x, &bubble_lean_first.x,
                      &map_frames[frame].to_world);
    lean.x *= bubble_lean_first_scale;
    lean.y *= bubble_lean_first_scale;
    lean.z *= bubble_lean_first_scale;
    unsigned int texture_stage = material->stage_count;
    if (texture_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(texture_stage, 0);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    render_state_set_cached_inline(D3DRS_FOGENABLE, TRUE);
    // @bug memory: the next part's first draw may be at the last bubble's
    // place, as in bubbles_draw
    __declspec(align(16)) Matrix matrices[2];
    int which = 0;
    unsigned int i = 0;
    Bubble *bubble = entry->bubbles;
    for (; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit && top > bubble->position.y) {
            Matrix *matrix = &matrices[which];
            which ^= 1;
            matrix_copy(matrix, &camera_matrices.rotation);
            matrix->m[12] = bubble->position.x + request->position.x;
            matrix->m[13] = bubble->position.y + request->position.y;
            matrix->m[14] = bubble->position.z + request->position.z;
            float below = (bubble_lean_first_height - bubble->position.y -
                           request->radius) /
                          bubble_lean_first_height;
            float factor = 1.0F - below * below;
            matrix->m[12] += bubble->position.y * factor * lean.x;
            matrix->m[14] += bubble->position.y * factor * lean.z;
            matrix_scale_xy_in(matrix, bubble->width, bubble->height);
            world_set_cached(matrix);
            // @bug logic: as in bubbles_draw, this bubble is drawn twice
            break;
        }
    }
    for (; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit && top > bubble->position.y) {
            D3DDevice_DrawIndexedVertices(
                D3DPT_TRIANGLESTRIP, material->index_bytes >> 1,
                MATERIAL_INDICES(material->run->indices, material->index_offset,
                                 material->index_bytes));
            Matrix *matrix = &matrices[which];
            which ^= 1;
            matrix_copy(matrix, &camera_matrices.rotation);
            float &x = matrix->m[12];
            x = bubble->position.x + request->position.x;
            matrix->m[13] = bubble->position.y + request->position.y;
            matrix->m[14] = bubble->position.z + request->position.z;
            float below = (bubble_lean_first_height - bubble->position.y -
                           request->radius) /
                          bubble_lean_first_height;
            float factor = (1.0F - below * below);
            x += bubble->position.y * factor * lean.x;
            matrix->m[14] += bubble->position.y * factor * lean.z;
            float height = bubble->height;
            float width = bubble->width;
            matrix->m[0] *= width;
            matrix->m[4] = (matrix->m[4] * height);
            matrix->m[1] *= width;
            matrix->m[5] = (matrix->m[5] * height);
            matrix->m[2] *= width;
            matrix->m[6] *= height;
            world_set_cached(matrix);
        }
    }
}

// bubbles_draw_leaning_first with bubble_lean_second, its scale and its
// height
void bubbles_draw_leaning_second(void *data, Material *material)
{
    BblRequest *request = (BblRequest *)data;
    BblEntry *entry = request->entry;
    Vector in_frame;
    unsigned char frame = map_frame_current;
    point_transform(&in_frame.x, &request->position.x,
                    &map_frames[frame].from_world);
    float top = request->top - in_frame.y;
    Vector lean;
    floats4_transform(&lean.x, &bubble_lean_second.x,
                      &map_frames[frame].to_world);
    lean.x *= bubble_lean_second_scale;
    lean.y *= bubble_lean_second_scale;
    lean.z *= bubble_lean_second_scale;
    unsigned int texture_stage = material->stage_count;
    if (texture_stage < D3DTSS_MAXSTAGES) {
        texture_set_cached(texture_stage, 0);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(texture_stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    render_state_set_cached_inline(D3DRS_FOGENABLE, TRUE);
    // @bug memory: the next part's first draw may be at the last bubble's
    // place, as in bubbles_draw
    __declspec(align(16)) Matrix matrices[2];
    int which = 0;
    unsigned int i = 0;
    Bubble *bubble = entry->bubbles;
    for (; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit && top > bubble->position.y) {
            Matrix *matrix = &matrices[which];
            which ^= 1;
            matrix_copy(matrix, &camera_matrices.rotation);
            matrix->m[12] = bubble->position.x + request->position.x;
            matrix->m[13] = bubble->position.y + request->position.y;
            matrix->m[14] = bubble->position.z + request->position.z;
            float below = (bubble_lean_second_height - bubble->position.y -
                           request->radius) /
                          bubble_lean_second_height;
            float factor = 1.0F - below * below;
            matrix->m[12] += bubble->position.y * factor * lean.x;
            matrix->m[14] += bubble->position.y * factor * lean.z;
            matrix_scale_xy_in(matrix, bubble->width, bubble->height);
            world_set_cached(matrix);
            // @bug logic: as in bubbles_draw, this bubble is drawn twice
            break;
        }
    }
    for (; i < request->count; i++, bubble++) {
        if (bubble->age < request->age_limit && top > bubble->position.y) {
            D3DDevice_DrawIndexedVertices(
                D3DPT_TRIANGLESTRIP, material->index_bytes >> 1,
                MATERIAL_INDICES(material->run->indices, material->index_offset,
                                 material->index_bytes));
            Matrix *matrix = &matrices[which];
            which ^= 1;
            matrix_copy(matrix, &camera_matrices.rotation);
            // @hack spelling: x, the factor and the scale as in
            // bubbles_draw_leaning_first
            float &x = matrix->m[12];
            x = bubble->position.x + request->position.x;
            matrix->m[13] = bubble->position.y + request->position.y;
            matrix->m[14] = bubble->position.z + request->position.z;
            float below = (bubble_lean_second_height - bubble->position.y -
                           request->radius) /
                          bubble_lean_second_height;
            float factor = (1.0F - below * below);
            x += bubble->position.y * factor * lean.x;
            matrix->m[14] += bubble->position.y * factor * lean.z;
            float height = bubble->height;
            float width = bubble->width;
            matrix->m[0] *= width;
            matrix->m[4] = (matrix->m[4] * height);
            matrix->m[1] *= width;
            matrix->m[5] = (matrix->m[5] * height);
            matrix->m[2] *= width;
            matrix->m[6] *= height;
            world_set_cached(matrix);
        }
    }
}

// save the fog states before drawing the node. camera_water_fog supplies
// underwater fog only when the camera is above water
void camera_fog_apply(void)
{
    render_state_get(D3DRS_FOGENABLE, &camera_fog_kept_enable);
    render_state_get(D3DRS_FOGTABLEMODE, &camera_fog_kept_mode);
    render_state_get(D3DRS_FOGCOLOR, &camera_fog_kept_color);
    render_state_get(D3DRS_FOGSTART, &camera_fog_kept_start);
    render_state_get(D3DRS_FOGEND, &camera_fog_kept_end);
    render_state_get(D3DRS_FOGDENSITY, &camera_fog_kept_density);
    Fog *fog = camera_water_fog(WATER_FOG_UNDER);
    if (!fog) {
        return;
    }
    render_state_set_cached_inline(D3DRS_FOGENABLE, TRUE);
    fog_states_set(fog);
}

// a STATE_CALL after the node's draw
void camera_fog_restore(void)
{
    render_state_set_cached_inline(D3DRS_FOGENABLE, camera_fog_kept_enable);
    render_state_set_cached_inline(D3DRS_FOGTABLEMODE, camera_fog_kept_mode);
    render_state_set_cached_inline(D3DRS_FOGCOLOR, camera_fog_kept_color);
    render_state_set_cached_inline(D3DRS_FOGSTART, camera_fog_kept_start);
    render_state_set_cached_inline(D3DRS_FOGEND, camera_fog_kept_end);
    render_state_set_cached_inline(D3DRS_FOGDENSITY, camera_fog_kept_density);
}
