#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace ngb::content
{

// Both the bytes and the diagnostic label are borrowed. They must outlive
// all records sliced from this one.
class Record
{
  public:
    Record(std::span<const std::byte> bytes, std::string_view name,
           size_t origin = 0);

    size_t size() const
    {
        return bytes_.size();
    }
    std::span<const std::byte> bytes() const
    {
        return bytes_;
    }
    Record slice(size_t at, size_t size) const;
    Record tail(size_t at) const;
    uint8_t u8(size_t at) const;
    uint16_t u16(size_t at) const;
    uint32_t u32(size_t at) const;
    int32_t i32(size_t at) const;
    float f32(size_t at) const;
    [[noreturn]] void fail(size_t at, std::string_view reason) const;

  private:
    std::span<const std::byte> bytes_;
    std::string_view name_;
    size_t origin_;
};

// offsets in file/pack.h refer to the pack itself. a zero offset is absent
class PackView
{
  public:
    explicit PackView(std::span<const std::byte> bytes);

    size_t count() const
    {
        return count_;
    }
    uint32_t offset(size_t index) const;
    std::optional<Record> second_table() const;
    // Ordinary entries extend to the end of the pack. Offsets in those
    // records can refer to shared data past another entry.
    std::optional<Record> entry(size_t index) const;
    // For self-contained tables only. Ends at the next distinct address,
    // irrespective of duplicates, omitted entries or directory order.
    std::optional<Record> bounded_entry(size_t index) const;
    std::optional<Record> find(uint16_t id) const;

  private:
    Record file_;
    uint32_t table_;
    uint32_t second_;
    uint32_t count_;
};

} // namespace ngb::content
