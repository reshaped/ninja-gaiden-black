#pragma once
#include "packed_record.h"
#include <stddef.h>
#include <type_traits>

struct ModelFile;
struct PieceParticleEntry;
struct PtwvBlock;
struct PtwvGroup;
struct PtwvPoint;
struct ModelXprHeader;
struct Mesh;
struct ClothMesh;
struct MeshRuns;
struct XPR_HEADER;
struct D3DResource;

namespace ngb
{
// Unloading a block only marks its memory free. The game can still read a model
// there until something else is written over it, and does so when play restarts
// with the units of a lost game. All pointers in these native directories
// therefore expire with the file's bytes, not with its load block.
void bind_model(ModelFile *file, int bytes);
void release_model(ModelFile *file);
// Whoever writes into the file heap calls this. It discards each released
// directory whose file lies under the new bytes.
void model_bytes_replaced(const void *start, size_t bytes);
// Lists the directories for tests and returns their number.
struct BoundModel {
    ModelFile *file;
    size_t bytes;
    bool released;
};
size_t bound_models(BoundModel *out, size_t limit);
PieceParticleEntry *particle_entry(ModelFile *file, unsigned section,
                                   unsigned index, unsigned stride);
// The native copy of an entry whose pointers count from the entry itself.
void *widen_extra(ModelFile *file, unsigned section, unsigned index,
                  const PackedLayout &layout);
template <const auto &Layout>
auto *bind_extra(ModelFile *file, unsigned section, unsigned index)
{
    using Record = std::remove_reference_t<decltype(Layout)>;
    static_assert(Layout.fits(), "a pointer is not where the file has it");
    return static_cast<typename Record::Native *>(
        widen_extra(file, section, index, Layout.layout()));
}

// The file marks a missing group or point with PTWV_NONE. The game has an empty
// one of each to use instead.
PtwvBlock *water_block(ModelFile *file, unsigned index, PtwvGroup *no_group,
                       PtwvPoint *no_point);
Mesh *model_mesh(ModelFile *file, int index);
ClothMesh *model_cloth(ModelFile *file, void *entry);
ModelXprHeader *model_header(XPR_HEADER *xpr);
MeshRuns *model_runs(XPR_HEADER *xpr, unsigned int *block);
void *resource_data(D3DResource *resource);
const unsigned short *resource_indices(D3DResource *resource, unsigned offset,
                                       unsigned bytes);
void model_buffer_access(XPR_HEADER *xpr, void *data, unsigned long bytes,
                         unsigned long mode);
} // namespace ngb
