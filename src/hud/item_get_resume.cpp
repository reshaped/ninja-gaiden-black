#include "game/chapter.h"
#include "hud/item_get.h"
#include "unit/kinds.h"

// only this chapter resumes play after ITEM_TL_MAP
#define TL_MAP_SHOWS_PLAY_CHAPTER 2

#define HIDING_ITEMS 25 // number of items that hide play in every chapter

int item_get_shows_play(unsigned short id)
{
    unsigned short hiding[HIDING_ITEMS] = {
        ITEM_NI_MP,    ITEM_YA_MP,    ITEM_ZP_MP,   ITEM_CH_MP_TM,
        ITEM_CH_MP_UG, ITEM_RA_MP,    ITEM_SU_MP,   ITEM_HR_MP,
        ITEM_CV_MP,    ITEM_PY_MP,    ITEM_KA_MP,   ITEM_VGL_MP_LO,
        ITEM_CH_DIC1,  ITEM_CH_DIC2,  ITEM_CH_DIC3, ITEM_CH_DIC4,
        ITEM_CH_DIC5,  ITEM_TW_K_PLC, ITEM_ARC_JP1, ITEM_ARC_JP2,
        ITEM_ARC_JP3,  ITEM_ARC_JP4,  ITEM_ARC_JP5, ITEM_ARC_JP6,
        ITEM_ARC_JP7};
    unsigned short *item = hiding;
    for (unsigned int i = 0; i < HIDING_ITEMS; i++, item++) {
        if (id == *item) {
            return 0;
        }
    }
    if (id == ITEM_TL_MAP && chapter_current != TL_MAP_SHOWS_PLAY_CHAPTER) {
        return 0;
    }
    return 1;
}
