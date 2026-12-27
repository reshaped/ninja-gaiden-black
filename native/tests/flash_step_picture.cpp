// Which places the camera of Flash Step takes to be in the picture.
#include "flash_step/landing.h"
#include "flash_step/numbers.h"
#include "flash_step/view.h"
#include "camera/view.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "render/graphics.h"
#include <cassert>

namespace ngb::flash
{
// The plan of a shot asks for these, and none is made here.
bool foe_is_same(const Foe &)
{
    assert(!"no opponent");
    return false;
}
float landing_feet(const Landing &)
{
    assert(!"no landing");
    return 0;
}
} // namespace ngb::flash

void check_flash_step_picture()
{
    const auto view = camera_matrices.view;
    const auto angle = camera.view_angle;
    const auto flags = present_parameters.Flags;
    // The eye is at the origin and sees as far up as ahead.
    matrix_identity(&camera_matrices.view);
    camera.view_angle = 90 * DEGREES_TO_RADIANS;
    constexpr float ahead = 10;
    const auto holds = [&](float shape, float across) {
        return ngb::flash::view_holds({across * shape * ahead, 0, ahead});
    };
    for (const unsigned wide : {0U, unsigned(D3DPRESENTFLAG_WIDESCREEN)}) {
        present_parameters.Flags = wide;
        const float shape = wide ? ASPECT_WIDE : ASPECT_NARROW;
        for (const float side : {-1.F, 1.F}) {
            assert(holds(shape, side * (ngb::flash::picture_inside - .05F)));
            assert(!holds(shape, side * (ngb::flash::picture_inside + .05F)));
            // Near the side of a 4:3 picture there is room left in a wide one.
            assert(holds(ASPECT_NARROW, side * .95F) == (wide != 0));
        }
    }
    camera_matrices.view = view;
    camera.view_angle = angle;
    present_parameters.Flags = flags;
}
