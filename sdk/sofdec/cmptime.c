// compare timestamps expressed in different units

#include "sofdec/uty.h"

int UTY_CmpTime(int time_a, int unit_a, int time_b, int unit_b)
{
    return (__int64)time_a * unit_b <= (__int64)unit_a * time_b;
}
