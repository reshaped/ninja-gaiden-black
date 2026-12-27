#include "content/xpr.h"

#include <algorithm>
#include <vector>
#include <string>

namespace ngb::content
{

XprView::XprView(std::span<const std::byte> bytes, XprLayout layout)
{
    Record file(bytes, "XPR");
    if (layout == XprLayout::registered_bank) {
        if (file.u32(0) != 0x30474552) {
            file.fail(0, "expected a registered image bank");
        }
    } else if (file.u32(0) != 0x30525058) {
        file.fail(0, "expected an unregistered XPR0");
    }
    auto total = file.u32(4);
    auto base = file.u32(8);
    if (base < 16 || base > total) {
        file.fail(8, "invalid XPR header size");
    }
    auto head = file.slice(0, base);
    auto data = file.slice(base, total - base);

    size_t at = 12;
    while (head.u32(at) == 0x80000000) {
        auto size = head.u32(at + 4);
        blocks.push_back(head.slice(at + 8, size));
        at += 8 + size_t(size);
    }

    // render/xpr.cpp walks the headers by type, with a final sentinel
    constexpr size_t sizes[] = {12, 12, 24, 12, 20};
    std::vector<size_t> ends{data.size()};
    for (;;) {
        uint32_t common = head.u32(at);
        size_t type = (common >> 16) & 7;
        // ui/image_bank.cpp reads a palette directly after its texture.
        // Bits 30-31 then select the palette size. The generic XPR reader
        // still treats those bits as a terminator.
        bool paired = layout != XprLayout::generic &&
                      type == size_t(ResourceKind::palette) &&
                      !resources.empty() &&
                      resources.back().kind == ResourceKind::texture;
        if (common & (paired ? 0x3e000000 : 0xfe000000)) {
            break;
        }
        if (type >= std::size(sizes)) {
            head.fail(at, "unknown resource type");
        }
        auto header = head.slice(at, sizes[type]);
        size_t offset = header.u32(4);
        resources.push_back({ResourceKind(type), header, data.tail(offset)});
        ends.push_back(offset);
        at += sizes[type];
    }

    // distinct offsets partition the data. headers may share a resource
    std::sort(ends.begin(), ends.end());
    for (auto &resource : resources) {
        size_t start = resource.header.u32(4);
        auto end = std::upper_bound(ends.begin(), ends.end(), start);
        if (end == ends.end()) {
            resource.header.fail(4, "resource starts past the last data byte");
        }
        resource.data = data.slice(start, *end - start);
        if (resource.kind == ResourceKind::push) {
            resource.data = resource.data.slice(0, resource.header.u32(12));
        } else if (resource.kind == ResourceKind::palette) {
            size_t entries = 256 >> (resource.header.u32(0) >> 30);
            resource.data = resource.data.slice(0, entries * 4);
        }
    }
}

// sdk/d3d8/push/run.cpp reserves the last word for a return. never follow it
RecordedStrips recorded_strips(Record push, size_t vertices, size_t &budget)
{
    RecordedStrips strips;
    auto add = [&](auto &strip, uint32_t index, size_t at) {
        if (index >= vertices || index > UINT16_MAX) {
            push.fail(at, "vertex index outside run");
        }
        if (!budget) {
            push.fail(at, "too many model indices");
        }
        --budget;
        strip.push_back(uint16_t(index));
    };
    if (push.size() < 4 || push.size() % 4) {
        push.fail(0, "invalid recorded command size");
    }
    auto stream = push.slice(0, push.size() - 4);
    bool drawing = false;
    size_t at = 0;
    while (at < stream.size()) {
        uint32_t header = stream.u32(at);
        uint32_t count = (header >> 18) & 0x7ff;
        uint32_t method = header & 0x1ffc;
        if (!count || (header & 0xa003e003)) {
            stream.fail(at, "unsupported push header or subchannel");
        }
        at += 4;
        if (count > (stream.size() - at) / 4) {
            stream.fail(at, "truncated packet");
        }
        for (uint32_t i = 0; i < count; i++, at += 4) {
            auto word = stream.u32(at);
            if (method == 0x17fc) {
                if (word == 6 && !drawing) {
                    strips.emplace_back();
                    drawing = true;
                } else if (!word && drawing) {
                    if (strips.back().size() < 3) {
                        stream.fail(at, "recorded strip lacks a triangle");
                    }
                    drawing = false;
                } else {
                    stream.fail(at, "expected strip begin/end");
                }
            } else if (method != 0x100) {
                if (!drawing) {
                    stream.fail(at, "payload outside strip");
                }
                auto &strip = strips.back();
                switch (method) {
                case 0x1800:
                    add(strip, word & 0xffff, at);
                    add(strip, word >> 16, at);
                    break;
                case 0x1808:
                    add(strip, word, at);
                    break;
                case 0x1810:
                    for (uint32_t j = 0; j <= (word >> 24); j++) {
                        add(strip, (word & 0xffffff) + j, at);
                    }
                    break;
                default:
                    stream.fail(at,
                                "unsupported method " + std::to_string(method));
                }
            }
            if (!(header & 0x40000000)) {
                method += 4;
            }
        }
    }
    if (drawing || strips.empty()) {
        stream.fail(at, "missing complete strip");
    }
    return strips;
}

} // namespace ngb::content
