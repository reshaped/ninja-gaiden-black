#include "map/file.h"
#include "map/load_list.h"

int stage_row_trail(unsigned short stage)
{
    int size = 0;
    const unsigned int *space = map_sections[MAP_SECTION_SPACE];
    if (space) {
        size = stage_row_size_in_space(space, stage);
    }
    return size;
}
