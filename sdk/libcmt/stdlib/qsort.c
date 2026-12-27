#include <limits.h>
#include <stdlib.h>

typedef int (*QsortCompare)(const void *, const void *);

static void swap(char *a, char *b, size_t width)
{
    if (a == b) {
        return;
    }
    while (width--) {
        char byte = *a;

        *a++ = *b;
        *b++ = byte;
    }
}

// sort the elements from first to last, last included, by selection
static void shortsort(char *first, char *last, size_t width,
                      QsortCompare compare)
{
    while (last > first) {
        char *largest = first;
        char *element;

        for (element = first + width; element <= last; element += width) {
            if (compare(element, largest) > 0) {
                largest = element;
            }
        }
        swap(largest, last, width);
        last -= width;
    }
}

// the most elements that qsort leaves to shortsort
#define SHORTSORT_MAX 8

// sort the shorter partition first. with k partitions waiting, the current one
// has at most num >> k elements. a split needs more than SHORTSORT_MAX
// elements, so num < 2^32 limits k to 28 before a split adds one more
#define WAITING_MAX (CHAR_BIT * sizeof(void *) - 2)

void qsort(void *base, size_t num, size_t width, QsortCompare compare)
{
    char *first, *last;
    char *waiting_first[WAITING_MAX], *waiting_last[WAITING_MAX];
    int waiting_count;

    if (num < 2 || width == 0) {
        return;
    }

    waiting_count = 0;
    first = base;
    last = first + width * (num - 1);

    for (;;) {
        size_t count = (last - first) / width + 1;

        if (count <= SHORTSORT_MAX) {
            shortsort(first, last, width, compare);
        } else {
            char *pivot = first + (count / 2) * width;
            char *left, *right;

            if (compare(first, pivot) > 0) {
                swap(first, pivot, width);
            }
            if (compare(first, last) > 0) {
                swap(first, last, width);
            }
            if (compare(pivot, last) > 0) {
                swap(pivot, last, width);
            }

            // two loops, so that the pivot is never compared with itself
            left = first;
            right = last;
            for (;;) {
                if (pivot > left) {
                    do {
                        left += width;
                    } while (left < pivot && compare(left, pivot) <= 0);
                }
                if (pivot <= left) {
                    do {
                        left += width;
                    } while (left <= last && compare(left, pivot) <= 0);
                }
                do {
                    right -= width;
                } while (right > pivot && compare(right, pivot) > 0);
                if (right < left) {
                    break;
                }
                swap(left, right, width);
                // only right's scan can end on the pivot, which the swap has
                // then moved to left
                if (pivot == right) {
                    pivot = left;
                }
            }

            // right moves on down past elements equal to the pivot, which stay
            // between the two parts
            // @hack redundant: right += width and an always-true pivot < right
            // test lead into a do loop that subtracts width again. a while loop
            // needs neither the addition nor the test
            right += width;
            if (pivot < right) {
                do {
                    right -= width;
                } while (right > pivot && compare(right, pivot) == 0);
            }
            if (pivot >= right) {
                do {
                    right -= width;
                } while (right > first && compare(right, pivot) == 0);
            }

            if (right - first >= last - left) {
                if (first < right) {
                    waiting_first[waiting_count] = first;
                    waiting_last[waiting_count] = right;
                    ++waiting_count;
                }
                if (left < last) {
                    first = left;
                    continue;
                }
            } else {
                if (left < last) {
                    waiting_first[waiting_count] = left;
                    waiting_last[waiting_count] = last;
                    ++waiting_count;
                }
                if (first < right) {
                    last = right;
                    continue;
                }
            }
        }

        --waiting_count;
        if (waiting_count < 0) {
            return;
        }
        first = waiting_first[waiting_count];
        last = waiting_last[waiting_count];
    }
}
