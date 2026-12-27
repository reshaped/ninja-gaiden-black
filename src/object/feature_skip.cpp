// the feature handlers that do nothing

#include "model/file.h"
#include "object/feature.h"
#include "system/compiler.h"
#include "unit/unit.h"

int *feature_33_take(int index, int *feature)
{
    // @hack redundant: references and barriers keep a read of the file's
    // section count into index. the function could return at once
    int *const &index_at = &index;
    Unit *const &unit = &units[index];
    ModelFile *file = unit->file;
    _ReadWriteBarrier();
    *index_at = file->pack.count;
    _ReadWriteBarrier();
    return feature + FEATURE_WORDS;
}

int *feature_skip(int index, int *feature)
{
    return feature + FEATURE_WORDS;
}
