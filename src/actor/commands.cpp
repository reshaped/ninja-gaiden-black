#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <d3d8.h>
#include "actor/actor.h"
#include "actor/commands.h"
#include "actor/operand.h"
#include "actor/sequence.h"
#include "camera/rig.h"
#include "collision/mesh.h"
#include "collision/probe.h"
#include "effect/decal.h"
#include "effect/kinds.h"
#include "file/loaded.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/float.h"
#include "math/float_word.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "render/texture_animation.h"
#include "sound/play.h"
#include "sound/table.h"
#include "system/main.h"
#include "unit/routine.h"
#include "unit/unit.h"

void actor_draw_tint(void *object);
void actor_draw_untint(void *object);
int actor_words_test(short *a, short *b, unsigned short test, int answer);
int actor_unsigned_words_test(unsigned short *a, unsigned short *b,
                              unsigned short test, int answer);

// with one operand both pointers refer to the same value
inline void actor_point_pair(Actor *actor, const ActorOperand *operands,
                             float *to[2], bool two)
{
    to[0] = actor->point(operands[0].kind, operands[0].index);
    if (two) {
        to[1] = actor->point(operands[1].kind, operands[1].index);
    } else {
        to[1] = to[0];
    }
}

static inline void actor_variable_pair(Actor *actor,
                                       const ActorOperand *operands,
                                       float *to[2], bool two)
{
    to[0] = actor->variable(operands[0].kind, operands[0].index);
    if (two) {
        to[1] = actor->variable(operands[1].kind, operands[1].index);
    } else {
        to[1] = to[0];
    }
}

// resolve a signed word or read an immediate from index
//
// @hack implicit: returning the address of the index parameter relies on forced
// inlining. the record itself also holds the index. arm64 takes the caller's
// index instead, which outlives the call
#ifdef NGB_ARM64
#define CALLER_INDEX const short &
#define CALLER_INDEX_ADDRESS(index) (short *)&index
#else
#define CALLER_INDEX short
#define CALLER_INDEX_ADDRESS(index) &index
#endif
static inline short *actor_word_or_index(Actor *actor, int kind,
                                         CALLER_INDEX index)
{
    if (kind == ACTOR_OPERAND_INDEX) {
        return CALLER_INDEX_ADDRESS(index);
    }
    return actor->word(kind, index);
}

// immediate operands point directly into the record
static inline const short *actor_operand_word(Actor *actor,
                                              const ActorOperand *operand)
{
    int kind = operand->kind;
    const short *index = &operand->index;
    if (kind == ACTOR_OPERAND_INDEX) {
        return index;
    }
    return actor->word(kind, *index);
}

int actor_end(Actor *actor)
{
    actor->life = 0;
    return SEQUENCE_STOP;
}

int actor_child_queue(Actor *actor, const ActorChild *record)
{
    short inherit_all = record->inherit_all;
    short argument = record->argument;
    unsigned short id = record->id;
    if (actor_pending_take_count <
        sizeof(actor_pending_takes) / sizeof(actor_pending_takes[0])) {
        PendingTake *take = &actor_pending_takes[actor_pending_take_count++];
        // @hack spelling: store parent after unit and id despite field order
        take->unit = actor->unit;
        take->id = id;
        take->parent = actor;
        take->inherit_all = inherit_all;
        take->argument = argument;
    }
    return SEQUENCE_NEXT;
}

int actor_part_select(Actor *actor, const ActorOperand *operand)
{
    int kind = operand->kind;
    short index = operand->index;
    actor_operand_part = *actor_word_or_index(actor, kind, index);
    return SEQUENCE_NEXT;
}

int actor_buffered_set(Actor *actor, const unsigned char *on)
{
    actor->buffered = *on;
    return SEQUENCE_NEXT;
}

int actor_word_set(Actor *actor, const ActorWordValue *record)
{
    short *word = actor->word(record->to.kind, record->to.index);
    if (word) {
        *word = record->value;
    }
    return SEQUENCE_NEXT;
}

int actor_word_copy(Actor *actor, const ActorOperand *operands)
{
    short *to = actor->word(operands[0].kind, operands[0].index);
    if (to) {
        *to = *actor->word(operands[1].kind, operands[1].index);
    }
    return SEQUENCE_NEXT;
}

