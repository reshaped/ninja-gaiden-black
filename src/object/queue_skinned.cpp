// the skinned pass of a DRIVE_STILL_SKINNED object

#include "effect/skinned.h"
#include "object/drive.h"
#include "unit/unit.h"

// @hack link: __declspec(noinline), not a plain definition, keeps this function
// out of line in object_draw_prepare
__declspec(noinline) void object_skinned_prepare(int index)
{
    unit_skinned_pass_queue(&units[index]);
}
