#include <algorithm>
#include <cassert>
#include "math/angle.h"
#include "math/ease.h"
#include "math/sort.h"
#include "render/color.h"
#include "ui/number.h"

static void angles()
{
    // sectors wrap around zero and include only their lower boundary
    for (int turn = -ANGLE_TURN; turn <= ANGLE_TURN; turn += ANGLE_TURN) {
        int half = ANGLE_TURN / 16;
        int mask = ANGLE_SECTOR_EIGHTH_ABOUT(0);
        assert(!angle_in_sectors(turn - half - 1, mask));
        assert(angle_in_sectors(turn - half, mask));
        assert(angle_in_sectors(turn, mask));
        assert(angle_in_sectors(turn + half - 1, mask));
        assert(!angle_in_sectors(turn + half, mask));
    }

    // bands keep whole turns and include their upper boundary
    assert(angle_in_bands(-ANGLE_TURN, ANGLE_BAND_SIXTH));
    assert(angle_in_bands(ANGLE_TURN / 6, ANGLE_BAND_SIXTH));
    assert(angle_in_bands(ANGLE_TURN / 6 + 1, ANGLE_BAND_THIRD));
    assert(angle_in_bands(ANGLE_TURN / 3, ANGLE_BAND_THIRD));
    assert(angle_in_bands(ANGLE_TURN, ANGLE_BAND_BEYOND));
}

static void easing()
{
    Ease e = {EASE_IN_SQUARE, 0, 2, {4, 12}};
    float value = 0;
    assert(ease_step(&e, &value) == EASE_STEP_BEFORE_LAST && value == 4);
    assert(ease_step(&e, &value) == EASE_STEP_BEFORE_LAST && value == 6);
    assert(ease_step(&e, &value) == EASE_STEP_LAST && value == 12);
    assert(ease_step(&e, &value) == EASE_STEP_PAST && value == 12);

    e.curve = EASE_NONE;
    value = -1;
    assert(ease_step(&e, &value) == EASE_STEP_NONE && value == -1);
}

static void sorting()
{
    const float keys[] = {3, 1, 2, 1, 0};
    int indices[] = {0, 1, 2, 3, 4};
    do {
        for (int reverse = 0; reverse <= 1; reverse++) {
            int order[5];
            std::copy(indices, indices + 5, order);
            order_sort_by_keys(5, order, keys, reverse);
            assert(std::is_permutation(order, order + 5, indices));
            for (int i = 1; i < 5; i++) {
                float a = keys[order[i - 1]];
                float b = keys[order[i]];
                assert(reverse ? a >= b : a <= b);
            }
        }
    } while (std::next_permutation(indices, indices + 5));
}

static void digits()
{
    unsigned short out[] = {0, 0, 0, 42};
    assert(number_digits_split(out, 17, 3) == 2);
    assert(out[0] == 7 && out[1] == 1 && out[2] == 0);
    assert(number_digits_split(out, 1000, 3) == 3);
    assert(out[0] == 9 && out[1] == 9 && out[2] == 9 && out[3] == 42);
    assert(number_digits_split(out, 123, 0) == 0 && out[0] == 9);
}

static void colors()
{
    const float rgba[] = {255, 128, 0, 64};
    const float unit[] = {2, 0.5F, -1, 0.25F};
    assert(color_pack(rgba) == 0x40ff8000);
    assert(color_pack_unit(unit) == color_pack(rgba));
    assert(color_blend(OPAQUE_BLACK, OPAQUE_WHITE, 0.5F) == 0xff7f7f7f);
    assert(color_scale(color_pack(rgba), 0.5F, 1) == 0x407f4000);
}

int main()
{
    angles();
    easing();
    sorting();
    digits();
    colors();
}
