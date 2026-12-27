#include "content/pack.h"

#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

namespace ngb::content
{

Record::Record(std::span<const std::byte> bytes, std::string_view name,
               size_t origin)
    : bytes_(bytes), name_(name), origin_(origin)
{
    if (bytes.size() > UINT32_MAX || origin > UINT32_MAX - bytes.size()) {
        throw std::runtime_error("asset exceeds the Xbox offset range");
    }
}

void Record::fail(size_t at, std::string_view reason) const
{
    throw std::runtime_error(std::string(name_) + " at " +
                             std::to_string(origin_) + " + " +
                             std::to_string(at) + ": " + std::string(reason));
}

Record Record::slice(size_t at, size_t length) const
{
    if (at > size() || length > size() - at) {
        fail(at, "need " + std::to_string(length) + " bytes in " +
                     std::to_string(size()));
    }
    return {bytes_.subspan(at, length), name_, origin_ + at};
}

Record Record::tail(size_t at) const
{
    if (at >= size()) {
        fail(at, "missing record");
    }
    return slice(at, size() - at);
}

uint8_t Record::u8(size_t at) const
{
    if (at >= size()) {
        fail(at, "missing byte");
    }
    return std::to_integer<uint8_t>(bytes_[at]);
}

uint16_t Record::u16(size_t at) const
{
    return u8(at) | (u8(at + 1) << 8);
}

uint32_t Record::u32(size_t at) const
{
    return u16(at) | (uint32_t(u16(at + 2)) << 16);
}

int32_t Record::i32(size_t at) const
{
    return std::bit_cast<int32_t>(u32(at));
}

float Record::f32(size_t at) const
{
    float value = std::bit_cast<float>(u32(at));
    if (!std::isfinite(value)) {
        fail(at, "nonfinite float");
    }
    return value;
}

PackView::PackView(std::span<const std::byte> bytes)
    : file_(bytes, "pack"), table_(file_.u32(24)), second_(file_.u32(28)),
      count_(file_.u32(16))
{
    if (file_.u32(8)) {
        file_.fail(8, "relocated pack");
    }
    if (table_ < 32 || count_ > file_.size() / 4) {
        file_.fail(24, "invalid offset table");
    }
    file_.slice(table_, size_t(count_) * 4);
    if (second_ != table_) {
        if (second_ < 32) {
            file_.fail(28, "invalid second table");
        }
        file_.tail(second_);
    }
    for (size_t i = 0; i < count_; i++) {
        if (size_t at = offset(i)) {
            if (at < 32 || at >= file_.size()) {
                file_.fail(table_ + i * 4, "invalid pack entry");
            }
        }
    }
}

uint32_t PackView::offset(size_t index) const
{
    if (index >= count_) {
        file_.fail(table_, "pack index out of range");
    }
    return file_.u32(table_ + index * 4);
}

std::optional<Record> PackView::second_table() const
{
    if (second_ == table_) {
        return {};
    }
    return file_.tail(second_);
}

std::optional<Record> PackView::entry(size_t index) const
{
    if (uint32_t at = offset(index)) {
        return file_.tail(at);
    }
    return {};
}

std::optional<Record> PackView::bounded_entry(size_t index) const
{
    auto start = offset(index);
    if (!start) {
        return {};
    }
    size_t end = file_.size();
    for (auto directory : {table_, second_}) {
        if (directory > start && directory < end) {
            end = directory;
        }
    }
    for (size_t i = 0; i < count_; ++i) {
        auto at = offset(i);
        if (at > start && at < end) {
            end = at;
        }
    }
    return file_.slice(start, end - start);
}

std::optional<Record> PackView::find(uint16_t id) const
{
    auto ids = bounded_entry(0);
    if (!ids) {
        file_.fail(table_, "missing ID list");
    }
    // Some scene files retain the final camera or morph ID after its
    // optional payload was omitted. The ID list ends at its own sentinel,
    // bounded by the next payload. Never index a nonexistent offset.
    const auto &list = *ids;
    std::optional<size_t> match;
    for (size_t i = 0; i < list.size() / 2; i++) {
        auto candidate = list.u16(i * 2);
        if (candidate == 0xffff) {
            return match ? entry(*match) : std::nullopt;
        }
        if (candidate == id && !match && i < count_) {
            match = i;
        }
    }
    ids->fail(list.size(), "unterminated ID list");
}

} // namespace ngb::content
