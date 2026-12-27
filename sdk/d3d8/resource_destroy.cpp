// once the last reference is gone, free private data, any Direct3D-owned memory
// and the resource record

#include <d3d8.h>
#include <d3d8types.h>
#include <unknwn.h>
#include <xbox.h>
#include "d3d8/resource.h"
#include "d3d8/section.h"

// data attached to a resource, a link of private_data_list
struct PrivateData {
    PrivateData *next;
    D3DResource *resource;
    char unk_8[0x14];
    unsigned int flags; // D3DSPD_ bits
    // release with the data if flags contains D3DSPD_IUNKNOWN
    IUnknown *object;
};

// the private data of every resource. nothing in the game attaches any
PrivateData *private_data_list;

void __stdcall private_data_free(D3DResource *resource)
{
    PrivateData **link = &private_data_list;
    PrivateData *data = *link;
    while (data) {
        if (data->resource == resource) {
            *link = data->next;
            if (data->flags & D3DSPD_IUNKNOWN) {
                data->object->Release();
            }
            XMemFreeDefault(data,
                            D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
            data = *link;
        } else {
            link = &data->next;
            data = data->next;
        }
    }
}

void resource_destroy(D3DResource *resource)
{
    unsigned int type = resource->Common & D3DCOMMON_TYPE_MASK;
    if (type != D3DCOMMON_TYPE_SURFACE ||
        (resource->Common & D3DSURFACE_OWNSMEMORY)) {
        D3DResource_BlockUntilNotBusy(resource);
    }
    private_data_free(resource);
    if (type == D3DCOMMON_TYPE_SURFACE) {
        if (resource->Common & D3DSURFACE_OWNSMEMORY) {
            XMemFreeDefault((void *)(resource->Data | PHYSICAL_MAP),
                            D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        }
    } else if (type == D3DCOMMON_TYPE_PUSHBUFFER) {
        if (!(resource->Common & D3DPUSHBUFFER_RUN_USING_CPU_COPY)) {
            XMemFreeDefault((void *)resource->Data,
                            D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
        }
    } else if (type != D3DCOMMON_TYPE_INDEXBUFFER &&
               type != D3DCOMMON_TYPE_FIXUP) {
        XMemFreeDefault((void *)(resource->Data | PHYSICAL_MAP),
                        D3D_ALLOC(1, 0, 1, XALLOC_MEMPROTECT_READWRITE));
    }
    XMemFreeDefault(resource, D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
}
