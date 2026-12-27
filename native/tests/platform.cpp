#include <algorithm>
#include <cassert>
#include <cmath>
#include <climits>
#include <cstring>
#include <d3dx8math.h>
#include "arm_save_text.h"
#include "math/float.h"
#include "math/matrix_stack.h"
#include "render/draw_queue.h"

// Exercise a pointer, a signed count and a no-argument callback via the same
// ordered draw tree used by the loading cover.
namespace
{
int ordered;

void accept_pointer(int *value)
{
    assert(value == &ordered && *value == 0);
    ++*value;
}

void accept_integer(int count)
{
    assert(count == -4 && ordered == 1);
    ++ordered;
}

void accept_empty()
{
    assert(ordered == 2);
    ++ordered;
}

void check_draw_arguments()
{
    assert(reinterpret_cast<DrawArgument>(&ordered) >> 32);
    draw_queue_reset();
    DrawItem first{reinterpret_cast<DrawArgument>(&ordered),
                   DRAW_CALLBACK(accept_pointer),
                   {0}};
    DrawItem second{-4, DRAW_CALLBACK(accept_integer), {1}};
    DrawItem third{0, DRAW_CALLBACK(accept_empty), {2}};
    draw_queue_add(DRAW_GROUP_FRAME, &third, DRAW_LAST);
    draw_queue_add(DRAW_GROUP_FRAME, &first, DRAW_LAST);
    draw_queue_add(DRAW_GROUP_FRAME, &second, DRAW_LAST);
    draw_queue_run(DRAW_GROUP_FRAME);
    assert(ordered == 3);
    draw_queue_reset();
}
} // namespace

void check_platform()
{
    check_draw_arguments();
    assert(float_to_int(-7.875F) == -7);
    assert(float_to_int(2147483648.0F) == INT_MIN);
    assert(float_to_int(-INFINITY) == INT_MIN);
    assert(float_to_int(NAN) == INT_MIN);
    Matrix scale, offset;
    D3DXMatrixScaling(&scale, 2, 4, 8);
    scale._12 = scale._23 = scale._31 = 4;
    matrix_identity(&offset);
    offset._41 = 3;
    offset._42 = -2;
    offset._43 = 5;
    D3DXMatrixMultiply(&offset, &scale, &offset);
    float p[] = {1, 2, 3, 0};
    point_transform_inline(p, p, &offset);
    assert(p[0] == 17 && p[1] == 10 && p[2] == 37 && p[3] == 1);
    matrix_stack_reset();
    matrix_current = offset;
    matrix_load_inverse(&matrix_current);
    point_transform_inline(p, p, &matrix_current);
    assert(std::fabs(p[0] - 1) < 0.00001F && std::fabs(p[1] - 2) < 0.00001F &&
           std::fabs(p[2] - 3) < 0.00001F && p[3] == 1);
    matrix_transform_direction(&offset, p, p);
    assert(p[0] == 14 && p[1] == 12 && p[2] == 32);
    D3DXMatrixMultiply(&scale, &scale, &scale);
    assert(scale._11 == 4 && scale._12 == 24 && scale._13 == 16);
    assert(scale._21 == 16 && scale._22 == 16 && scale._23 == 48);
    assert(scale._31 == 40 && scale._32 == 16 && scale._33 == 64);

    // libc++ may call Darwin wmemchr for integer searches at wchar_t width.
    const unsigned short files[] = {0xffff, 2015, 2016, 2017};
    assert(std::find(files, files + 4, 2015U) == files + 1);
    char16_t time[16], label[32], copy[32];
    save_name_format(time, 16, u"%03d:%02d", 8, 5);
    save_name_format(label, 32, u"%d. \u6642 %s", 11, time);
    save_name_copy(copy, label, 32);
    constexpr char16_t expected[] = u"11. \u6642 008:05";
    assert(!std::memcmp(expected, copy, sizeof(expected)));
    assert(save_name_number(copy, 32) == 11);
    assert(save_name_equal(copy, label, 32));
    label[4] ^= 0x100;
    assert(!save_name_equal(copy, label, 32));
    assert(!save_name_equal(u"", copy, 32) && save_name_equal(u"", u"", 1));
}
