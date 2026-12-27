#include <stdlib.h>

void operator delete(void *block)
{
    free(block);
}
