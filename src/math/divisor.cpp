#include "math/divisor.h"
#include "math/scalar.h"

// use absolute values. a zero argument gives zero
int greatest_common_divisor(int a, int b)
{
    int result = 1;
    int factor;
    if (a == 0 || b == 0) {
        return 0;
    }
    a = ABS(a);
    b = ABS(b);
    if (a == b) {
        return a;
    }
    if (a > b) {
        int held = a;
        a = b;
        b = held;
    }
    for (;;) {
        if (b % a == 0) {
            result *= a;
            break;
        }
        for (factor = 2; factor < a; factor++) {
            if (a % factor == 0 && b % factor == 0) {
                break;
            }
        }
        if (a <= factor) {
            break;
        }
        result *= factor;
        a /= factor;
        b /= factor;
    }
    return result;
}

int least_common_multiple(int a, int b)
{
    return a * b / greatest_common_divisor(a, b);
}
