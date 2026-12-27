#include "math/sort.h"

void order_sort_by_keys(int count, int *order, const float *keys,
                        int descending)
{
    int i, j;
    if (descending) {
        for (i = 0; i < count - 1; i++) {
            int best = i;
            for (j = i + 1; j < count; j++) {
                if (keys[order[best]] < keys[order[j]]) {
                    best = j;
                }
            }
            if (best != i) {
                int held = order[i];
                order[i] = order[best];
                order[best] = held;
            }
        }
    } else {
        for (i = 0; i < count - 1; i++) {
            int best = i;
            for (j = i + 1; j < count; j++) {
                if (keys[order[best]] > keys[order[j]]) {
                    best = j;
                }
            }
            if (best != i) {
                int held = order[i];
                order[i] = order[best];
                order[best] = held;
            }
        }
    }
}
