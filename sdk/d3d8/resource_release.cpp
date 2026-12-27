// releasing the last internal reference to a surface also drops a reference to
// its parent

#include <d3d8types.h>
#include "d3d8/resource.h"
#include "d3d8/section.h"

void resource_internal_release_with_parent(D3DResource *resource)
{
    if ((resource->Common & D3DCOMMON_INTREFCOUNT_MASK) ==
        D3DCOMMON_INTREFCOUNT_1) {
        D3DResource *parent = resource_parent(resource);
        if (parent) {
            resource_internal_release(parent);
        }
        if ((resource->Common & D3DCOMMON_REFCOUNT_MASK) == 0) {
            resource_destroy(resource);
            return;
        }
    }
    resource->Common -= D3DCOMMON_INTREFCOUNT_1;
}
