#include "content/unit.h"

#include <algorithm>

namespace ngb::content
{

UnitView::UnitView(std::span<const std::byte> file) : file_(file, "unit")
{
    constexpr size_t header = 17 * 4;
    auto offset = [&](size_t word) {
        auto target = file_.u32(word);
        if (target) {
            if (target < header || target >= file_.size()) {
                file_.fail(word, "invalid unit offset");
            }
            boundaries_.push_back(target);
        }
        return target;
    };
    for (size_t i = 0; i < sections.size(); i++) {
        sections[i] = offset(i * 4);
    }
    // Resolve offsets before checking lengths. A later table can supply
    // the first boundary after a list, even if the targets are shared.
    struct Table {
        uint32_t start;
        size_t bytes;
    };
    std::vector<Table> tables_read;
    auto list = [&](uint32_t start, auto &out) {
        size_t at = start;
        if (!at) {
            return;
        }
        while (auto target = offset(at)) {
            out.push_back(target);
            at += 4;
        }
        tables_read.push_back({start, at + 4 - start});
    };
    if (size_t at = sections[6]) {
        tables_read.push_back({sections[6], transitions.size() * 4});
        for (size_t i = 0; i < transitions.size(); ++i) {
            transition_tables[i] = offset(at);
            list(transition_tables[i], transitions[i]);
            at += 4;
        }
    }
    list(sections[7], moves);
    list(sections[8], actions);
    if (size_t at = sections[10]) {
        // character/file.h's overlapping views start eight bytes apart
        while (auto rows = offset(at + 8)) {
            if (rows >= sections[10]) {
                file_.fail(at + 8, "reaction list past group table");
            }
            groups.push_back({file_.u8(at), file_.u8(at + 1), file_.u8(at + 2),
                              file_.u8(at + 3), file_.u16(at + 4),
                              file_.u16(at + 6), rows});
            at += 12;
        }
        tables_read.push_back({sections[10], at + 12 - sections[10]});
    }
    if (size_t at = sections[15]) {
        tables_read.push_back({sections[15], tables.size() * 4});
        for (auto &table : tables) {
            table = offset(at);
            at += 4;
        }
    }
    list(sections[16], decisions);
    std::sort(boundaries_.begin(), boundaries_.end());
    for (auto [start, bytes] : tables_read) {
        program(start).slice(0, bytes);
    }
    // Each pointer directory follows its records. Check the original
    // address order before building any native pointer arrays.
    auto before = [&](uint32_t start, uint32_t table) {
        if (start >= table) {
            file_.fail(start, "entry beyond its trailing directory");
        }
        program(start);
    };
    for (const auto &list : transitions) {
        for (auto target : list) {
            before(target, sections[6]);
        }
    }
    for (auto target : moves) {
        before(target, sections[7]);
    }
    for (auto target : actions) {
        before(target, sections[8]);
    }
    for (const auto &group : groups) {
        auto rows = program(group.offset);
        if (rows.size() < 16 || rows.size() % 16) {
            rows.fail(0, "partial reaction record");
        }
    }
}

Record UnitView::program(uint32_t offset) const
{
    auto at = std::lower_bound(boundaries_.begin(), boundaries_.end(), offset);
    if (at == boundaries_.end() || *at != offset) {
        file_.fail(offset, "unknown unit program");
    }
    auto next = std::upper_bound(at, boundaries_.end(), offset);
    size_t end = next == boundaries_.end() ? file_.size() : *next;
    return file_.slice(offset, end - offset);
}

} // namespace ngb::content
