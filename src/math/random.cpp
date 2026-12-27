#include <stdlib.h>
#include "math/random.h"

int random_below(int limit)
{
    return rand() * limit / (RAND_MAX + 1);
}
