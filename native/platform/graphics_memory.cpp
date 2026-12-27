#include "graphics_memory.h"
#include "bound.h"
#include "system/main.h"
#include <d3d8.h>
#include <xgraphics.h>
#include <xbox.h>
#include "d3d8/resource.h"
#include <cstdlib>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <unordered_map>

void swizzle_masks(unsigned width, unsigned height, unsigned *u, unsigned *v);

namespace
{
// A CPU allocation holds its header and its writable data together. Keep
// Data as a byte offset so the SDK can still calculate level offsets.
constexpr unsigned alignment = 128;
struct Block {
    std::unique_ptr<void, decltype(&std::free)> memory;
    size_t bytes;
    bool written = false; // the game has asked for its data
};
thread_local std::unordered_map<const D3DResource *, Block> storage;

template <class T> T *allocate(unsigned bytes)
{
    static_assert(sizeof(T) <= alignment);
    void *p = nullptr;
    if (!bytes || bytes > PHYSICAL_MASK - alignment ||
        posix_memalign(&p, alignment, alignment + bytes)) {
        return nullptr;
    }
    Block block{{p, std::free}, alignment + bytes};
    auto *header = new (p) T{};
    header->Data = alignment;
    storage.emplace(header, std::move(block));
    return header;
}
} // namespace

namespace ngb
{
void check_movie_surfaces(uintptr_t first, uintptr_t second, unsigned bytes)
{
    const auto &heap = system_state.blocks[0];
    auto start = reinterpret_cast<uintptr_t>(heap.address);
    if (first > second) {
        std::swap(first, second);
    }
    if (!start || !bytes || first < start || second - first < bytes ||
        second - start > heap.size || heap.size - (second - start) < bytes) {
        throw std::runtime_error("invalid or overlapping movie surfaces");
    }
}

D3DTexture *allocate_texture(unsigned bytes)
{
    return allocate<D3DTexture>(bytes);
}

D3DSurface *allocate_surface(unsigned bytes)
{
    return allocate<D3DSurface>(bytes);
}

unsigned char *graphics_data(D3DResource *resource, unsigned address,
                             unsigned bytes)
{
    auto &block = find_bound(storage, resource, "graphics memory");
    size_t offset = address & ~PHYSICAL_MAP;
    if (offset < alignment || offset > block.bytes ||
        bytes > block.bytes - offset) {
        throw std::runtime_error("graphics access outside resource");
    }
    block.written = true;
    return static_cast<unsigned char *>(block.memory.get()) + offset;
}

const unsigned char *written_texels(const D3DResource *texture, unsigned &bytes)
{
    const auto found = storage.find(texture);
    if (found == storage.end() || !found->second.written ||
        (texture->Common & D3DCOMMON_TYPE_MASK) != D3DCOMMON_TYPE_TEXTURE) {
        return nullptr;
    }
    bytes = unsigned(found->second.bytes) - alignment;
    return static_cast<const unsigned char *>(found->second.memory.get()) +
           alignment;
}
} // namespace ngb

D3DResource *D3DDevice_CreateVertexBuffer2(unsigned size)
{
    auto *buffer = allocate<D3DResource>(size);
    if (buffer) {
        buffer->Common = D3DCOMMON_D3DCREATED | D3DCOMMON_TYPE_VERTEXBUFFER | 1;
    }
    return buffer;
}

void D3DResource_BlockUntilNotBusy(D3DResource *resource)
{
    // The renderer receives owned snapshots. A live device lock here would
    // require a real completion before allowing the original write. As in
    // sdk/d3d8/push/push.cpp, nothing is busy once the device is gone.
    if ((!resource->Lock || D3D__pDevice) && D3DResource_IsBusy(resource)) {
        throw std::runtime_error("source resource still in use");
    }
}

void resource_destroy(D3DResource *resource)
{
    // The SDK owns the level header. Its parent owns the pixels and
    // D3DResource_Release has already dropped that reference.
    if ((resource->Common & D3DCOMMON_TYPE_MASK) == D3DCOMMON_TYPE_SURFACE &&
        !(resource->Common & D3DSURFACE_OWNSMEMORY) &&
        static_cast<D3DSurface *>(resource)->Parent) {
        XMemFreeDefault(resource,
                        D3D_ALLOC(0, 0, 4, XALLOC_MEMPROTECT_READWRITE));
        return;
    }
    D3DResource_BlockUntilNotBusy(resource);
    if (!storage.erase(resource)) {
        throw std::runtime_error("release of unowned graphics resource");
    }
}

unsigned lowest_set_bit(unsigned value)
{
    if (!value) {
        throw std::runtime_error("zero texture dimension");
    }
    return __builtin_ctz(value);
}

// The recovered fast paths use x86 block copies. Keep the SDK's address
// masks and use scalar writes for linear rows supplied by the game.
void XGSwizzleRect(const void *source, unsigned pitch, const D3DRECT *area,
                   void *dest, unsigned width, unsigned height,
                   const POINT *point, unsigned pixel_bytes)
{
    if (!source || !dest || area || point || !width || !height ||
        (width & (width - 1)) || (height & (height - 1)) || width > 4096 ||
        height > 4096 ||
        (pixel_bytes != 1 && pixel_bytes != 2 && pixel_bytes != 4)) {
        throw std::runtime_error("unsupported texture swizzle");
    }
    if (!pitch) {
        pitch = width * pixel_bytes;
    }
    if (pitch < width * pixel_bytes) {
        throw std::runtime_error("truncated texture row");
    }
    Swizzler index;
    swizzle_masks(width, height, &index.m_MaskU, &index.m_MaskV);
    auto *from = static_cast<const unsigned char *>(source);
    auto *to = static_cast<unsigned char *>(dest);
    for (unsigned y = 0; y < height; ++y, index.IncV()) {
        index.SetU(0);
        for (unsigned x = 0; x < width; ++x, index.IncU()) {
            std::memcpy(to + index.Get2D() * pixel_bytes,
                        from + size_t(y) * pitch + x * pixel_bytes,
                        pixel_bytes);
        }
    }
}
