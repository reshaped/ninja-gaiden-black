#include "save/saved_game.h"
#include "scene/scene.h"
#include "unit/lookup.h"
#include "unit/unit.h"

struct KindRemap {
    unsigned short family; // UnitFamily or UNIT_NO_FAMILY at the end
    unsigned short kind;
    unsigned short player_set;
    unsigned short stand_in;
};
KindRemap kind_remaps[4] = {
#include "system/kind_remap/kind_remaps.inc"
};

unsigned short unit_kind_remap(unsigned char family, unsigned short kind)
{
    // @hack type: read the table as 16-bit words instead of KindRemap entries
    const unsigned short *word = &kind_remaps[0].family;
    unsigned short result = kind;
    if (scene_current == PLAYER_SET_0_SCENE) {
        return result;
    }
    while (*word != UNIT_NO_FAMILY) {
        unsigned char row_family = *word++;
        unsigned short row_kind = *word++;
        unsigned char player_set = *word++;
        unsigned short stand_in = *word++;
        if (row_family == family && row_kind == kind) {
            if (player_set == saved_game.player_set) {
                result = stand_in;
            }
            break;
        }
    }
    return result;
}
