#include "disc_files.h"
#include "content/disc.h"
#include "content/pack.h"
#include <d3d8.h>
#include "render/point_sprite.h"
#include "render/shader.h"
#include "screen/buffer.h"
#include "screen/overlay.h"
#include "screen/shade.h"
#include "text/texts.h"
#include "ui/image_bank.h"
#include "ui/bank_slots.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>

extern char **font_map_lists;
extern unsigned short *font_map_images;
extern int font_read_wide(int *, const char *);
extern D3DSurface *screen_render_target, *screen_depth_buffer;
extern PixelShader *screen_filter_taps_shader, *screen_filter_glow_shader,
    *screen_filter_texture_shader, *screen_filter_shade_shader;

void check_screen_files(const ngb::content::Disc &disc)
{
    auto strings = disc_file(disc, 0x7b4);
    ngb::content::PackView groups(strings);
    unsigned lookups = 0, padding = 0;
    for (unsigned i = 0; i < groups.count(); ++i) {
        auto group = groups.bounded_entry(i).value();
        for (unsigned j = 0; j < group.u32(4) / 12; ++j) {
            auto at = j * 12;
            auto id = group.u32(at);
            if (!id) {
                assert(!group.u32(at + 4) && !group.u32(at + 8));
                ++padding;
                continue;
            }
            assert((id >> TEXT_GROUP_SHIFT) == i + TEXT_PROGRAM_GROUPS);
            for (unsigned lang = 0; lang < TEXT_LANGUAGES; ++lang) {
                auto raw = group.tail(group.u32(at + 4 + 4 * lang)).bytes();
                auto end = std::memchr(raw.data(), 0, raw.size());
                assert(end);
                const char *value = text_for(id, lang);
                auto bytes = static_cast<const std::byte *>(end) - raw.data();
                assert(value && !std::memcmp(value, raw.data(), bytes + 1));
                ++lookups;
            }
        }
    }
    assert(!text_for(TEXT_ID(TEXT_PROGRAM_GROUPS, TEXT_NUMBER_MASK), 0));
    auto glyphs = disc_file(disc, 0x7b5);
    auto font = ngb::content::PackView(glyphs).bounded_entry(0).value();
    unsigned lists = 0, found = 0;
    // Characters can occur in many banks. The first mounted image in
    // list order owns the glyph; a missing bank does not stop the search.
    std::map<uint16_t, const char *> codes;
    std::map<uint16_t, unsigned short> resident;
    for (size_t at = font.u32(0); auto offset = font.u32(at); at += 4) {
        auto *list = font_map_lists[lists];
        assert(list);
        auto image = font.u16(font.u32(4) + lists * 2);
        assert(font_map_images[lists] == image);
        unsigned cell = 0;
        while (font.u8(offset + cell)) {
            assert(!std::memcmp(list + cell,
                                font.bytes().data() + offset + cell, 2));
            auto code = font.u16(offset + cell);
            codes.emplace(code, list + cell);
            if (image_find(image)) {
                resident.emplace(code, image);
            }
            cell += 2;
        }
        assert(!list[cell]);
        ++lists;
    }
    assert(!font_map_lists[lists]);
    for (auto [code, pair] : codes) {
        int actual = -1;
        bool resolved = font_read_wide(&actual, pair);
        assert(resolved == resident.contains(code));
        if (resolved) {
            assert(actual == resident.at(code));
            ++found;
        }
    }
    // saves_screen_reset also asks for the Japanese chapter bank.
    // It can finish before or after the two startup image banks.
    assert(codes.size() == 1487);
    assert(found == (key_slot_is_loaded(CHAPTER_SCREEN_KEY) ? 685U : 505U));
    std::printf("%u text lookups, %u padding records, %u font lists, %u/%zu "
                "glyphs resident\n",
                lookups, padding, lists, found, codes.size());
    assert(lookups == 1226 && padding == 2 && lists == 29);
    const auto index = point_buffer_index;
    for (unsigned i = 0; i < POINT_BUFFERS; ++i) {
        auto *data = reinterpret_cast<unsigned char *>(point_buffer_next());
        assert(data == vertex_buffer_data(
                           point_buffers[(index + i + 1) % POINT_BUFFERS]));
        data[POINT_BUFFER_SIZE - 1] = static_cast<unsigned char>(i + 1);
    }
    for (unsigned i = 0; i < POINT_BUFFERS; ++i) {
        auto *data = reinterpret_cast<unsigned char *>(point_buffer_next());
        assert(data[POINT_BUFFER_SIZE - 1] == i + 1);
    }
    assert(point_buffer_index == index);
}
