// internal Direct3D references, resource release and GPU-visible memory
#ifndef D3D8_RESOURCE_H
#define D3D8_RESOURCE_H
#include <d3d8types.h>
#include <xbox.h>

#include "d3d8/device.h"

// the processor reads a physical address, such as a texture's Data, at
// PHYSICAL_MAP plus that address. PHYSICAL_MASK takes contiguous memory's
// address back to its physical one. the Data of a push buffer, an index buffer
// or a fixup is the processor's address already
#define PHYSICAL_MAP 0x80000000
#define PHYSICAL_MASK 0x0fffffff

// @hack link: D3D_ALLOCATOR_ID uses the number. spelling it
// eXALLOCAllocatorId_D3D changes trail_haze_queue and map_page_draw
#define D3D_ALLOCATOR_ID 0x80

// allocation attributes for XMemAllocDefault and XMemFreeDefault. physical
// selects contiguous memory (1) or the title heap (0). zero == 1 clears the
// allocation. for contiguous memory, alignment 0 selects page alignment, 1
// selects page alignment below 16 MB and other values specify 1 << alignment
// bytes. protect is an XALLOC_MEMPROTECT_ value
#define D3D_ALLOC(physical, zero, alignment, protect)                          \
    ((unsigned int)(physical) << 31 | (zero) << 30 | (alignment) << 24 |       \
     D3D_ALLOCATOR_ID << 16 | (protect) << 28)

// free resource, its private data and the memory it owns. it first waits until
// the chip no longer uses resource, except for a surface over memory it doesn't
// own. neither the game nor Direct3D may still hold a reference to resource
void resource_destroy(D3DResource *resource);
// as resource_internal_release, but a surface that loses Direct3D's last
// reference gives up Direct3D's reference to its parent first
void resource_internal_release_with_parent(D3DResource *resource);

// create a surface for one level of parent using the data, Format and Size from
// texture_level_layout. the surface holds a reference to parent. the caller
// releases the surface. return null on allocation failure
D3DSurface *__stdcall surface_create(void *data, unsigned int format_word,
                                     unsigned int size_word,
                                     D3DResource *parent);
// make a surface with pixels of its own. it returns null when there is no
// memory. the caller releases it
D3DSurface *__stdcall image_surface_create(unsigned int width,
                                           unsigned int height,
                                           unsigned int format);
// make a surface for D3DDevice_PersistDisplay, its record and its pixels in one
// block of contiguous memory. it returns null when there is no memory. the
// caller frees it with MmFreeContiguousMemory
D3DSurface *__stdcall surface_create_contiguous(unsigned int width,
                                                unsigned int height,
                                                unsigned int format);

// return a surface's parent, or null for one without a parent or for a resource
// of another kind
inline D3DResource *resource_parent(D3DResource *resource)
{
    if ((resource->Common & D3DCOMMON_TYPE_MASK) == D3DCOMMON_TYPE_SURFACE) {
        return ((D3DSurface *)resource)->Parent;
    }
    return 0;
}

// whether Direct3D holds a reference to resource, or to a surface's parent
inline bool resource_is_held(D3DResource *resource)
{
    if (resource->Common & D3DCOMMON_INTREFCOUNT_MASK) {
        return true;
    }
    D3DResource *parent = resource_parent(resource);
    return parent && (parent->Common & D3DCOMMON_INTREFCOUNT_MASK);
}

// drop one internal reference and destroy the resource if neither Direct3D nor
// the game holds another
inline void resource_internal_release(D3DResource *resource)
{
    resource->Common -= D3DCOMMON_INTREFCOUNT_1;
    if (!(resource->Common &
          (D3DCOMMON_INTREFCOUNT_MASK | D3DCOMMON_REFCOUNT_MASK))) {
        resource_destroy(resource);
    }
}

// wait until the chip no longer uses resource. unlike
// D3DResource_BlockUntilNotBusy, it doesn't look at a surface's parent
// @hack spelling: Lock is read before the references test, though the later
// Lock test could read the field itself
__forceinline void resource_block_until_not_busy(D3DResource *resource)
{
    D3DDevice *device = D3D__pDevice;
    if (!device) {
        return;
    }
    unsigned int lock = resource->Lock;
    if (resource->Common & D3DCOMMON_INTREFCOUNT_MASK) {
        time_wait(device->time, TIME_WAIT_ALL);
        return;
    }
    if (lock) {
        time_wait(lock, TIME_WAIT_RESOURCE);
    }
}

// return the surface dimension in pixels
// @hack link: changing __forceinline to inline leaves calls to both helpers in
// movie_capture_service
__forceinline unsigned int surface_width(const D3DSurface *surface)
{
    if (surface->Size == 0) {
        return 1 << ((surface->Format & D3DFORMAT_USIZE_MASK) >>
                     D3DFORMAT_USIZE_SHIFT);
    }
    return (surface->Size & D3DSIZE_WIDTH_MASK) + 1;
}

__forceinline unsigned int surface_height(const D3DSurface *surface)
{
    if (surface->Size == 0) {
        return 1 << ((surface->Format & D3DFORMAT_VSIZE_MASK) >>
                     D3DFORMAT_VSIZE_SHIFT);
    }
    return ((surface->Size >> D3DSIZE_HEIGHT_SHIFT) &
            (D3DSIZE_HEIGHT_MASK >> D3DSIZE_HEIGHT_SHIFT)) +
           1;
}

// mark surface, or any parent it has, as used until device's next fence
inline void surface_stamp(D3DDevice *device, D3DSurface *surface)
{
    D3DResource *owner = surface;
    if (surface->Parent) {
        owner = surface->Parent;
    }
    owner->Lock = device->time;
}

// allocate contiguous memory with protect, an XALLOC_MEMPROTECT_ value. the
// block starts on a D3DTILE_ALIGNMENT when alignment is that value, and
// otherwise on a page. returns null when none is available
// @hack spelling: every switch case makes its own call. the switch could choose
// an alignment for a single call
inline void *contiguous_alloc(unsigned int bytes, unsigned int alignment,
                              unsigned int protect)
{
    switch (alignment) {
    case D3DTILE_ALIGNMENT:
        return XMemAllocDefault(bytes, D3D_ALLOC(1, 0, 14, protect));
    default:
        return XMemAllocDefault(bytes, D3D_ALLOC(1, 0, 12, protect));
    }
}

#endif
