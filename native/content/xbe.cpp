#include "content/xbe_view.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

namespace ngb::content
{

namespace
{

constexpr size_t maximum_xbe = 64 * 1024 * 1024;

void verify(std::span<const std::byte> bytes)
{
    if (bytes.empty() || bytes.size() > maximum_xbe) {
        throw WrongExecutable("default.xbe has an invalid length");
    }
    std::array<unsigned char, 32> hash;
#ifdef __APPLE__
    CC_SHA256(bytes.data(), CC_LONG(bytes.size()), hash.data());
#else
    if (!SHA256(reinterpret_cast<const unsigned char *>(bytes.data()),
                bytes.size(), hash.data())) {
        throw std::runtime_error("SHA-256 unavailable");
    }
#endif
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < hash.size(); i++) {
        if (layout::sha256[i * 2] != hex[hash[i] >> 4] ||
            layout::sha256[i * 2 + 1] != hex[hash[i] & 15]) {
            throw WrongExecutable(
                "default.xbe SHA-256 mismatch. Select the original North "
                "American disc.");
        }
    }
}

std::string text(Record data)
{
    auto start = reinterpret_cast<const char *>(data.bytes().data());
    auto end = std::find(start, start + data.size(), '\0');
    if (end != start + data.size() - 1) {
        data.fail(0, "wrong string length");
    }
    return {start, end};
}

} // namespace

// mirror tools/xbe.py. addresses and raw offsets occupy different domains
XbeView::XbeView(std::span<const std::byte> bytes) : file_(bytes, "default.xbe")
{
    constexpr uint32_t minimum = 0x124;
    constexpr uint32_t stride = 0x38;
    if (file_.u32(0) != 0x48454258) {
        file_.fail(0, "bad Xbox signature");
    }
    uint64_t base = file_.u32(0x104);
    uint64_t headers = file_.u32(0x108);
    uint64_t size = file_.u32(0x10c);
    uint64_t header = file_.u32(0x110);
    uint64_t count = file_.u32(0x11c);
    uint64_t start = file_.u32(0x120);
    if (header < minimum || header > headers || headers > size ||
        headers > bytes.size() || base + size > (1ULL << 32) || count == 0 ||
        count > 256 || start < base + header ||
        start + count * stride > base + headers) {
        file_.fail(0x104, "invalid image or section table");
    }
    for (size_t i = 0; i < count; i++) {
        size_t at = start - base + i * stride;
        uint64_t named = file_.u32(at + 20);
        if (named < start + count * stride || named >= base + headers) {
            file_.fail(at, "section name outside headers");
        }
        std::string name;
        for (size_t pos = named - base; pos < headers && file_.u8(pos); pos++) {
            name += char(file_.u8(pos));
        }
        if (named + name.size() >= base + headers) {
            file_.fail(at, "unterminated section name");
        }
        Section s{name,
                  file_.u32(at),
                  file_.u32(at + 4),
                  file_.u32(at + 8),
                  file_.u32(at + 12),
                  file_.u32(at + 16)};
        if (!s.size || s.address < base + headers ||
            uint64_t(s.address) + s.size > base + size || s.stored > s.size ||
            (s.stored && s.offset < headers) ||
            uint64_t(s.offset) + s.stored > bytes.size()) {
            file_.fail(at, "invalid section extent");
        }
        for (const auto &other : sections_) {
            bool virtual_overlap =
                s.address < uint64_t(other.address) + other.size &&
                other.address < uint64_t(s.address) + s.size;
            bool raw_overlap =
                s.stored && other.stored &&
                s.offset < uint64_t(other.offset) + other.stored &&
                other.offset < uint64_t(s.offset) + s.stored;
            if (virtual_overlap || raw_overlap) {
                file_.fail(at, "overlapping sections");
            }
        }
        sections_.push_back(std::move(s));
    }
}

Record XbeView::field(const layout::Field &field) const
{
    uint64_t length = uint64_t(field.count) * field.stride;
    for (const auto &section : sections_) {
        if (section.name != field.section || (section.flags & 8) ||
            field.address < section.address || field.address >= field.limit ||
            !length || length > field.limit - field.address) {
            continue;
        }
        auto relative = field.address - section.address;
        if (relative <= section.stored && length <= section.stored - relative) {
            size_t at = section.offset + relative;
            return Record(file_.slice(at, length).bytes(), field.name, at);
        }
    }
    throw std::runtime_error(std::string(field.name) +
                             " is outside the permitted XBE data");
}

Bindings decode_xbe(std::span<const std::byte> bytes)
{
    using namespace layout;
    verify(bytes);
    XbeView image(bytes);
    Bindings result;
    for (size_t i = 0; i < result.movies.size(); i++) {
        result.movies[i] = text(image.field(movie_names[i]));
    }
    result.directory_name = text(image.field(directory_name_text));
    result.archive_format = text(image.field(archive_file_format_text));
    return result;
}

} // namespace ngb::content