int actor_words_add(Actor *actor, const ActorOperand *operands,
                    unsigned short count)
{
    short *words[3];
    actor_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] + *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_words_subtract(Actor *actor, const ActorOperand *operands,
                         unsigned short count)
{
    short *words[3];
    actor_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] - *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_words_multiply(Actor *actor, const ActorOperand *operands,
                         unsigned short count)
{
    short *words[3];
    actor_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] * *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_words_divide(Actor *actor, const ActorOperand *operands,
                       unsigned short count)
{
    short *words[3];
    actor_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] / *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_words_remainder(Actor *actor, const ActorOperand *operands,
                          unsigned short count)
{
    short *words[3];
    actor_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] % *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_word_random(Actor *actor, const ActorWordRange *record)
{
    short *word = actor->word(record->to.kind, record->to.index);
    if (word) {
        short low = record->low;
        short high = record->high;
        // @hack type: narrow range from int to short before taking
        // the remainder
        *word = rand() % (short)(high - low + 1) + low;
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_word_set(Actor *actor, const ActorWordValue *record)
{
    unsigned short *word =
        actor->unsigned_word(record->to.kind, record->to.index);
    if (word) {
        *word = record->value;
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_word_copy(Actor *actor, const ActorOperand *operands)
{
    unsigned short *to =
        actor->unsigned_word(operands[0].kind, operands[0].index);
    if (to) {
        *to = *actor->unsigned_word(operands[1].kind, operands[1].index);
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_words_add(Actor *actor, const ActorOperand *operands,
                             unsigned short count)
{
    unsigned short *words[3];
    actor_unsigned_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] + *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_words_subtract(Actor *actor, const ActorOperand *operands,
                                  unsigned short count)
{
    unsigned short *words[3];
    actor_unsigned_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] - *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_words_multiply(Actor *actor, const ActorOperand *operands,
                                  unsigned short count)
{
    unsigned short *words[3];
    actor_unsigned_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] * *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_words_divide(Actor *actor, const ActorOperand *operands,
                                unsigned short count)
{
    unsigned short *words[3];
    actor_unsigned_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] / *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_words_remainder(Actor *actor, const ActorOperand *operands,
                                   unsigned short count)
{
    unsigned short *words[3];
    actor_unsigned_word_operands(actor, operands, words, count > 2);
    if (words[0] && words[1] && words[2]) {
        *words[0] = *words[1] % *words[2];
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_word_random(Actor *actor,
                               const ActorUnsignedWordRange *record)
{
    unsigned short *word =
        actor->unsigned_word(record->to.kind, record->to.index);
    if (word) {
        unsigned short low = record->low;
        unsigned short high = record->high;
        // @hack type: narrow the range to unsigned short before taking the
        // remainder
        *word = rand() % (unsigned short)(high - low + 1) + low;
    }
    return SEQUENCE_NEXT;
}

int actor_variable_set(Actor *actor, const ActorVariableValue *record)
{
    float *variable = actor->variable(record->to.kind, record->to.index);
    if (variable) {
        *variable = record->value;
    }
    return SEQUENCE_NEXT;
}

int actor_variable_copy(Actor *actor, const ActorOperand *operands)
{
    float *variables[2];
    actor_variable_pair(actor, operands, variables, true);
    if (variables[0] && variables[1]) {
        *variables[0] = *variables[1];
    }
    return SEQUENCE_NEXT;
}

int actor_variable_root(Actor *actor, const ActorOperand *operands,
                        unsigned short count)
{
    float *variables[2];
    actor_variable_pair(actor, operands, variables, count > 1);
    if (variables[0] && variables[1]) {
        *variables[0] = sqrt(*variables[1]);
    }
    return SEQUENCE_NEXT;
}

int actor_variables_add(Actor *actor, const ActorOperand *operands,
                        unsigned short count)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, count > 2);
    if (variables[0] && variables[1] && variables[2]) {
        *variables[0] = *variables[1] + *variables[2];
    }
    return SEQUENCE_NEXT;
}

int actor_variables_subtract(Actor *actor, const ActorOperand *operands,
                             unsigned short count)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, count > 2);
    if (variables[0] && variables[1] && variables[2]) {
        *variables[0] = *variables[1] - *variables[2];
    }
    return SEQUENCE_NEXT;
}

int actor_variables_multiply(Actor *actor, const ActorOperand *operands,
                             unsigned short count)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, count > 2);
    if (variables[0] && variables[1] && variables[2]) {
        *variables[0] = *variables[1] * *variables[2];
    }
    return SEQUENCE_NEXT;
}

int actor_variables_divide(Actor *actor, const ActorOperand *operands,
                           unsigned short count)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, count > 2);
    if (variables[0] && variables[1] && variables[2]) {
        *variables[0] = *variables[1] / *variables[2];
    }
    return SEQUENCE_NEXT;
}

