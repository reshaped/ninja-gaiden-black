// resource type, reference counts, GPU usage and surfaces backed by texture
// levels or separate allocations

#include <d3d8.h>
#include <d3d8types.h>
#include <xbox.h>
#include "d3d8/device.h"
#include "d3d8/format.h"
#include "d3d8/resource.h"
#include "d3d8/section.h"

unsigned long __stdcall D3DResource_AddRef(D3DResource *resource)
{
    if ((resource->Common & D3DCOMMON_REFCOUNT_MASK) == 0) {
        // @hack link: read Parent here. calling resource_parent changes the
        // code of texture_taps_draw, which calls this function out of line
        if ((resource->Common & D3DCOMMON_TYPE_MASK) ==
            D3DCOMMON_TYPE_SURFACE) {
            D3DResource *parent = ((D3DSurface *)resource)->Parent;
            if (parent) {
                D3DResource_AddRef(parent);
            }
        }
    }
    return ++resource->Common & D3DCOMMON_REFCOUNT_MASK;
}

unsigned long __stdcall D3DResource_Release(D3DResource *resource)
{
    if ((resource->Common & D3DCOMMON_REFCOUNT_MASK) == 1) {
        D3DResource *parent = resource_parent(resource);
        if (parent) {
            D3DResource_Release(parent);
        }
        if ((resource->Common & D3DCOMMON_INTREFCOUNT_MASK) == 0) {
            resource_destroy(resource);
            return 0;
        }
    }
    return --resource->Common & D3DCOMMON_REFCOUNT_MASK;
}

int __fastcall D3DResource_GetType(D3DResource *resource)
{
    switch (resource->Common & D3DCOMMON_TYPE_MASK) {
    case D3DCOMMON_TYPE_VERTEXBUFFER:
        return D3DRTYPE_VERTEXBUFFER;
    case D3DCOMMON_TYPE_INDEXBUFFER:
        return D3DRTYPE_INDEXBUFFER;
    case D3DCOMMON_TYPE_PUSHBUFFER:
        return D3DRTYPE_PUSHBUFFER;
    case D3DCOMMON_TYPE_PALETTE:
        return D3DRTYPE_PALETTE;
    case D3DCOMMON_TYPE_TEXTURE: {
        unsigned int format = ((D3DTexture *)resource)->Format;
        if (format & D3DFORMAT_CUBEMAP) {
            return D3DRTYPE_CUBETEXTURE;
        }
        if ((format & D3DFORMAT_DIMENSION_MASK) >
            2 << D3DFORMAT_DIMENSION_SHIFT) {
            return D3DRTYPE_VOLUMETEXTURE;
        }
        return D3DRTYPE_TEXTURE;
    }
    case D3DCOMMON_TYPE_SURFACE:
        if ((((D3DSurface *)resource)->Format & D3DFORMAT_DIMENSION_MASK) >
            2 << D3DFORMAT_DIMENSION_SHIFT) {
            return D3DRTYPE_VOLUME;
        }
        return D3DRTYPE_SURFACE;
    case D3DCOMMON_TYPE_FIXUP:
        return D3DRTYPE_FIXUP;
    default:
        __assume(0);
    }
}

int __fastcall D3DResource_IsBusy(D3DResource *resource)
{
    // @hack spelling: D3D__pDevice is read first, and a held resource is
    // tested for both in the parent branch and after it, rather than reading
    // the device in the time_is_pending call and testing once before taking
    // the parent
#ifdef NGB_ARM64
    D3DResource *parent = resource_parent(resource);
#else
    D3DDevice *device = D3D__pDevice;
    D3DResource *parent = resource_parent(resource);
#endif
    if (parent) {
        if (resource_is_held(resource)) {
            return 1;
        }
        resource = parent;
    }
    if (resource_is_held(resource)) {
        return 1;
    }
    // @hack spelling: busy holds the answer until after the !busy test. that
    // branch could clear Lock and return 0 directly
#ifdef NGB_ARM64
    int busy = resource->Lock && time_is_pending(D3D__pDevice, resource->Lock);
#else
    int busy = resource->Lock && time_is_pending(device, resource->Lock);
#endif
    if (!busy) {
        resource->Lock = 0;
    }
    return busy;
}

D3DSurface *__stdcall surface_create(void *data, unsigned int format_word,
                                     unsigned int size_word,
                                     D3DResource *parent)
{
    D3DSurface *surface = (D3DSurface *)XMemAllocDefault(
        sizeof(D3DSurface), D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!surface) {
        return 0;
    }
    surface->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_SURFACE | 1;
#ifdef NGB_ARM64
    // the level's offset, passed in a pointer
    surface->Data = (unsigned int)(__UINTPTR_TYPE__)data & PHYSICAL_MASK;
#else
    surface->Data = (unsigned int)data & PHYSICAL_MASK;
#endif
    surface->Format = format_word;
    surface->Size = size_word;
    surface->Parent = parent;
    surface->Lock = 0;
    D3DResource_AddRef(parent);
    return surface;
}

D3DSurface *__stdcall image_surface_create(unsigned int width,
                                           unsigned int height,
                                           unsigned int format)
{
    unsigned int format_word, size_word;
    unsigned int bytes = texture_header_encode(width, height, 1, 1, format, 0,
                                               0, 0, &format_word, &size_word);
#ifdef NGB_ARM64
    D3DSurface *surface = ngb::allocate_surface(bytes);
    if (!surface) {
        return 0;
    }
#else
    D3DSurface *surface = (D3DSurface *)XMemAllocDefault(
        sizeof(D3DSurface), D3D_ALLOC(0, 1, 4, XALLOC_MEMPROTECT_READWRITE));
    if (!surface) {
        return 0;
    }
    void *data = XMemAllocDefault(
        bytes, D3D_ALLOC(1, 0, 6, XALLOC_MEMPROTECT_WRITECOMBINE));
    if (!data) {
        XMemFreeDefault(surface,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        return 0;
    }
#endif
    surface->Common = D3DSURFACE_OWNSMEMORY | D3DCOMMON_D3DCREATED |
                      D3DCOMMON_TYPE_SURFACE | 1;
#ifndef NGB_ARM64
    surface->Data = (unsigned int)data & PHYSICAL_MASK;
#endif
    surface->Format = format_word;
    surface->Size = size_word;
    surface->Parent = 0;
    surface->Lock = 0;
    return surface;
}
