#include <math.h>
#include <string.h>
#include "actor/actor.h"
#include "actor/command_codes.h"
#include "actor/commands.h"
#include "actor/sequence.h"
#include "camera/view.h"
#include "item/unit.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "render/mesh_queue.h"
#include "render/texture_animation.h"
#include "system/main.h"
#include "unit/unit.h"

#define ACTOR_COUNT_ALL UNITS // combined count across units
#define ACTOR_SCRIPT_NONE 0 // inactive script slot

// drawing state saved by the last update
struct ActorMesh {
    unsigned char shown;
    char pad_1[3];
    Model *model; // null until the first update with a model and node
    int mesh_index;
    float alpha; // after fades
    int unk_10; // always zero, unused
    char pad_14[0xc];
    Matrix matrix;
};

struct ActorSlot {
    Sequence script;
    char pad_1c[4];
    Actor actor;
    ActorMesh mesh;
};

struct ActorCount {
    unsigned short running; // active scripts
    unsigned short taken;
};

typedef int (*ActorCommand)(Actor *actor, void *record, unsigned short count);

void actor_inherit(Actor *actor);
int actor_frame_step(Actor *actor);
void actor_scale_tween_step(Actor *actor);
void actor_face_camera(Actor *actor);
void camera_turn_tilt_from(const Vector *from, float *tilt, float *turn);
void actor_release(ActorSlot *slot);
float ease_share(float p, unsigned short ease);
static int actor_command_nothing(Actor *actor, void *record,
                                 unsigned short count);

static inline void actor_mesh_reset(ActorMesh *mesh)
{
    mesh->shown = 0;
    mesh->model = 0;
    mesh->mesh_index = 0;
    mesh->alpha = 1.0F;
    mesh->unk_10 = 0;
    matrix_copy_inline(&mesh->matrix, &matrix_base);
}

static inline Unit *unit_carrier_or_self(Unit *unit)
{
    if (unit->family == UNIT_ITEM) {
        return item_unit_carrier_or_owner(unit);
    }
    if (unit->carrier != UNIT_NONE) {
        return &units[unit->carrier];
    }
    return unit;
}

static inline float radians_whole_angle(float radians)
{
    return ANGLE_RADIANS((short)angle_from_radians(radians));
}

