// sort indices by the corresponding keys
#ifndef MATH_SORT_H
#define MATH_SORT_H

// sort indices in order by ascending key unless descending is set. ties are
// unstable
void order_sort_by_keys(int count, int *order, const float *keys,
                        int descending);

#endif