int actor_variable_sin_cos(Actor *actor, const ActorOperand *operands)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, true);
    if (variables[0] && variables[2]) {
        *variables[0] = sin(*variables[2]);
    }
    if (variables[1] && variables[2]) {
        *variables[1] = cos(*variables[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_variable_random(Actor *actor, const ActorVariableRange *record)
{
    float *variable = actor->variable(record->to.kind, record->to.index);
    if (variable) {
        float low = record->low;
        float high = record->high;
        *variable = random_fraction() * (high - low) + low;
    }
    return SEQUENCE_NEXT;
}

int actor_word_from_variable(Actor *actor, const ActorOperand *operands)
{
    short *word = actor->word(operands[0].kind, operands[0].index);
    unsigned short *unsigned_word =
        word ? 0 : actor->unsigned_word(operands[0].kind, operands[0].index);
    float *from = actor->variable(operands[1].kind, operands[1].index);
    if (word && from) {
        *word = (short)*from;
    } else if (unsigned_word && from) {
        *unsigned_word = (unsigned short)FLOAT_WORD(*from);
    }
    return SEQUENCE_NEXT;
}

int actor_variable_from_word(Actor *actor, const ActorOperand *operands)
{
    float *to = actor->variable(operands[0].kind, operands[0].index);
    short *word = actor->word(operands[1].kind, operands[1].index);
    // @hack spelling: use a pointer to operand 1 instead of operands[1]
    const ActorOperand *second = &operands[1];
    unsigned short *unsigned_word =
        word ? 0 : actor->unsigned_word(second->kind, second->index);
    if (word && to) {
        *to = *word;
    } else if (unsigned_word && to) {
        *to = *unsigned_word;
    }
    return SEQUENCE_NEXT;
}

int actor_variable_from_angle(Actor *actor, const ActorOperand *operands)
{
    float *to = actor->variable(operands[0].kind, operands[0].index);
    short *word = actor->word(operands[1].kind, operands[1].index);
    // @hack spelling: use a pointer to operand 1 instead of operands[1]
    const ActorOperand *second = &operands[1];
    unsigned short *unsigned_word =
        word ? 0 : actor->unsigned_word(second->kind, second->index);
    if (word && to) {
        *to = *word * ANGLE_TO_RADIANS;
    } else if (unsigned_word && to) {
        *to = (short)*unsigned_word * ANGLE_TO_RADIANS;
    }
    return SEQUENCE_NEXT;
}

int actor_variables_max(Actor *actor, const ActorOperand *operands,
                        unsigned short count)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, count > 2);
    if (variables[0] && variables[1] && variables[2]) {
        *variables[0] =
            *variables[1] > *variables[2] ? *variables[1] : *variables[2];
    }
    return SEQUENCE_NEXT;
}

int actor_variables_min(Actor *actor, const ActorOperand *operands,
                        unsigned short count)
{
    float *variables[3];
    actor_variable_operands(actor, operands, variables, count > 2);
    if (variables[0] && variables[1] && variables[2]) {
        *variables[0] =
            *variables[1] < *variables[2] ? *variables[1] : *variables[2];
    }
    return SEQUENCE_NEXT;
}

int actor_angle_from_cosine(Actor *actor, const ActorOperand *operands)
{
    float *to = actor->variable(operands[0].kind, operands[0].index);
    float *sine = actor->variable(operands[1].kind, operands[1].index);
    float *cosine = actor->variable(operands[2].kind, operands[2].index);
    float angle = acos_clamped(*cosine);
    *to = angle;
    if (*sine < 0.0F) {
        // reflected about pi
        *to = (HALF_TURN_RADIANS - angle) * 2.0F + angle;
    }
    return SEQUENCE_NEXT;
}

int actor_point_set(Actor *actor, const ActorPointValue *record)
{
    float *point = actor->point(record->to.kind, record->to.index);
    if (point) {
        point_set((Vector *)point, record->x, record->y, record->z);
    }
    return SEQUENCE_NEXT;
}

int actor_point_set_variables(Actor *actor, const ActorOperand *operands)
{
    float *point = actor->point(operands[0].kind, operands[0].index);
    float *values[3];
    actor_variable_operands(actor, &operands[1], values, true);
    if (point && values[0] && values[1] && values[2]) {
        point_set((Vector *)point, *values[0], *values[1], *values[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_point_copy(Actor *actor, const ActorOperand *operands)
{
    float *points[2];
    actor_point_pair(actor, operands, points, true);
    if (points[0] && points[1]) {
        floats3_copy(points[0], points[1]);
    }
    return SEQUENCE_NEXT;
}

int actor_points_add(Actor *actor, const ActorOperand *operands,
                     unsigned short count)
{
    float *points[3];
    actor_point_operands(actor, operands, points, count > 2);
    if (points[0] && points[1] && points[2]) {
        floats3_add(points[0], points[1], points[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_points_subtract(Actor *actor, const ActorOperand *operands,
                          unsigned short count)
{
    float *points[3];
    actor_point_operands(actor, operands, points, count > 2);
    if (points[0] && points[1] && points[2]) {
        floats3_subtract(points[0], points[1], points[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_points_multiply(Actor *actor, const ActorOperand *operands,
                          unsigned short count)
{
    float *points[3];
    actor_point_operands(actor, operands, points, count > 2);
    if (points[0] && points[1] && points[2]) {
        floats3_multiply(points[0], points[1], points[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_point_scale(Actor *actor, const ActorOperand *operands,
                      unsigned short count)
{
    const ActorOperand *last = &operands[count > 2 ? 2 : 1];
    float *scale = actor->variable(last->kind, last->index);
    float *points[2];
    actor_point_pair(actor, operands, points, count > 2);
    if (points[0] && points[1] && scale) {
        vector_scale((Vector *)points[0], (Vector *)points[1], *scale);
    }
    return SEQUENCE_NEXT;
}

int actor_point_divide(Actor *actor, const ActorOperand *operands,
                       unsigned short count)
{
    const ActorOperand *last = &operands[count > 2 ? 2 : 1];
    float *divisor = actor->variable(last->kind, last->index);
    float *points[2];
    actor_point_pair(actor, operands, points, count > 2);
    if (points[0] && points[1] && divisor) {
        vector_scale((Vector *)points[0], (Vector *)points[1], 1.0F / *divisor);
    }
    return SEQUENCE_NEXT;
}

int actor_point_dot(Actor *actor, const ActorOperand *operands,
                    unsigned short count)
{
    float *to = actor->variable(operands[0].kind, operands[0].index);
    float *points[2];
    actor_point_pair(actor, &operands[1], points, count > 2);
    if (points[0] && points[1] && to) {
        *to = vector_dot_inline((Vector *)points[0], (Vector *)points[1]);
    }
    return SEQUENCE_NEXT;
}

int actor_points_cross(Actor *actor, const ActorOperand *operands,
                       unsigned short count)
{
    float *points[3];
    actor_point_operands(actor, operands, points, count > 2);
    if (points[0] && points[1] && points[2]) {
        vector_cross_inline((Vector *)points[0], (Vector *)points[1],
                            (Vector *)points[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_point_component(Actor *actor, const ActorPointComponent *record)
{
    float *variable = actor->variable(record->to.kind, record->to.index);
    float *point = actor->point(record->point.kind, record->point.index);
    switch (record->component) {
    case ACTOR_COMPONENT_X:
        *variable = point[0];
        break;
    case ACTOR_COMPONENT_Y:
        *variable = point[1];
        break;
    case ACTOR_COMPONENT_Z:
        *variable = point[2];
        break;
    case ACTOR_COMPONENT_W:
        *variable = point[3];
        break;
    }
    return SEQUENCE_NEXT;
}

int actor_point_normalize(Actor *actor, const ActorOperand *operands,
                          unsigned short count)
{
    float *points[2];
    actor_point_pair(actor, operands, points, count > 1);
    if (points[0] && points[1]) {
        vector_normalize((Vector *)points[0], (Vector *)points[1]);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_reset(Actor *actor, const ActorOperand *operands)
{
    Matrix *matrix = actor->matrix(operands[0].kind, operands[0].index);
    if (matrix) {
        matrix_copy_inline(matrix, &matrix_base);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_copy(Actor *actor, const ActorOperand *operands)
{
    Matrix *to = actor->matrix(operands[0].kind, operands[0].index);
    Matrix *from = actor->matrix(operands[1].kind, operands[1].index);
    if (to && from) {
        matrix_copy(to, from);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_copy_rotation(Actor *actor, const ActorOperand *operands)
{
    Matrix *to = actor->matrix(operands[0].kind, operands[0].index);
    Matrix *from = actor->matrix(operands[1].kind, operands[1].index);
    if (to && from) {
        matrix_copy_rotation(to->m, from->m);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_turn_x(Actor *actor, const ActorOperand *operands)
{
    Matrix *matrix = actor->matrix(operands[0].kind, operands[0].index);
    float *radians = actor->variable(operands[1].kind, operands[1].index);
    if (matrix && radians) {
        matrix_rotate_x_radians_in(matrix, *radians);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_turn_y(Actor *actor, const ActorOperand *operands)
{
    Matrix *matrix = actor->matrix(operands[0].kind, operands[0].index);
    float *radians = actor->variable(operands[1].kind, operands[1].index);
    if (matrix && radians) {
        matrix_rotate_y_radians_in(matrix, *radians);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_turn_z(Actor *actor, const ActorOperand *operands)
{
    Matrix *matrix = actor->matrix(operands[0].kind, operands[0].index);
    float *radians = actor->variable(operands[1].kind, operands[1].index);
    if (matrix && radians) {
        matrix_rotate_z_radians_in(matrix, *radians);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_turn_xyz(Actor *actor, const ActorOperand *operands)
{
    Matrix *matrix = actor->matrix(operands[0].kind, operands[0].index);
    float *angles = actor->point(operands[1].kind, operands[1].index);
    if (matrix && angles) {
        matrix_rotate_x_radians_in(matrix, angles[0]);
        matrix_rotate_y_radians_in(matrix, angles[1]);
        matrix_rotate_z_radians_in(matrix, angles[2]);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_turn_zyx(Actor *actor, const ActorOperand *operands)
{
    const ActorOperand &matrix_operand = operands[0];
    const ActorOperand &angles_operand = operands[1];
    Matrix *matrix = actor->matrix(matrix_operand.kind, matrix_operand.index);
    float *angles = actor->point(angles_operand.kind, angles_operand.index);
    if (matrix && angles) {
        matrix_rotate_z_radians_in(matrix, angles[2]);
        matrix_rotate_y_radians_in(matrix, angles[1]);
        matrix_rotate_x_radians_in(matrix, angles[0]);
    }
    return SEQUENCE_NEXT;
}

int actor_point_transform(Actor *actor, const ActorOperand *operands,
                          unsigned short count)
{
    const ActorOperand *last = &operands[count > 2 ? 2 : 1];
    Matrix *matrix = actor->matrix(last->kind, last->index);
    float *points[2];
    actor_point_pair(actor, operands, points, count > 2);
    if (points[0] && points[1] && matrix) {
        point_transform(points[0], points[1], matrix);
    }
    return SEQUENCE_NEXT;
}

int actor_matrices_multiply(Actor *actor, const ActorOperand *operands,
                            unsigned short count)
{
    Matrix *to;
    Matrix *right;
    Matrix *left;
    // @hack spelling: look up the first matrix in each branch instead of once
    // before the test
    if (count > 2) {
        to = actor->matrix(operands[0].kind, operands[0].index);
        right = actor->matrix(operands[1].kind, operands[1].index);
        left = actor->matrix(operands[2].kind, operands[2].index);
    } else {
        to = actor->matrix(operands[0].kind, operands[0].index);
        right = to;
        left = actor->matrix(operands[1].kind, operands[1].index);
    }
    if (to && right && left) {
        matrix_product(to, left, right);
    }
    return SEQUENCE_NEXT;
}

int actor_matrices_multiply_rotation(Actor *actor, const ActorOperand *operands,
                                     unsigned short count)
{
    Matrix *to;
    Matrix *right;
    Matrix *left;
    // @hack spelling: look up the first matrix in each branch instead of once
    // before the test
    if (count > 2) {
        to = actor->matrix(operands[0].kind, operands[0].index);
        right = actor->matrix(operands[1].kind, operands[1].index);
        left = actor->matrix(operands[2].kind, operands[2].index);
    } else {
        to = actor->matrix(operands[0].kind, operands[0].index);
        right = to;
        left = actor->matrix(operands[1].kind, operands[1].index);
    }
    if (to && right && left) {
        matrix_multiply_rotation(to->m, right->m, left->m);
    }
    return SEQUENCE_NEXT;
}

int actor_matrix_angles(Actor *actor, const ActorOperand *operands)
{
    float *angles = actor->point(operands[0].kind, operands[0].index);
    Matrix *matrix = actor->matrix(operands[1].kind, operands[1].index);
    if (angles && matrix) {
        matrix_angle_radians_xyz(angles, matrix);
    }
    return SEQUENCE_NEXT;
}

int actor_model_set(Actor *actor, const unsigned short *kind)
{
    if (*kind == ACTOR_MODEL_LOADED) {
        actor->model = (Model *)loaded_files[LOADED_MODEL].data;
    } else {
        Unit *unit = actor_unit(actor, *kind);
        if (!unit || !unit->model || actor->frame == ACTOR_NO_FRAME) {
            actor->life = 0;
            return SEQUENCE_STOP;
        }
        actor->model = unit->model;
    }
    actor->node = model_node_first(actor->model, actor->frame);
    actor->inherit &= ~(ACTOR_INHERIT_MODEL | ACTOR_INHERIT_NODE);
    return SEQUENCE_NEXT;
}

int actor_tint(Actor *actor)
{
    actor->node->states = pass_states_calls_queue(
        actor->node->states, STATE_OBJECT_CALLBACK(actor_draw_tint),
        STATE_OBJECT_CALLBACK(actor_draw_untint), actor);
    return SEQUENCE_NEXT;
}

void actor_draw_tint(void *object)
{
    Actor *actor = (Actor *)object;
    texture_stage_combiner_set(TINT_STAGE, COMBINER_FACTOR_2X);
    unsigned char red = actor->words[0];
    unsigned char green = actor->words[1];
    unsigned char blue = actor->words[2];
    unsigned char alpha =
        float_to_int((unsigned char)actor->words[3] * actor->alpha);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR,
                                   D3DCOLOR_ARGB(alpha, red, green, blue));
}

void actor_draw_untint(void *object)
{
    texture_stage_combiner_set(TINT_STAGE, COMBINER_TEXTURE);
    render_state_set_cached_inline(D3DRS_TEXTUREFACTOR, OPAQUE_WHITE);
}

int actor_place_set(Actor *actor, const ActorPlace *record,
                    unsigned short count)
{
    actor->place_kind = record->place_kind;
    actor->turn_kind = record->turn_kind;
    actor->place_part = count > 1 ? record->place_part : ACTOR_NO_PART;
    actor->turn_part = count > 1 ? record->turn_part : ACTOR_NO_PART;
    if (actor->place_kind != 0) {
        actor->inherit &= ~ACTOR_INHERIT_PLACE_KIND;
    }
    if (actor->turn_kind != 0) {
        actor->inherit &= ~ACTOR_INHERIT_TURN_KIND;
    }
    if (actor->place_part != ACTOR_NO_PART) {
        actor->inherit &= ~ACTOR_INHERIT_PLACE_PART;
    }
    if (actor->turn_part != ACTOR_NO_PART) {
        actor->inherit &= ~ACTOR_INHERIT_TURN_PART;
    }
    return SEQUENCE_NEXT;
}

int actor_facing_set(Actor *actor, const ActorFacing *record)
{
    unsigned short facing = record->facing;
    unsigned short facing_turns = record->facing_turns;
    actor->facing = facing;
    actor->facing_turns = facing_turns;
    actor->inherit &= ~ACTOR_INHERIT_FACING;
    return SEQUENCE_NEXT;
}

int actor_facing_clear(Actor *actor)
{
    actor->facing = 0;
    actor->facing_turns = 0;
    actor->inherit &= ~ACTOR_INHERIT_FACING;
    return SEQUENCE_NEXT;
}

int actor_animate_set(Actor *actor, const short *on)
{
    actor->animate = *on != 0;
    actor->inherit &= ~ACTOR_INHERIT_ANIMATE;
    return SEQUENCE_NEXT;
}

int actor_scroll_reset(Actor *actor)
{
    ModelNode *node = actor->node;
    if (node && node->animations) {
        texture_animations_scroll_reset(node->animations);
    }
    return SEQUENCE_NEXT;
}

int actor_scale_set(Actor *actor, const ActorScale *record)
{
    point_set((Vector *)actor->points[ACTOR_SCALE], record->x, record->y,
              record->z);
    actor->scale_steps = 0;
    actor->inherit &= ~ACTOR_INHERIT_SCALE;
    return SEQUENCE_NEXT;
}

int actor_scale_tween(Actor *actor, const ActorScaleTween *record)
{
    float *from = actor->points[ACTOR_SCALE_FROM];
    float *change = actor->points[ACTOR_SCALE_CHANGE];
    point_set((Vector *)from, record->from[0], record->from[1],
              record->from[2]);
    point_set((Vector *)change, record->to[0], record->to[1], record->to[2]);
    actor->scale_steps = record->steps;
    actor->scale_ease = record->ease;
    actor->scale_step = 0;
    actor->inherit &= ~ACTOR_INHERIT_SCALE;
    if (actor->scale_ease < ACTOR_EASE_REPEATING) {
        floats3_subtract(change, change, from);
    }
    return SEQUENCE_NEXT;
}

int actor_alpha_set(Actor *actor, const float *value)
{
    float alpha = *value;
    actor->alpha_from = alpha;
    actor->alpha_to = alpha;
    actor->alpha_steps = 1;
    actor->alpha_step = 0;
    actor->inherit &= ~ACTOR_INHERIT_ALPHA;
    return SEQUENCE_NEXT;
}

int actor_alpha_tween(Actor *actor, const ActorAlphaTween *record)
{
    actor->alpha_from = record->from;
    actor->alpha_to = record->to;
    actor->alpha_steps = record->steps;
    actor->alpha_ease = record->ease;
    actor->alpha_step = 0;
    actor->inherit &= ~ACTOR_INHERIT_ALPHA;
    return SEQUENCE_NEXT;
}

int actor_distance_fade_set(Actor *actor, const ActorDistanceFade *record,
                            unsigned short count)
{
    actor->fade = record->fade;
    if (count > 1) {
        actor->fade_far = record->fade_far;
        actor->fade_near = record->fade_near;
    }
    actor->inherit &= ~ACTOR_INHERIT_FADE;
    return SEQUENCE_NEXT;
}

int actor_move_test(Actor *actor, const ActorMoveTest *record)
{
    Unit *unit = actor_unit(actor, record->unit);
    if (unit->family != UNIT_ITEM) {
        actor->life = 0;
        return SEQUENCE_STOP;
    }
    unsigned short move = record->move;
    unsigned short same;
    memcpy(&same, &record->same, sizeof(same));
    if (same) {
        if (unit->move == move) {
            return SEQUENCE_BREAK;
        }
    } else if (unit->move != move) {
        return SEQUENCE_BREAK;
    }
    return SEQUENCE_NEXT;
}

int actor_words_compare(Actor *actor, const ActorComparison *record)
{
    return actor_words_test(actor->word(record->a.kind, record->a.index),
                            actor->word(record->b.kind, record->b.index),
                            record->test, record->answer);
}

int actor_unsigned_words_compare(Actor *actor, const ActorComparison *record)
{
    return actor_unsigned_words_test(
        actor->unsigned_word(record->a.kind, record->a.index),
        actor->unsigned_word(record->b.kind, record->b.index), record->test,
        record->answer);
}

int actor_variables_compare(Actor *actor, const ActorComparison *record)
{
    float *a = actor->variable(record->a.kind, record->a.index);
    float *b = actor->variable(record->b.kind, record->b.index);
    unsigned short answer = record->answer;
    bool holds = false;
    switch (record->test) {
    case ACTOR_TEST_EQUAL:
        holds = *a == *b;
        break;
    case ACTOR_TEST_NOT_EQUAL:
        holds = *a != *b;
        break;
    case ACTOR_TEST_LESS:
        holds = *a < *b;
        break;
    case ACTOR_TEST_AT_MOST:
        holds = *a <= *b;
        break;
    case ACTOR_TEST_GREATER:
        holds = *a > *b;
        break;
    case ACTOR_TEST_AT_LEAST:
        holds = *a >= *b;
        break;
    }
    if (holds) {
        return answer;
    }
    return SEQUENCE_NEXT;
}

int actor_camera_shake(Actor *actor, const ActorOperand *operands,
                       unsigned short count)
{
    short *shake =
        actor_word_or_index(actor, operands[0].kind, operands[0].index);
    float *origin = 0;
    if (count > 1) {
        origin = actor->point(operands[1].kind, operands[1].index);
    }
    if (!origin) {
        camera_rig_shake_at(camera_system.current, *shake, 0);
    } else {
        camera_rig_shake_at(camera_system.current, *shake, origin);
    }
    return SEQUENCE_NEXT;
}

int actor_rumble_start(Actor *actor, const ActorRumble *record)
{
    unsigned short kind = record->kind;
    unsigned char priority = record->priority;
    Unit *unit = actor_unit(actor, record->unit);
    rumble_request_set(player_pads[0], kind, priority, unit - units,
                       actor->point(record->point.kind, record->point.index));
    return SEQUENCE_NEXT;
}

int actor_point_random_circle(Actor *actor, const ActorOperand *operands)
{
    float angle = random_fraction() * TURN_RADIANS;
    float *radius = actor->variable(operands[1].kind, operands[1].index);
    float z = cos(angle) * *radius;
    float height = *actor->variable(operands[2].kind, operands[2].index);
    float x = sin(angle) * *radius;
    actor->points[ACTOR_POSITION][0] = x;
    actor->points[ACTOR_POSITION][1] = height;
    actor->points[ACTOR_POSITION][2] = z;
    actor->points[ACTOR_POSITION][3] = 1.0F;
    floats3_add(actor->points[ACTOR_POSITION], actor->points[ACTOR_POSITION],
                actor->point(operands[0].kind, operands[0].index));
    actor->inherit &= ~ACTOR_INHERIT_POSITION;
    return SEQUENCE_NEXT;
}

int actor_point_random_sphere(Actor *actor, const ActorOperand *operands)
{
    float climb = random_fraction() * TURN_RADIANS;
    float turn = RANDOM_FRACTION() * TURN_RADIANS;
    Vector *position = (Vector *)actor->points[ACTOR_POSITION];
    float climb_cosine = cos(climb);
    position->x = cos(turn) * climb_cosine;
    position->y = sin(climb);
    position->z = sin(turn) * climb_cosine;
    position->w = 1.0F;
    vector_scale((Vector *)actor->points[ACTOR_POSITION],
                 (Vector *)actor->points[ACTOR_POSITION],
                 *actor->variable(operands[1].kind, operands[1].index));
    floats3_add(actor->points[ACTOR_POSITION], actor->points[ACTOR_POSITION],
                actor->point(operands[0].kind, operands[0].index));
    actor->inherit &= ~ACTOR_INHERIT_POSITION;
    return SEQUENCE_NEXT;
}

int actor_point_toward(Actor *actor, const ActorOperand *operands)
{
    float *to = actor->point(operands[0].kind, operands[0].index);
    float *from = actor->point(operands[1].kind, operands[1].index);
    float *at = actor->point(operands[2].kind, operands[2].index);
    float *length = actor->variable(operands[3].kind, operands[3].index);
    if (length) {
        floats3_subtract(to, at, from);
        vector_set_length((Vector *)to, (Vector *)to, *length);
    }
    return SEQUENCE_NEXT;
}

int actor_segment_hit(Actor *actor, const ActorOperand *operands)
{
    float *hit = actor->point(operands[0].kind, operands[0].index);
    float *from = actor->point(operands[1].kind, operands[1].index);
    float *to = actor->point(operands[2].kind, operands[2].index);
    Vector start;
    Vector end;
    matrix_stack_push();
    actor_place(actor);
    point_transform_inline(&start.x, from, &matrix_current);
    point_transform_inline(&end.x, to, &matrix_current);
    matrix_pop(1);
    if (!probe_segment(0, &start.x, &end.x, (Vector *)hit, 0, 0, 0)) {
        actor->life = 0;
        return SEQUENCE_STOP;
    }
    return SEQUENCE_NEXT;
}

int actor_other_select_carrier(Actor *actor, const unsigned short *kind)
{
    Unit *unit = actor_unit(actor, *kind);
    if (unit && unit->carrier != UNIT_NONE) {
        actor->other = &units[unit->carrier];
        actor->owners |= ACTOR_OWNED_BY_OTHER;
        actor->inherit &= ~ACTOR_INHERIT_OTHER;
        return SEQUENCE_NEXT;
    }
    actor->life = 0;
    return SEQUENCE_STOP;
}

int actor_other_select(Actor *actor, const unsigned short *kind)
{
    Unit *unit = actor_unit(actor, *kind);
    if (!unit) {
        actor->life = 0;
        return SEQUENCE_STOP;
    }
    actor->other = unit;
    actor->owners |= ACTOR_OWNED_BY_OTHER;
    actor->inherit &= ~ACTOR_INHERIT_OTHER;
    return SEQUENCE_NEXT;
}

// copy shorter vectors instead of picking a direction
#define CONE_COPIED_LENGTH_SQUARED 1e-08

int actor_point_random_cone(Actor *actor, const ActorOperand *operands)
{
    Vector *to = (Vector *)actor->point(operands[0].kind, operands[0].index);
    Vector *direction =
        (Vector *)actor->point(operands[1].kind, operands[1].index);
    float *radius = actor->variable(operands[2].kind, operands[2].index);
    float *climb_least = actor->variable(operands[3].kind, operands[3].index);
    if (vector_dot_inline(direction, direction) > CONE_COPIED_LENGTH_SQUARED) {
        vector_random_cone(to, direction, *radius, *climb_least);
    } else {
        vector_copy3(to, direction);
    }
    return SEQUENCE_NEXT;
}

int actor_inherit_set(Actor *actor, const int *bits)
{
    actor->inherit |= *bits;
    return SEQUENCE_NEXT;
}

int actor_inherit_clear(Actor *actor, const int *bits)
{
    actor->inherit &= ~*bits;
    return SEQUENCE_NEXT;
}

int actor_sound_start(Actor *actor, const ActorSound *record,
                      unsigned short count)
{
    int unit = actor_unit(actor, record->unit) - units;
    int id = record->sound;
    int sound = sound_pick_variant(id);
    if (count > 2) {
        sound_start(sound, unit, 0,
                    (const Vector *)actor->point(record->point.kind,
                                                 record->point.index));
        return SEQUENCE_NEXT;
    }
    if (sound != SOUND_NONE &&
        (unit >= UNITS || !units[unit].sounds_and_effects_off)) {
        if ((unsigned int)sound >= SOUND_STREAM) {
            stream_sound_play(sound - SOUND_STREAM, 0);
        } else {
            bank_sound_start(sound, unit);
        }
    }
    return SEQUENCE_NEXT;
}

int actor_load_limit_set(Actor *actor, const ActorOperand *operand)
{
    int kind = operand->kind;
    short index = operand->index;
    short *limit = actor_word_or_index(actor, kind, index);
    if (*limit >= 0 && *limit < UCHAR_MAX + 1) {
        actor->load_limit = *limit;
    }
    return SEQUENCE_NEXT;
}

int actor_draw_limit_set(Actor *actor, const ActorOperand *operand)
{
    int kind = operand->kind;
    short index = operand->index;
    short *limit = actor_word_or_index(actor, kind, index);
    if (*limit >= 0 && *limit < UCHAR_MAX + 1) {
        actor->draw_limit = *limit;
    }
    return SEQUENCE_NEXT;
}

int actor_decal_ahead(Actor *actor)
{
    if (!(system_state.frame_count & 1)) {
        return SEQUENCE_NEXT;
    }
    Unit *unit = 0;
    float *position =
        actor->point(ACTOR_OPERAND_POSITION, ACTOR_OPERAND_NO_INDEX);
    Vector up;
    Vector y;
    if (volumes_kind_at_up_y(position, &up, &y) == VOLUME_WATER) {
        return SEQUENCE_STOP;
    }
    Vector from;
    Vector to;
    floats3_copy(&from.x, position);
    float *velocity =
        actor->point(ACTOR_OPERAND_VELOCITY, ACTOR_OPERAND_NO_INDEX);
    floats3_add(&to.x, velocity, &from.x);
    Vector point;
    Vector normal;
    float distance;
    unsigned short surface;
    unsigned char hit =
        probe_segment(0, &from.x, &to.x, &point, &normal, &distance, &surface);
    if (!hit) {
        return SEQUENCE_NEXT;
    }
    unsigned short kind = SURFACE_MESH_KIND_OF(surface);
    if (MESH_KIND_IS_7_TO_12(kind)) {
        return SEQUENCE_NEXT;
    }
    if (hit != PROBE_STAGE) {
        unit = &units[PROBE_OBJECT_INDEX(hit)];
    }
    // @bug mismatched-call: 1 is an invalid ActorUnitKind, so actor_unit
    // returns null. each step decals_step subtracts units from that null source
    // and writes outside unit_used_by_effects
    decal_add(&normal, (Vector *)velocity,
              (Model *)loaded_files[LOADED_MODEL].data, EFFECT_BLOOD,
              actor_unit(actor, 1), unit, &point);
    return SEQUENCE_STOP;
}

int actor_unit_routine_start(Actor *actor, const ActorRoutine *record)
{
    Unit *unit = actor_unit(actor, record->unit);
    const short *kind = actor_operand_word(actor, &record->kind);
    const short *a = actor_operand_word(actor, &record->a);
    const short *b = actor_operand_word(actor, &record->b);
    const short *c = actor_operand_word(actor, &record->c);
    unit_routine_start(unit - units, *kind, *a, *b, *c);
    return SEQUENCE_NEXT;
}

int actor_words_test(short *a, short *b, unsigned short test, int answer)
{
    bool holds = false;
    switch (test) {
    case ACTOR_TEST_EQUAL:
        holds = *a == *b;
        break;
    case ACTOR_TEST_NOT_EQUAL:
        holds = *a != *b;
        break;
    case ACTOR_TEST_LESS:
        holds = *a < *b;
        break;
    case ACTOR_TEST_AT_MOST:
        holds = *a <= *b;
        break;
    case ACTOR_TEST_GREATER:
        holds = *a > *b;
        break;
    case ACTOR_TEST_AT_LEAST:
        holds = *a >= *b;
        break;
    }
    if (holds) {
        return answer;
    }
    return SEQUENCE_NEXT;
}

int actor_unsigned_words_test(unsigned short *a, unsigned short *b,
                              unsigned short test, int answer)
{
    bool holds = false;
    switch (test) {
    case ACTOR_TEST_EQUAL:
        holds = *a == *b;
        break;
    case ACTOR_TEST_NOT_EQUAL:
        holds = *a != *b;
        break;
    case ACTOR_TEST_LESS:
        holds = *a < *b;
        break;
    case ACTOR_TEST_AT_MOST:
        holds = *a <= *b;
        break;
    case ACTOR_TEST_GREATER:
        holds = *a > *b;
        break;
    case ACTOR_TEST_AT_LEAST:
        holds = *a >= *b;
        break;
    }
    if (holds) {
        return answer;
    }
    return SEQUENCE_NEXT;
}
