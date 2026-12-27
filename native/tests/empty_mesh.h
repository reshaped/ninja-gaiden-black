#pragma once
#include "file/pack.h"
#include "model/file.h"
#include "model_bindings.h"
#include <cstddef>
#include <d3dx8math.h>

// A model whose one mesh has no geometry.
struct EmptyMesh {
    Pack pack{};
    unsigned sections[2]{offsetof(EmptyMesh, directory),
                         offsetof(EmptyMesh, xpr)};
    unsigned info = 1 << 16;
    Pack directory{};
    unsigned offset = sizeof(directory) + sizeof(offset);
    unsigned mesh[36]{};
    unsigned xpr[17]{0x30525058, sizeof(xpr), sizeof(xpr), 0x80000000, 28};

    EmptyMesh()
    {
        pack.count = 2;
        pack.offsets = offsetof(EmptyMesh, sections);
        pack.second_table = offsetof(EmptyMesh, info);
        directory.count = 1;
        directory.offsets = directory.second_table = sizeof(directory);
        xpr[12] = 0x80000000;
        xpr[13] = 8;
        xpr[16] = ~0U;
        ngb::bind_model(file(), sizeof(*this));
    }
    ~EmptyMesh()
    {
        ngb::release_model(file());
        ngb::model_bytes_replaced(this, sizeof(*this));
    }
    ModelFile *file()
    {
        return reinterpret_cast<ModelFile *>(this);
    }
};