static inline void matrix_rows_rotate_radians_aliased(Matrix *matrix, int row,
                                                      int other, float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    float *elements = matrix->m;
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = elements[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + (x * c);
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    elements[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = (-s) * x + (matrix->m[other] * c);
    matrix->m[other + 1] = (-s) * y + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = (-s) * z + (matrix->m[other + 2] * c);
}
static __forceinline void
matrix_rows_rotate_radians_parenthesized(Matrix *matrix, int row, int other,
                                         float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    float x = matrix->m[row];
    float y = matrix->m[row + 1];
    float z = matrix->m[row + 2];
    matrix->m[row] = (matrix->m[other] * s) + (x * c);
    matrix->m[row + 1] = (matrix->m[other + 1] * s) + (y * c);
    matrix->m[row + 2] = (matrix->m[other + 2] * s) + (z * c);
    matrix->m[other] = (-s) * x + (matrix->m[other] * c);
    matrix->m[other + 1] = (-s) * y + (matrix->m[other + 1] * c);
    matrix->m[other + 2] = (-s) * z + (matrix->m[other + 2] * c);
}
static inline void matrix_rotate_x_radians_aliased(float radians)
{
    float s, c;
    sin_cos_single(radians, &s, &c);
    float *elements = matrix_current.m;
    float x = matrix_current.m[4];
    float y = matrix_current.m[5];
    float z = matrix_current.m[6];
    matrix_current.m[4] = (elements[8] * s) + (x * c);
    matrix_current.m[5] = (elements[9] * s) + (y * c);
    matrix_current.m[6] = (elements[10] * s) + (z * c);
    elements[8] = (-s) * x + (elements[8] * c);
    elements[9] = (-s) * y + (elements[9] * c);
    float z_back = (-s) * z;
    elements[10] = z_back + elements[10] * c;
}
static inline void matrix_translate_z_first(const float *offset)
{
    float z = offset[2];
    float y = offset[1];
    float x = offset[0];
    float *m = matrix_current.m;
    float z0 = (m[8] * z);
    m[12] = (z0 + m[4] * y) + m[0] * x + m[12];
    float z1 = m[9] * z;
    m[13] = (z1 + m[5] * y) + m[1] * x + m[13];
    float z2 = m[10] * z;
    m[14] = (z2 + m[6] * y) + m[2] * x + m[14];
}

// indexed by ActorCommandCode
ActorCommand actor_commands[ACTOR_COMMANDS] = {
    (ActorCommand)actor_end,
    (ActorCommand)actor_child_queue,
    (ActorCommand)actor_part_select,
    (ActorCommand)actor_word_set,
    (ActorCommand)actor_word_copy,
    (ActorCommand)actor_words_add,
    (ActorCommand)actor_words_subtract,
    (ActorCommand)actor_words_divide,
    (ActorCommand)actor_words_remainder,
    (ActorCommand)actor_word_random,
    (ActorCommand)actor_unsigned_word_set,
    (ActorCommand)actor_unsigned_word_copy,
    (ActorCommand)actor_unsigned_words_add,
    (ActorCommand)actor_unsigned_words_subtract,
    (ActorCommand)actor_unsigned_words_divide,
    (ActorCommand)actor_unsigned_words_remainder,
    (ActorCommand)actor_unsigned_word_random,
    (ActorCommand)actor_variable_set,
    (ActorCommand)actor_variable_copy,
    (ActorCommand)actor_variable_root,
    (ActorCommand)actor_variables_add,
    (ActorCommand)actor_variables_subtract,
    (ActorCommand)actor_variables_multiply,
    (ActorCommand)actor_variables_divide,
    (ActorCommand)actor_variable_random,
    (ActorCommand)actor_point_set,
    (ActorCommand)actor_point_set_variables,
    (ActorCommand)actor_point_copy,
    (ActorCommand)actor_points_add,
    (ActorCommand)actor_points_subtract,
    (ActorCommand)actor_points_multiply,
    (ActorCommand)actor_point_scale,
    (ActorCommand)actor_point_divide,
    (ActorCommand)actor_point_dot,
    (ActorCommand)actor_points_cross,
    (ActorCommand)actor_model_set,
    (ActorCommand)actor_place_set,
    (ActorCommand)actor_facing_set,
    (ActorCommand)actor_facing_clear,
    (ActorCommand)actor_animate_set,
    (ActorCommand)actor_scale_set,
    (ActorCommand)actor_scale_tween,
    (ActorCommand)actor_alpha_set,
    (ActorCommand)actor_alpha_tween,
    (ActorCommand)actor_move_test,
    (ActorCommand)actor_camera_shake,
    (ActorCommand)actor_point_random_circle,
    (ActorCommand)actor_point_toward,
    (ActorCommand)actor_segment_hit,
    (ActorCommand)actor_other_select_carrier,
    (ActorCommand)actor_matrix_reset,
    (ActorCommand)actor_matrix_copy,
    (ActorCommand)actor_matrix_copy_rotation,
    (ActorCommand)actor_matrix_turn_x,
    (ActorCommand)actor_matrix_turn_y,
    (ActorCommand)actor_matrix_turn_z,
    (ActorCommand)actor_matrix_turn_xyz,
    (ActorCommand)actor_matrix_turn_zyx,
    (ActorCommand)actor_point_transform,
    (ActorCommand)actor_matrices_multiply,
    (ActorCommand)actor_matrices_multiply_rotation,
    (ActorCommand)actor_matrix_angles,
    (ActorCommand)actor_point_component,
    (ActorCommand)actor_word_from_variable,
    (ActorCommand)actor_variable_from_word,
    (ActorCommand)actor_point_random_cone,
    (ActorCommand)actor_variables_max,
    (ActorCommand)actor_variables_min,
    (ActorCommand)actor_buffered_set,
    (ActorCommand)actor_inherit_set,
    (ActorCommand)actor_inherit_clear,
    (ActorCommand)actor_variable_sin_cos,
    (ActorCommand)actor_variable_from_angle,
    (ActorCommand)actor_rumble_start,
    (ActorCommand)actor_point_random_sphere,
    (ActorCommand)actor_point_normalize,
    (ActorCommand)actor_sound_start,
    actor_command_nothing,
    actor_command_nothing,
    actor_command_nothing,
    actor_command_nothing,
    (ActorCommand)actor_distance_fade_set,
    (ActorCommand)actor_unsigned_words_multiply,
    (ActorCommand)actor_words_multiply,
    (ActorCommand)actor_other_select,
    (ActorCommand)actor_load_limit_set,
    (ActorCommand)actor_draw_limit_set,
    (ActorCommand)actor_angle_from_cosine,
    (ActorCommand)actor_tint,
    (ActorCommand)actor_decal_ahead,
    (ActorCommand)actor_words_compare,
    (ActorCommand)actor_unsigned_words_compare,
    (ActorCommand)actor_variables_compare,
    (ActorCommand)actor_unit_routine_start,
    (ActorCommand)actor_scroll_reset,
};

ActorSlot actor_slots[ACTORS];

PendingTake actor_pending_takes[ACTOR_PENDING_TAKES];

// indexed by the originating unit
ActorCount actor_counts[ACTOR_COUNT_ALL + 1];

int actor_pending_take_count = 0;

int actors_taken_most; // peak simultaneous actors, unused

void __stdcall actor_init(Actor *actor, Unit *unit, Unit *model_unit,
                          unsigned short id, short argument)
{
    actor->unit = unit;
    actor->model_unit = model_unit;
    actor->other = 0;
    actor->model = 0;
    actor->node = 0;
    actor->id = id;
    actor->argument = argument;
    actor->life = ACTOR_LIFE_ENDLESS;
    actor->load_limit = 0;
    actor->draw_limit = 0;
    actor->owners = ACTOR_OWNED_BY_UNIT;
    actor->animate = 0;
    actor->buffered = 0;
    actor->parent = 0;
    actor->inherit = 0;
    actor->frame = ACTOR_NO_FRAME;
    actor->frame_start = ACTOR_NO_FRAME;
    actor->frame_end = ACTOR_NO_FRAME;
    actor->frame_mode = actor->frame_steps = 0;
    actor->frame_tick = 0;
    actor->place_kind = 0;
    actor->turn_kind = 0;
    actor->place_part = ACTOR_NO_PART;
    actor->turn_part = ACTOR_NO_PART;
    for (int i = ACTOR_POSITION; i <= ACTOR_ACCELERATION; i++) {
        actor->points[i][0] = 0.0F;
        actor->points[i][1] = 0.0F;
        actor->points[i][2] = 0.0F;
        actor->points[i][3] = 1.0F;
    }
    for (int i = ACTOR_ANGLES; i <= ACTOR_SPIN_RATE; i++) {
        actor->points[i][0] = actor->points[i][1] = actor->points[i][2] = 0.0F;
    }
    actor->facing = 0;
    actor->facing_turns = 0;
    actor->points[ACTOR_SCALE][0] = 1.0F;
    actor->points[ACTOR_SCALE][1] = 1.0F;
    actor->points[ACTOR_SCALE][2] = 1.0F;
    actor->points[ACTOR_SCALE][3] = 1.0F;
    actor->points[ACTOR_SCALE_FROM][0] = 1.0F;
    actor->points[ACTOR_SCALE_FROM][1] = 1.0F;
    actor->points[ACTOR_SCALE_FROM][2] = 1.0F;
    actor->points[ACTOR_SCALE_FROM][3] = 1.0F;
    actor->points[ACTOR_SCALE_CHANGE][0] = 0.0F;
    actor->points[ACTOR_SCALE_CHANGE][1] = 0.0F;
    actor->points[ACTOR_SCALE_CHANGE][2] = 0.0F;
    actor->points[ACTOR_SCALE_CHANGE][3] = 1.0F;
    actor->scale_ease = actor->scale_steps = 0;
    actor->scale_step = 0;
    actor->alpha = 1.0F;
    actor->alpha_from = 1.0F;
    actor->alpha_to = 1.0F;
    actor->alpha_ease = actor->alpha_steps = 0;
    actor->alpha_step = 0;
    actor->fade_unit = 0;
    actor->fade_far = 0.0F;
    actor->fade_near = 1.0F;
    actor->fade = 0;
    for (int i = 0; i < sizeof(actor->values) / sizeof(actor->values[0]); i++) {
        actor->values[i] = 0.0F;
    }
}

bool actor_place(Actor *actor)
{
    bool placed;
    memset(&placed, true, sizeof(placed));
    matrix_load_base();
    if (actor->place_kind) {
        goto place;
    }
    if (actor->turn_kind) {
        goto place;
    }
    return placed;

place:
    Unit *place_unit = actor_unit(actor, actor->place_kind);
    Unit *turn_unit = actor_unit(actor, actor->turn_kind);
    if (place_unit || turn_unit) {
        // @hack redundant: selector zero already resolves to null
        if (turn_unit && actor->turn_kind) {
            matrix_copy_rotation(matrix_current.m, turn_unit->matrices[0].m);
        }
        if (place_unit && actor->place_kind) {
            matrix_move(place_unit->position);
        }
        // @bug memory: when only one unit selector resolves, specifying a part
        // for the other dereferences a null unit
        short place_part = actor->place_part;
        if (place_part != ACTOR_NO_PART) {
            if (place_unit->part_used[place_part]) {
                matrix_translate(
                    &place_unit->matrices[UNIT_OWN_MATRICES + place_part]
                         .m[12]);
            } else {
                placed = false;
            }
        }
        short turn_part = actor->turn_part;
        if (turn_part == ACTOR_NO_PART) {
            return placed;
        }
        if (turn_unit->part_used[turn_part]) {
            matrix_multiply_rotation(
                matrix_current.m, matrix_current.m,
                turn_unit->matrices[UNIT_OWN_MATRICES + turn_part].m);
        } else {
            return false;
        }
    }
    return placed;
}

int actor_command_run(void *actor, SequenceOp *op)
{
    if (op->code < ACTOR_COMMANDS) {
        unsigned short count = op->count;
        int code = op->code;
        return actor_commands[code]((Actor *)actor, op + 1, count);
    }
    return SEQUENCE_STOP;
}

void actors_reset(void)
{
    ActorSlot *slot = actor_slots;
    for (int i = 0; i < ACTORS; i++, slot++) {
        slot->actor.unit = 0;
        actor_mesh_reset(&slot->mesh);
        slot->script.state = ACTOR_SCRIPT_NONE;
        slot->script.wait = 0;
        slot->script.repeats = 0;
        slot->script.loop = 0;
        slot->script.arg = 0;
        slot->script.start = 0;
        slot->script.at = 0;
        slot->script.handler = actor_command_run;
    }
    ActorCount *count = actor_counts;
    for (int i = 0; i <= ACTOR_COUNT_ALL; i++, count++) {
        count->running = 0;
        count->taken = 0;
    }
    actor_pending_take_count = 0;
}

bool actor_start(Unit *unit, unsigned short id, short argument)
{
    return actor_take(unit, id, argument, 0, 0) != 0;
}

Actor *actor_take(Unit *unit, unsigned short id, short argument, Actor *parent,
                  short inherit_all)
{
    ActorSlot *slot = actor_slots;
    // @hack link: increment slot in the for loop and i in its body. a while
    // loop changes how callers pass arguments to actor_take
    for (int i = 0; slot->actor.unit; slot++) {
        if (++i == ACTORS) {
            return 0;
        }
    }
    Unit *model_unit = unit;
    if (!unit->model) {
        model_unit = unit_carrier_or_self(model_unit);
        if (!model_unit || !model_unit->model) {
            return 0;
        }
    }
    SequenceOp *script =
        (SequenceOp *)model_file_find_id(model_unit->model->file, id);
    if (!script) {
        model_unit = unit_carrier_or_self(model_unit);
        if (!model_unit || !model_unit->model) {
            return 0;
        }
        script = (SequenceOp *)model_file_find_id(model_unit->model->file, id);
        if (!script) {
            return 0;
        }
    }
    Actor *actor = &slot->actor;
    actor_init(actor, unit, model_unit, id, argument);
    // actors_reset installs the handler
    if (slot->script.state == SEQUENCE_RUNNING || !slot->script.handler) {
        actor->unit = 0;
        slot->mesh.model = 0;
        return 0;
    }
    slot->script.state = SEQUENCE_RUNNING;
    slot->script.wait = 0;
    slot->script.repeats = 0;
    slot->script.loop = 0;
    slot->script.arg = actor;
    slot->script.start = script;
    slot->script.at = script;
    actor_mesh_reset(&slot->mesh);
    if (parent) {
        actor->parent = parent;
        actor->inherit = inherit_all ? ACTOR_INHERIT_ALL : 0;
    }
    actor_counts[ACTOR_COUNT_ALL].running++;
    actor_counts[ACTOR_COUNT_ALL].taken++;
    ActorCount *count = &actor_counts[unit - units];
    count->running++;
    count->taken++;
    return actor;
}

int actors_release_unit(Unit *unit)
{
    int freed = 0;
    ActorSlot *slot = actor_slots;
    for (int left = actor_counts[ACTOR_COUNT_ALL].taken; left; left--, slot++) {
        while (!slot->actor.unit) {
            slot++;
        }
        if (slot->actor.model_unit == unit ||
            ((slot->actor.owners & ACTOR_OWNED_BY_UNIT) &&
             slot->actor.unit == unit) ||
            ((slot->actor.owners & ACTOR_OWNED_BY_OTHER) &&
             slot->actor.other == unit)) {
            actor_release(slot);
            freed++;
        }
    }
    return freed;
}

void actor_pending_takes_run(void)
{
    PendingTake *take = actor_pending_takes;
    while (actor_pending_take_count) {
        actor_take(take->unit, take->id, take->argument, take->parent,
                   take->inherit_all);
        take++;
        actor_pending_take_count--;
    }
}

void actor_scripts_step(void)
{
    ActorSlot *slot = actor_slots;
    for (int left = actor_counts[ACTOR_COUNT_ALL].running; left;
         left--, slot++) {
        while (slot->script.state == ACTOR_SCRIPT_NONE) {
            slot++;
        }
        // @hack redundant: the loop only visits running scripts and
        // sequence_step returns the new state, so both state checks repeat
        // known results
        if (slot->script.state != SEQUENCE_ENDED &&
            sequence_step(&slot->script) == SEQUENCE_ENDED &&
            slot->script.state != ACTOR_SCRIPT_NONE) {
            actor_counts[ACTOR_COUNT_ALL].running--;
            actor_counts[slot->actor.unit - units].running--;
            slot->script.state = ACTOR_SCRIPT_NONE;
        }
    }
}

void actors_step(void)
{
    ActorSlot *slot = actor_slots;
    for (int left = actor_counts[ACTOR_COUNT_ALL].taken; left; left--, slot++) {
        for (; !slot->actor.unit; slot++)
            ;
        Actor *actor = &slot->actor;
        if (actor->parent && actor->inherit) {
            // @bug logic: reusing a freed parent slot makes this child inherit
            // from an unrelated actor
            if (!actor->parent->unit) {
                actor_release(slot);
                continue;
            }
            actor_inherit(actor);
        }
        if (actor->load_limit && actor->load_limit < system_state.cpu_load) {
            actor->life = 0;
        }
        if (actor->draw_limit &&
            100.0F * (mesh_draw_count_before * (1.0F / MESH_DRAWS)) >
                actor->draw_limit) {
            actor->life = 0;
        }
        if (actor->life == 0) {
            actor_release(slot);
            continue;
        }
        if (actor->life > 0) {
            actor->life--;
        }
        if (actor->model && actor->node) {
            slot->mesh.shown = 1;
            slot->mesh.model = actor->model;
            if (actor->frame_steps && actor_frame_step(actor)) {
                actor_release(slot);
                continue;
            }
            // @bug memory: advancing to a mesh without a node dereferences null
            slot->mesh.mesh_index = actor->node->mesh_index;
            if (actor->animate && actor->node->animations) {
                texture_animations_tick(actor->node->animations);
            }
        } else {
            slot->mesh.shown = 0;
        }
        if (actor->alpha_steps) {
            float share =
                ease_share((float)actor->alpha_step / (float)actor->alpha_steps,
                           actor->alpha_ease);
            float from = actor->alpha_from;
            actor->alpha = (((actor->alpha_to - from) * share)) + from;
            if (actor->alpha_step++ >= actor->alpha_steps) {
                actor->alpha_step = 0;
                if (actor->alpha_ease < ACTOR_EASE_REPEATING) {
                    actor->alpha_steps = 0;
                }
            }
        }
        slot->mesh.alpha = actor->alpha;
        if (actor->scale_steps) {
            actor_scale_tween_step(actor);
        }
        int i;
        float *spin = actor->points[ACTOR_SPIN];
        float *spin_rate = actor->points[ACTOR_SPIN_RATE];
        float (*acceleration)[4] = actor->points + ACTOR_ACCELERATION;
        spin_rate[0] = radians_whole_angle(spin_rate[0]);
        spin_rate[1] = radians_whole_angle(spin_rate[1]);
        spin_rate[2] = radians_whole_angle(spin_rate[2]);
        float *angles = actor->points[ACTOR_ANGLES];
        for (i = 0; i < 3; i++) {
            spin[i] += spin_rate[i];
        }
        spin[0] = radians_whole_angle(spin[0]);
        spin[1] = radians_whole_angle(spin[1]);
        spin[2] = radians_whole_angle(spin[2]);
        for (i = 0; i < 3; i++) {
            angles[i] += spin[i];
        }
        angles[0] = radians_whole_angle(angles[0]);
        angles[1] = radians_whole_angle(angles[1]);
        angles[2] = radians_whole_angle(angles[2]);
        actor->points[ACTOR_VELOCITY][0] +=
            actor->points[ACTOR_ACCELERATION][0];
        spin = &actor->points[ACTOR_ACCELERATION][1];
        __assume(spin != &actor->points[ACTOR_VELOCITY][1]);
        actor->points[ACTOR_VELOCITY][1] += *spin;
        spin = &actor->points[ACTOR_ACCELERATION][2];
        __assume(spin != &actor->points[ACTOR_VELOCITY][2]);
        actor->points[ACTOR_VELOCITY][2] += *spin;
        for (int i = 0; i < 3; i++) {
            acceleration[ACTOR_POSITION - ACTOR_ACCELERATION][i] +=
                actor->points[ACTOR_VELOCITY][i];
        }
        slot->mesh.unk_10 = 0;
        // @hack redundant: actor_place loads the base matrix again
        matrix_push_base_inline();
        // @bug memory: this overwrites shown. after losing its node an actor
        // can still queue the previous mesh and dereference null at
        // node->states
        slot->mesh.shown = actor_place(actor);
        matrix_translate_z_first(actor->points[ACTOR_POSITION]);
        if (actor->facing) {
            actor_face_camera(actor);
        }
        matrix_rows_rotate_radians_parenthesized(&matrix_current, MATRIX_ROW_X,
                                                 MATRIX_ROW_Y, angles[2]);
        matrix_rows_rotate_radians_aliased(&matrix_current, MATRIX_ROW_Z,
                                           MATRIX_ROW_X, angles[1]);
        matrix_rotate_x_radians_aliased(angles[0]);
        matrix_scale_by(actor->points[ACTOR_SCALE]);
        matrix_copy_inline(&slot->mesh.matrix, &matrix_current);
        if (actor->fade) {
            float distance = vector_distance_inline(
                &camera.position, (Vector *)&slot->mesh.matrix.m[12]);
            float farness = (distance - actor->fade_near) /
                            (actor->fade_far - actor->fade_near);
            if (farness > 1.0F) {
                farness = 1.0F;
            } else if (farness < 0.0F) {
                farness = 0.0F;
            }
            slot->mesh.alpha *= farness;
        }
        if (actor->fade_unit) {
            Unit *fader = actor_unit(actor, actor->fade_unit);
            if (fader) {
                slot->mesh.alpha *= fader->alpha;
            }
        }
        matrix_stack_pop();
    }
}

void actor_inherit(Actor *actor)
{
    if (actor->inherit & ACTOR_INHERIT_OTHER) {
        actor->other = actor->parent->other;
    }
    if (actor->inherit & ACTOR_INHERIT_MODEL) {
        actor->model = actor->parent->model;
    }
    if (actor->inherit & ACTOR_INHERIT_NODE) {
        actor->node = actor->parent->node;
    }
    if (actor->inherit & ACTOR_INHERIT_OWNERS) {
        actor->owners = actor->parent->owners;
    }
    if (actor->inherit & ACTOR_INHERIT_ANIMATE) {
        actor->animate = actor->parent->animate;
    }
    if (actor->inherit & ACTOR_INHERIT_LIFE) {
        actor->life = actor->parent->life;
    }
    if (actor->inherit & ACTOR_INHERIT_FRAME) {
        actor->frame = actor->parent->frame;
    }
    if (actor->inherit & ACTOR_INHERIT_PLACE_KIND) {
        actor->place_kind = actor->parent->place_kind;
    }
    if (actor->inherit & ACTOR_INHERIT_TURN_KIND) {
        actor->turn_kind = actor->parent->turn_kind;
    }
    if (actor->inherit & ACTOR_INHERIT_PLACE_PART) {
        actor->place_part = actor->parent->place_part;
    }
    if (actor->inherit & ACTOR_INHERIT_TURN_PART) {
        actor->turn_part = actor->parent->turn_part;
    }
    if (actor->inherit & ACTOR_INHERIT_POSITION) {
        memcpy(actor->points[ACTOR_POSITION],
               actor->parent->points[ACTOR_POSITION], sizeof(actor->points[0]));
    }
    if (actor->inherit & ACTOR_INHERIT_TURNS) {
        memcpy(actor->points[ACTOR_ANGLES], actor->parent->points[ACTOR_ANGLES],
               sizeof(actor->points[0]));
        memcpy(actor->points[ACTOR_SPIN], actor->parent->points[ACTOR_SPIN],
               sizeof(actor->points[0]));
        memcpy(actor->points[ACTOR_SPIN_RATE],
               actor->parent->points[ACTOR_SPIN_RATE],
               sizeof(actor->points[0]));
        // @hack redundant: second copy of the spin rate
        memcpy(actor->points[ACTOR_SPIN_RATE],
               actor->parent->points[ACTOR_SPIN_RATE],
               sizeof(actor->points[0]));
    }
    if (actor->inherit & ACTOR_INHERIT_SCALE) {
        memcpy(actor->points[ACTOR_SCALE], actor->parent->points[ACTOR_SCALE],
               sizeof(actor->points[0]));
        memcpy(actor->points[ACTOR_SCALE_FROM],
               actor->parent->points[ACTOR_SCALE_FROM],
               sizeof(actor->points[0]));
        memcpy(actor->points[ACTOR_SCALE_CHANGE],
               actor->parent->points[ACTOR_SCALE_CHANGE],
               sizeof(actor->points[0]));
        actor->scale_ease = actor->parent->scale_ease;
        actor->scale_steps = actor->parent->scale_steps;
        actor->scale_step = actor->parent->scale_step;
    }
    if (actor->inherit & ACTOR_INHERIT_FACING) {
        actor->facing = actor->parent->facing;
        actor->facing_turns = actor->parent->facing_turns;
    }
    if (actor->inherit & ACTOR_INHERIT_ALPHA) {
        actor->alpha_from = actor->parent->alpha_from;
        actor->alpha_to = actor->parent->alpha_to;
        actor->alpha_ease = actor->parent->alpha_ease;
        actor->alpha_steps = actor->parent->alpha_steps;
        actor->alpha_step = actor->parent->alpha_step;
    }
    if (actor->inherit & ACTOR_INHERIT_FADE) {
        actor->fade_far = actor->parent->fade_far;
        actor->fade_near = actor->parent->fade_near;
        actor->fade = actor->parent->fade;
    }
}

void actors_queue_meshes(void)
{
    int left = actor_counts[ACTOR_COUNT_ALL].taken;
    ActorSlot *slot = actor_slots;
    if (left > actors_taken_most) {
        actors_taken_most = left;
    }
    for (; left; left--, slot++) {
        while (!slot->actor.unit) {
            slot++;
        }
        if (!slot->mesh.shown || !slot->mesh.model) {
            continue;
        }
        Actor *actor = &slot->actor;
        if (actor->animate && actor->node && actor->node->animations) {
            texture_animations_queue(&actor->node->states,
                                     actor->node->animations);
        }
        mesh_queue(slot->mesh.model, actor->node->states, slot->mesh.mesh_index,
                   &slot->mesh.matrix, slot->mesh.alpha, DRAW_GROUP_FRAME);
        if (actor->buffered) {
            mesh_queue(slot->mesh.model, actor->node->states,
                       slot->mesh.mesh_index, &slot->mesh.matrix,
                       slot->mesh.alpha, DRAW_GROUP_BUFFER);
        }
    }
}

// return 1 when the animation ends the actor
int actor_frame_step(Actor *actor)
{
    if (actor->frame_tick != 0 && actor->frame_tick % actor->frame_steps == 0) {
        actor->frame++;
        if (actor->frame > actor->frame_end) {
            switch (actor->frame_mode) {
            case ACTOR_FRAMES_STOP:
                // @hack spelling: frame_end is cleared before frame_start, and
                // frame_steps before frame_mode, against field order
                actor->frame_end = 0;
                actor->frame_start = 0;
                actor->frame_steps = 0;
                actor->frame_mode = 0;
                actor->frame_tick = 0;
                break;
            case ACTOR_FRAMES_LOOP:
                actor->frame = actor->frame_start;
                break;
            case ACTOR_FRAMES_END:
                return 1;
            }
        }
        actor->node = model_node_first(actor->model, actor->frame);
    }
    actor->frame_tick++;
    return 0;
}

void actor_scale_tween_step(Actor *actor)
{
    Vector *change = (Vector *)actor->points[ACTOR_SCALE_CHANGE];
    Vector *from = (Vector *)actor->points[ACTOR_SCALE_FROM];
    Vector *scale = (Vector *)actor->points[ACTOR_SCALE];
    float share =
        ease_share((float)actor->scale_step / (float)actor->scale_steps,
                   actor->scale_ease);
    vector_scale(scale, change, share);
    vector_add(scale, scale, from);
    if (actor->scale_step++ >= actor->scale_steps) {
        actor->scale_step = 0;
        if (actor->scale_ease < ACTOR_EASE_REPEATING) {
            actor->scale_steps = 0;
        }
    }
}

void actor_face_camera(Actor *actor)
{
    Vector place;
    place.x = matrix_current.m[12];
    place.y = matrix_current.m[13];
    place.z = matrix_current.m[14];
    float turn;
    float tilt;
    camera_turn_tilt_from(&place, &tilt, &turn);
    matrix_load_base();
    if (actor->facing_turns & ACTOR_FACE_Y) {
        matrix_rotate_y_radians(turn);
    }
    if (actor->facing_turns & ACTOR_FACE_X) {
        matrix_rotate_x_radians(tilt);
    }
    if (actor->facing & ACTOR_FACE_Y) {
        matrix_rotate_y_radians(QUARTER_TURN_RADIANS);
    } else if (actor->facing & ACTOR_FACE_X) {
        matrix_rotate_x_radians(QUARTER_TURN_RADIANS);
    }
    matrix_move(&place.x);
}

// yaw then pitch, in radians, to aim local +z at the camera
void camera_turn_tilt_from(const Vector *from, float *tilt, float *turn)
{
    float dx = from->x - camera.position.x;
    float dy = from->y - camera.position.y;
    float dz = from->z - camera.position.z;
    float flat = sqrt(dz * dz + dx * dx);
    // @hack redundant: the normalized direction to the camera goes unused
    Vector toward;
    toward.x = camera.position.x - from->x;
    toward.y = camera.position.y - from->y;
    toward.z = camera.position.z - from->z;
    vector_normalize(&toward, &toward);
    if (0.0F == dx) {
        if (-dz >= 0.0F) {
            *turn = QUARTER_TURN_RADIANS;
        } else {
            *turn = -QUARTER_TURN_RADIANS;
        }
    } else {
        *turn = angle_radians((short)(atan2(-dz, dx) * RADIANS_TO_ANGLE));
    }
    *turn -= QUARTER_TURN_RADIANS;
    if (0.0F == flat) {
        *tilt = 0.0F;
    } else {
        *tilt = angle_radians((short)(atan2(dy, flat) * RADIANS_TO_ANGLE));
    }
}

void actor_release(ActorSlot *slot)
{
    if (slot->script.state != ACTOR_SCRIPT_NONE) {
        actor_counts[ACTOR_COUNT_ALL].running--;
        actor_counts[slot->actor.unit - units].running--;
        slot->script.state = ACTOR_SCRIPT_NONE;
    }
    actor_counts[ACTOR_COUNT_ALL].taken--;
    ActorCount *count = &actor_counts[slot->actor.unit - units];
    count->taken--;
    slot->actor.unit = 0;
    slot->mesh.model = 0;
}

float ease_share(float p, unsigned short ease)
{
    switch (ease) {
    case ACTOR_EASE_SQUARE:
        p = p * p;
        break;
    case ACTOR_EASE_ROOT:
        p = sqrt(p);
        break;
    case ACTOR_EASE_SINE:
        p = sin(p * TURN_RADIANS) * 0.5F;
        break;
    case ACTOR_EASE_COSINE:
        p = (1.0F - cos(p * TURN_RADIANS)) * 0.5F;
        break;
    }
    return p;
}

static int actor_command_nothing(Actor *actor, void *record,
                                 unsigned short count)
{
    return SEQUENCE_NEXT;
}
