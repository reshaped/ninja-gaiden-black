#pragma once

struct Pack;
struct TextEntry;

namespace ngb
{
// Both packs are globals, loaded once during screens_start. Their strings
// stay in the original buffers. Only pointer directories need native storage.
void check_text_capacity(unsigned short file, unsigned capacity);
void bind_texts(Pack *pack, unsigned short file);
TextEntry *text_group(Pack *pack, unsigned group);
void bind_font_lists(Pack *pack, unsigned short file);
char **font_lists(Pack *pack, unsigned group);
} // namespace ngb
