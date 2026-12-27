#include "unit/unit.h"

// native counterpart of unit/units.asm. the point alias is expressed at
// its single use so a larger Unit still refers to the same storage
alignas(16) Unit units[UNITS];
