#include "actor/actor.h"
#include "actor/operand.h"
#include "camera/view.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "model/node.h"
#include "unit/unit.h"
#include "actor/operand/values.inc"

float *actor_unit_point(Unit *unit, short index);
Matrix *actor_unit_matrix(Unit *unit, short index);
unsigned short *__stdcall actor_unit_unsigned_word(Unit *unit, short index);

float actor_fixed_2 = ACTOR_FIXED_2_INITIAL;

short actor_shared_words[ACTOR_SHARED_WORDS];

Matrix actor_shared_matrices[ACTOR_SHARED_MATRICES];

short actor_operand_part;

unsigned short actor_shared_unsigned_words[ACTOR_SHARED_UNSIGNED_WORDS];

Vector actor_shared_points[ACTOR_SHARED_POINTS];

float actor_shared_variables[ACTOR_SHARED_VARIABLES];

float actor_fixed_1 = 0;

float *Actor::point(int kind, short index)
{
    float *result = 0;
    switch (kind) {
    case ACTOR_OPERAND_UNIT:
        result = actor_unit_point(unit, index);
        break;
    case ACTOR_OPERAND_MODEL_UNIT:
        result = actor_unit_point(model_unit, index);
        break;
    case ACTOR_OPERAND_OTHER:
        if (other) {
            result = actor_unit_point(other, index);
        }
        break;
    case ACTOR_OPERAND_PARENT:
        if (parent) {
            result = parent->point(index, ACTOR_OPERAND_NO_INDEX);
        }
        break;
    case ACTOR_OPERAND_POSITION:
        result = points[ACTOR_POSITION];
        break;
    case ACTOR_OPERAND_VELOCITY:
        result = points[ACTOR_VELOCITY];
        break;
    case ACTOR_OPERAND_ACCELERATION:
        result = points[ACTOR_ACCELERATION];
        break;
    case ACTOR_OPERAND_ANGLES:
        result = points[ACTOR_ANGLES];
        break;
    case ACTOR_OPERAND_SPIN:
        result = points[ACTOR_SPIN];
        break;
    case ACTOR_OPERAND_SPIN_RATE:
        result = points[ACTOR_SPIN_RATE];
        break;
    case ACTOR_OPERAND_SCALE:
        result = points[ACTOR_SCALE];
        break;
    case ACTOR_OPERAND_SCALE_FROM:
        result = points[ACTOR_SCALE_FROM];
        break;
    case ACTOR_OPERAND_SCALE_CHANGE:
        result = points[ACTOR_SCALE_CHANGE];
        break;
    case ACTOR_OPERAND_VALUE_POINTS:
        if (index >= 0 &&
            index < sizeof(value_points) / sizeof(value_points[0])) {
            result = value_points[index];
        }
        break;
    case ACTOR_OPERAND_SHARED_POINTS:
        if (index >= 0 && index < ACTOR_SHARED_POINTS) {
            result = &actor_shared_points[index].x;
        }
        break;
    case ACTOR_OPERAND_SHARED_MATRICES:
        if (index >= 0 && index < ACTOR_SHARED_MATRICES) {
            result = &actor_shared_matrices[index].m[12];
        }
        break;
    case ACTOR_OPERAND_FIXED:
        switch (index) {
        case ACTOR_FIXED_ZERO:
            result = &vector_zero.x;
            break;
        case ACTOR_FIXED_AXIS_X:
            result = &axis_x.x;
            break;
        case ACTOR_FIXED_AXIS_Y:
            result = &axis_y.x;
            break;
        case ACTOR_FIXED_AXIS_Z:
            result = &axis_z.x;
            break;
        case ACTOR_FIXED_AXIS_W:
            result = &axis_w.x;
            break;
        case ACTOR_FIXED_CURRENT:
            result = &matrix_current.m[12];
            break;
        case ACTOR_FIXED_CAMERA:
            result = &camera.position.x;
            break;
        case ACTOR_FIXED_VIEW:
            result = &camera_matrices.view.m[12];
            break;
        }
        break;
    }
    return result;
}

