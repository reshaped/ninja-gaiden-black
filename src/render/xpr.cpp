#include <d3d8.h>
#include <d3d8types.h>
#include "d3d8/resource.h"
#include "render/xpr.h"
#include "system/compiler.h"

// index and push buffers keep the processor's address of their data. the
// graphics chip reads the others by physical address
static inline void xpr_resource_register(D3DResource *resource,
                                         unsigned int base)
{
#ifdef NGB_ARM64
    // the checked XPR view resolves Data against its owning allocation.
    // keep the 32-bit offsets and update the index buffer flags
    (void)base;
    if ((resource->Common & (XPR_BLOCK_MARK | D3DCOMMON_TYPE_MASK)) ==
        D3DCOMMON_TYPE_INDEXBUFFER) {
        resource->Common = D3DCOMMON_TYPE_INDEXBUFFER | 1;
        resource->Lock = 0;
    }
#else
    unsigned int data;
    // @hack redundant: the extra bit in this type mask belongs to the block
    // marker. resources always leave it clear
    if ((resource->Common & (XPR_BLOCK_MARK | D3DCOMMON_TYPE_MASK)) ==
        D3DCOMMON_TYPE_INDEXBUFFER) {
        data = resource->Data;
        resource->Common = D3DCOMMON_TYPE_INDEXBUFFER | 1;
        data += base;
        resource->Lock = 0;
    } else {
        // @hack redundant: retain the barrier before adding the base address
        _WriteBarrier();
        data = resource->Data + base;
        if ((resource->Common & D3DCOMMON_TYPE_MASK) !=
            D3DCOMMON_TYPE_PUSHBUFFER) {
            data &= PHYSICAL_MASK;
        }
    }
    resource->Data = data;
#endif
}

int xpr_resource_header_size(D3DResource *resource)
{
    switch (D3DResource_GetType(resource)) {
    case D3DRTYPE_TEXTURE:
    case D3DRTYPE_VOLUMETEXTURE:
    case D3DRTYPE_CUBETEXTURE:
        return sizeof(D3DBaseTexture);
    case D3DRTYPE_VERTEXBUFFER:
    case D3DRTYPE_INDEXBUFFER:
    case D3DRTYPE_PALETTE:
        return sizeof(D3DResource);
    case D3DRTYPE_PUSHBUFFER:
        return sizeof(D3DPushBuffer);
    default:
        return 0;
    }
}

XprReader *xpr_register(XprReader *reader, XPR_HEADER *header)
{
    reader->header = header;
    int registered = 0;
    if (header->dwMagic == XPR_MAGIC_REGISTERED) {
        registered = 1;
    } else if (header->dwMagic != XPR_MAGIC) {
        reader->valid = 0;
        return reader;
    }
#ifdef NGB_ARM64
    unsigned int base = header->dwHeaderSize;
#else
    unsigned int base = (unsigned int)header + header->dwHeaderSize;
#endif
    unsigned int *word = (unsigned int *)(header + 1);
    reader->first_block = 0;
    reader->first = 0;
    reader->block_at = XPR_READER_BLOCK_START;
    reader->at = XPR_READER_START;
    if (*word == XPR_BLOCK_MARK) {
        reader->first_block = word;
        do {
            word++;
            word =
                (unsigned int *)((char *)word + *word + sizeof(unsigned int));
        } while (*word == XPR_BLOCK_MARK);
    }
    D3DResource *resource = (D3DResource *)word;
    if (!(resource->Common & XPR_END_BITS)) {
        reader->first = resource;
        if (!registered) {
            do {
                xpr_resource_register(resource, base);
                resource = (D3DResource *)((char *)resource +
                                           xpr_resource_header_size(resource));
            } while (!(resource->Common & XPR_END_BITS));
        }
    }
    reader->header->dwMagic = XPR_MAGIC_REGISTERED;
    reader->valid = 1;
    return reader;
}

D3DResource *xpr_reader_next(XprReader *reader)
{
    if (!reader->at) {
        return 0;
    }
    if (reader->at == XPR_READER_START) {
        reader->at = reader->first;
        return reader->at;
    }
    reader->at = (D3DResource *)((char *)reader->at +
                                 xpr_resource_header_size(reader->at));
    if (reader->at->Common & XPR_END_BITS) {
        reader->at = 0;
    }
    return reader->at;
}
