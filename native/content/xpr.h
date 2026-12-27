#pragma once

#include "content/pack.h"

#include <vector>

namespace ngb::content
{

// Recorded NV2A strip packets in a model's XPR. The last word belongs
// to the SDK and the expansion budget is shared by the whole model.
using RecordedStrips = std::vector<std::vector<uint16_t>>;
RecordedStrips recorded_strips(Record push, size_t vertices, size_t &budget);

enum class ResourceKind { vertex, index, push, palette, texture };

// ARM registration leaves data offsets intact and changes XPR0 to REG0.
enum class XprLayout { generic, image_bank, registered_bank };

struct XprResource {
    ResourceKind kind;
    Record header;
    Record data;
};

// both lists borrow the XPR bytes for the duration of import
struct XprView {
    explicit XprView(std::span<const std::byte> bytes,
                     XprLayout layout = XprLayout::generic);

    std::vector<Record> blocks;
    std::vector<XprResource> resources;
};

} // namespace ngb::content