float *actor_unit_point(Unit *unit, short index)
{
    float *result = 0;
    switch (index) {
    case ACTOR_OPERAND_UNIT_POSITION:
        result = unit->position;
        break;
    case ACTOR_OPERAND_UNIT_VELOCITY:
        result = unit->velocity;
        break;
    case ACTOR_OPERAND_UNIT_PART:
        if (actor_operand_part < 0) {
            break;
        }
        // @bug memory: mesh indices can dereference a null model or node
        // matrix. even a unit without a model can own an actor
        if (actor_operand_part < unit->part_count) {
            result =
                &unit->matrices[UNIT_OWN_MATRICES + actor_operand_part].m[12];
        } else if (actor_operand_part <
                   model_file_mesh_count(unit->model->file)) {
            ModelNode *node = model_node_find(unit->model, actor_operand_part);
            if (node) {
                result = &node->matrix->m[12];
            }
        }
        break;
    case ACTOR_OPERAND_UNIT_PART_POINT:
        if (actor_operand_part >= 0 && actor_operand_part < unit->part_count) {
            result = &unit->points[actor_operand_part].x;
        }
        break;
    }
    return result;
}

void __stdcall actor_point_operands(Actor *actor, const ActorOperand *operands,
                                    float *to[3], bool three)
{
    to[0] = actor->point(operands[0].kind, operands[0].index);
    float *second = actor->point(operands[1].kind, operands[1].index);
    if (three) {
        to[1] = second;
        to[2] = actor->point(operands[2].kind, operands[2].index);
    } else {
        to[1] = to[0];
        to[2] = second;
    }
}

Matrix *Actor::matrix(int kind, short index)
{
    Matrix *result = 0;
    switch (kind) {
    case ACTOR_OPERAND_UNIT:
        result = actor_unit_matrix(unit, index);
        break;
    case ACTOR_OPERAND_MODEL_UNIT:
        result = actor_unit_matrix(model_unit, index);
        break;
    case ACTOR_OPERAND_OTHER:
        if (other) {
            result = actor_unit_matrix(other, index);
        }
        break;
    case ACTOR_OPERAND_PARENT:
        if (parent) {
            result = parent->matrix(index, ACTOR_OPERAND_NO_INDEX);
        }
        break;
    case ACTOR_OPERAND_SHARED_MATRICES:
        if (index >= 0 && index < ACTOR_SHARED_MATRICES) {
            result = &actor_shared_matrices[index];
        }
        break;
    case ACTOR_OPERAND_FIXED:
        if (index == ACTOR_FIXED_CURRENT) {
            result = &matrix_current;
        } else if (index == ACTOR_FIXED_VIEW) {
            result = &camera_matrices.view;
        }
        break;
    }
    return result;
}

Matrix *actor_unit_matrix(Unit *unit, short index)
{
    Matrix *result = 0;
    switch (index) {
    case ACTOR_OPERAND_UNIT_TURN:
        result = &unit->matrices[0];
        break;
    case ACTOR_OPERAND_UNIT_PART:
        if (actor_operand_part >= 0 && actor_operand_part < unit->part_count) {
            result = &unit->matrices[UNIT_OWN_MATRICES + actor_operand_part];
        } else {
            ModelNode *node = model_node_find(unit->model, actor_operand_part);
            if (node) {
                result = node->matrix;
            }
        }
        break;
    }
    return result;
}

void __stdcall actor_variable_operands(Actor *actor,
                                       const ActorOperand *operands,
                                       float *to[3], bool three)
{
    to[0] = actor->variable(operands[0].kind, operands[0].index);
    float *second = actor->variable(operands[1].kind, operands[1].index);
    if (three) {
        to[1] = second;
        to[2] = actor->variable(operands[2].kind, operands[2].index);
    } else {
        to[1] = to[0];
        to[2] = second;
    }
}

