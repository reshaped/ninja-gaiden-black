#pragma once

struct Pack;
struct UnitFile;

namespace ngb
{
namespace content
{
class PackView;
}

void bind_character(Pack *pack, const content::PackView &view);
void release_character(Pack *pack);
UnitFile *unit_data_file(Pack *pack, bool *first);
void *packed_directory(void *native);
} // namespace ngb
