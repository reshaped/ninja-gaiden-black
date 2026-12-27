// scripts address floats, four-component points, matrices and signed or
// unsigned 16-bit words by kind and index
#ifndef ACTOR_OPERAND_H
#define ACTOR_OPERAND_H

struct Actor;

// a single field ignores the index. arrays reject out-of-range indices
enum ActorOperandKind {
    // select a field of unit, model_unit or other. an unset other returns null
    ACTOR_OPERAND_UNIT = 1,
    ACTOR_OPERAND_MODEL_UNIT = 2,
    ACTOR_OPERAND_OTHER = 3,

    ACTOR_OPERAND_ID = 6, // an unsigned word
    ACTOR_OPERAND_ARGUMENT = 7, // signed or unsigned
    ACTOR_OPERAND_LIFE = 8, // signed word
    // use index as the parent's operand kind. requires a parent and a field
    // that accepts ACTOR_OPERAND_NO_INDEX
    ACTOR_OPERAND_PARENT = 11,

    // frame_steps is signed. the remaining frame fields are unsigned
    ACTOR_OPERAND_FRAME = 13,
    ACTOR_OPERAND_FRAME_START = 14,
    ACTOR_OPERAND_FRAME_END = 15,
    ACTOR_OPERAND_FRAME_STEPS = 16,
    ACTOR_OPERAND_FRAME_MODE = 17,

    // signed words
    ACTOR_OPERAND_PLACE_PART = 21,
    ACTOR_OPERAND_TURN_PART = 22,

    // Actor.points
    ACTOR_OPERAND_POSITION = 23,
    ACTOR_OPERAND_VELOCITY = 24,
    ACTOR_OPERAND_ACCELERATION = 25,
    ACTOR_OPERAND_ANGLES = 26,
    ACTOR_OPERAND_SPIN = 27,
    ACTOR_OPERAND_SPIN_RATE = 28,
    ACTOR_OPERAND_SCALE = 31,
    ACTOR_OPERAND_SCALE_FROM = 32,
    ACTOR_OPERAND_SCALE_CHANGE = 33,

    // alpha, alpha_from and alpha_to are floats. the rest are signed words
    ACTOR_OPERAND_SCALE_EASE = 34,
    ACTOR_OPERAND_SCALE_STEPS = 35,
    ACTOR_OPERAND_SCALE_STEP = 36,
    ACTOR_OPERAND_ALPHA = 37,
    ACTOR_OPERAND_ALPHA_FROM = 38,
    ACTOR_OPERAND_ALPHA_TO = 39,
    ACTOR_OPERAND_ALPHA_EASE = 40,
    ACTOR_OPERAND_ALPHA_STEPS = 41,
    ACTOR_OPERAND_ALPHA_STEP = 42,

    // four views of the actor's 32 bytes of local storage
    ACTOR_OPERAND_VALUE_POINTS = 43,
    ACTOR_OPERAND_VALUES = 44, // variables
    ACTOR_OPERAND_WORDS = 45,
    ACTOR_OPERAND_UNSIGNED_WORDS = 46,

    // shared by all scripts
    ACTOR_OPERAND_SHARED_WORDS = 47,
    ACTOR_OPERAND_SHARED_UNSIGNED_WORDS = 48,
    ACTOR_OPERAND_SHARED_VARIABLES = 49,
    ACTOR_OPERAND_SHARED_POINTS = 50,
    ACTOR_OPERAND_SHARED_MATRICES = 51, // point reads the translation
    ACTOR_OPERAND_FIXED = 52, // an ActorFixedOperand index

    ACTOR_OPERAND_FADE_FAR = 53, // a variable
    ACTOR_OPERAND_FADE_NEAR = 54, // a variable
    ACTOR_OPERAND_FADE = 55, // a word
    ACTOR_OPERAND_FADE_UNIT = 56 // an unsigned word
};

// commands that accept an immediate word take its value from index
#define ACTOR_OPERAND_INDEX (-2)
#define ACTOR_OPERAND_NO_INDEX (-1) // outside every array

// indices for unit, model unit and other
enum ActorUnitOperand {
    ACTOR_OPERAND_UNIT_POSITION = 0, // a point
    ACTOR_OPERAND_UNIT_TURN, // matrices[0]
    ACTOR_OPERAND_UNIT_VELOCITY, // a point
    // actor_operand_part selects a local part matrix below part_count or a
    // mesh node's world matrix otherwise. a point reads the translation and
    // needs a valid model and node matrix
    ACTOR_OPERAND_UNIT_PART,
    // points[actor_operand_part] below part_count
    ACTOR_OPERAND_UNIT_PART_POINT,
    ACTOR_OPERAND_UNIT_COLORING // an unsigned word
};

enum ActorFixedOperand {
    ACTOR_FIXED_1 = 1, // actor_fixed_1
    ACTOR_FIXED_2 = 2, // actor_fixed_2
    // constant points
    ACTOR_FIXED_ZERO = 3,
    ACTOR_FIXED_AXIS_X = 4,
    ACTOR_FIXED_AXIS_Y = 5,
    ACTOR_FIXED_AXIS_Z = 6,
    ACTOR_FIXED_AXIS_W = 7,
    // matrix_current or its translation
    ACTOR_FIXED_CURRENT = 8,
    ACTOR_FIXED_CAMERA = 9, // camera position
    // camera_matrices.view or its translation
    ACTOR_FIXED_VIEW = 10
};

struct ActorOperand {
    short kind; // an ActorOperandKind, or ACTOR_OPERAND_INDEX
    short index;
};

#define ACTOR_SHARED_WORDS 2
#define ACTOR_SHARED_UNSIGNED_WORDS 2
#define ACTOR_SHARED_VARIABLES 4
#define ACTOR_SHARED_POINTS 4
#define ACTOR_SHARED_MATRICES 1

extern float actor_shared_variables[ACTOR_SHARED_VARIABLES];
// floats reserved for scripts
extern float actor_fixed_1;
extern float actor_fixed_2;
// actor_part_select sets the index. point reads reject negative indices.
// matrix reads pass them to model_node_find as unsigned
extern short actor_operand_part;

// resolve destination and two sources. with two operands the destination
// doubles as the first source. failed lookups return null
void __stdcall actor_variable_operands(Actor *actor,
                                       const ActorOperand *operands,
                                       float *to[3], bool three);
void __stdcall actor_word_operands(Actor *actor, const ActorOperand *operands,
                                   short *to[3], bool three);
void __stdcall actor_unsigned_word_operands(Actor *actor,
                                            const ActorOperand *operands,
                                            unsigned short *to[3], bool three);
void __stdcall actor_point_operands(Actor *actor, const ActorOperand *operands,
                                    float *to[3], bool three);

#endif