short *Actor::word(int kind, short index)
{
    short *result = 0;
    // @hack spelling: handle argument and frame_steps last instead of in
    // operand order
    switch (kind) {
    case ACTOR_OPERAND_LIFE:
        result = &life;
        break;
    case ACTOR_OPERAND_PARENT:
        if (parent) {
            result = parent->word(index, ACTOR_OPERAND_NO_INDEX);
        }
        break;
    case ACTOR_OPERAND_PLACE_PART:
        result = &place_part;
        break;
    case ACTOR_OPERAND_TURN_PART:
        result = &turn_part;
        break;
    case ACTOR_OPERAND_SCALE_EASE:
        result = &scale_ease;
        break;
    case ACTOR_OPERAND_SCALE_STEPS:
        result = &scale_steps;
        break;
    case ACTOR_OPERAND_SCALE_STEP:
        result = &scale_step;
        break;
    case ACTOR_OPERAND_ALPHA_EASE:
        result = &alpha_ease;
        break;
    case ACTOR_OPERAND_ALPHA_STEPS:
        result = &alpha_steps;
        break;
    case ACTOR_OPERAND_ALPHA_STEP:
        result = &alpha_step;
        break;
    case ACTOR_OPERAND_WORDS:
        if (index >= 0 && index < sizeof(words) / sizeof(words[0])) {
            result = &words[index];
        }
        break;
    case ACTOR_OPERAND_SHARED_WORDS:
        if (index >= 0 && index < ACTOR_SHARED_WORDS) {
            result = &actor_shared_words[index];
        }
        break;
    case ACTOR_OPERAND_FADE:
        result = &fade;
        break;
    case ACTOR_OPERAND_ARGUMENT:
        result = &argument;
        break;
    case ACTOR_OPERAND_FRAME_STEPS:
        result = &frame_steps;
        break;
    }
    return result;
}

void __stdcall actor_word_operands(Actor *actor, const ActorOperand *operands,
                                   short *to[3], bool three)
{
    to[0] = actor->word(operands[0].kind, operands[0].index);
    short *second = actor->word(operands[1].kind, operands[1].index);
    if (three) {
        to[1] = second;
        to[2] = actor->word(operands[2].kind, operands[2].index);
    } else {
        to[1] = to[0];
        to[2] = second;
    }
}

unsigned short *Actor::unsigned_word(int kind, short index)
{
    unsigned short *result = 0;
    // @hack spelling: handle ID and argument first, then fade_unit before the
    // arrays, instead of following operand order
    switch (kind) {
    case ACTOR_OPERAND_ID:
        result = &id;
        break;
    case ACTOR_OPERAND_ARGUMENT:
        result = (unsigned short *)&argument;
        break;
    case ACTOR_OPERAND_UNIT:
        result = actor_unit_unsigned_word(unit, index);
        break;
    case ACTOR_OPERAND_MODEL_UNIT:
        result = actor_unit_unsigned_word(model_unit, index);
        break;
    case ACTOR_OPERAND_OTHER:
        if (other) {
            result = actor_unit_unsigned_word(other, index);
        }
        break;
    case ACTOR_OPERAND_PARENT:
        if (parent) {
            result = parent->unsigned_word(index, ACTOR_OPERAND_NO_INDEX);
        }
        break;
    case ACTOR_OPERAND_FRAME:
        result = &frame;
        break;
    case ACTOR_OPERAND_FRAME_START:
        result = &frame_start;
        break;
    case ACTOR_OPERAND_FRAME_END:
        result = &frame_end;
        break;
    case ACTOR_OPERAND_FRAME_MODE:
        result = &frame_mode;
        break;
    case ACTOR_OPERAND_FADE_UNIT:
        result = &fade_unit;
        break;
    case ACTOR_OPERAND_UNSIGNED_WORDS:
        if (index >= 0 &&
            index < sizeof(unsigned_words) / sizeof(unsigned_words[0])) {
            result = &unsigned_words[index];
        }
        break;
    case ACTOR_OPERAND_SHARED_UNSIGNED_WORDS:
        if (index >= 0 && index < ACTOR_SHARED_UNSIGNED_WORDS) {
            result = &actor_shared_unsigned_words[index];
        }
        break;
    }
    return result;
}

unsigned short *__stdcall actor_unit_unsigned_word(Unit *unit, short index)
{
    unsigned short *result = 0;
    if (index == ACTOR_OPERAND_UNIT_COLORING) {
        result = (unsigned short *)&unit->coloring;
    }
    return result;
}

void __stdcall actor_unsigned_word_operands(Actor *actor,
                                            const ActorOperand *operands,
                                            unsigned short *to[3], bool three)
{
    to[0] = actor->unsigned_word(operands[0].kind, operands[0].index);
    unsigned short *second =
        actor->unsigned_word(operands[1].kind, operands[1].index);
    if (three) {
        to[1] = second;
        to[2] = actor->unsigned_word(operands[2].kind, operands[2].index);
    } else {
        to[1] = to[0];
        to[2] = second;
    }
}
