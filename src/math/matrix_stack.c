// the linker places C common symbols after the other zero-initialized data

#include "math/matrix.h"
#include "math/matrix_stack.h"

struct Matrix *matrix_stack_end;

struct Matrix *matrix_stack_first;

struct Matrix *matrix_top;
