#include <stdio.h>
#include <string.h>
#include <xbox.h>
#include "file/directory.h"
#include "file/install.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/partition.h"
#include "game/chapter.h"
#include "game/difficulty.h"
#include "game/mode_files.h"
#include "game/world.h"
#include "map/ids.h"
#include "save/saved_game.h"
#include "system/disc_error.h"
#include "file/install/text.inc"
#include "file/install/values.inc"

// stop at the first index >= INSTALL_ORDER_END. later chapter lists repeat the
// one just before that index
#define INSTALL_ORDER_END 14
#define INSTALL_EXTRA_LISTS 51

// the file that can replace the game's lists
struct InstallListFile {
    InstallRange **chapter_lists; // a null after the last list
    short **chapter_orders; // by chapter, a null after the last order
    InstallRange **extra_lists;
};

// the loaded file of lists, or null for none
static inline InstallListFile *install_list_file(void)
{
    return (InstallListFile *)loaded_files[LOADED_INSTALL_LISTS].data;
}

// whether range keeps its archive for chapter
static inline bool install_range_holds(const InstallRange *range, short chapter)
{
    return range->chapter_low < 0 ||
           (chapter >= range->chapter_low && chapter <= range->chapter_high);
}

void install_list_prune(InstallRange *list);
int install_list_early_step(InstallRange *list);
int install_list_step(InstallRange *list);

int install_version = INSTALL_VERSION_INITIAL;

short archives_kept_on_disc[4] = {
#include "file/install/archives_kept_on_disc.inc"
};

// another list like archives_kept_on_disc. nothing reads it
short unread_archives_on_disc[6] = {
#include "file/install/unread_archives_on_disc.inc"
};

InstallRange install_chapter_list_0_00[17] = {
#include "file/install/install_chapter_list_0_00.inc"
};

InstallRange install_chapter_list_2_00[17] = {
#include "file/install/install_chapter_list_2_00.inc"
};

InstallRange install_chapter_list_3_00[18] = {
#include "file/install/install_chapter_list_3_00.inc"
};

InstallRange install_chapter_list_4_00[17] = {
#include "file/install/install_chapter_list_4_00.inc"
};

InstallRange install_chapter_list_0_01[14] = {
#include "file/install/install_chapter_list_0_01.inc"
};

InstallRange install_chapter_list_0_02[14] = {
#include "file/install/install_chapter_list_0_02.inc"
};

InstallRange install_chapter_list_0_03[19] = {
#include "file/install/install_chapter_list_0_03.inc"
};

InstallRange install_chapter_list_2_03[19] = {
#include "file/install/install_chapter_list_2_03.inc"
};

InstallRange install_chapter_list_3_03[20] = {
#include "file/install/install_chapter_list_3_03.inc"
};

InstallRange install_chapter_list_0_04[20] = {
#include "file/install/install_chapter_list_0_04.inc"
};

InstallRange install_chapter_list_2_04[22] = {
#include "file/install/install_chapter_list_2_04.inc"
};

InstallRange install_chapter_list_0_05[21] = {
#include "file/install/install_chapter_list_0_05.inc"
};

InstallRange install_chapter_list_2_05[22] = {
#include "file/install/install_chapter_list_2_05.inc"
};

InstallRange install_chapter_list_3_05[24] = {
#include "file/install/install_chapter_list_3_05.inc"
};

InstallRange install_chapter_list_0_06[31] = {
#include "file/install/install_chapter_list_0_06.inc"
};

InstallRange install_chapter_list_2_06[32] = {
#include "file/install/install_chapter_list_2_06.inc"
};

InstallRange install_chapter_list_3_06[34] = {
#include "file/install/install_chapter_list_3_06.inc"
};

InstallRange install_chapter_list_4_06[35] = {
#include "file/install/install_chapter_list_4_06.inc"
};

InstallRange install_chapter_list_0_07[24] = {
#include "file/install/install_chapter_list_0_07.inc"
};

InstallRange install_chapter_list_3_07[26] = {
#include "file/install/install_chapter_list_3_07.inc"
};

InstallRange install_chapter_list_4_07[26] = {
#include "file/install/install_chapter_list_4_07.inc"
};

InstallRange install_chapter_list_0_08[13] = {
#include "file/install/install_chapter_list_0_08.inc"
};

InstallRange install_chapter_list_3_08[13] = {
#include "file/install/install_chapter_list_3_08.inc"
};

InstallRange install_chapter_list_0_09[19] = {
#include "file/install/install_chapter_list_0_09.inc"
};

InstallRange install_chapter_list_2_09[21] = {
#include "file/install/install_chapter_list_2_09.inc"
};

InstallRange install_chapter_list_3_09[23] = {
#include "file/install/install_chapter_list_3_09.inc"
};

InstallRange install_chapter_list_0_10[15] = {
#include "file/install/install_chapter_list_0_10.inc"
};

InstallRange install_chapter_list_2_10[19] = {
#include "file/install/install_chapter_list_2_10.inc"
};

InstallRange install_chapter_list_0_11[19] = {
#include "file/install/install_chapter_list_0_11.inc"
};

InstallRange install_chapter_list_2_11[20] = {
#include "file/install/install_chapter_list_2_11.inc"
};

InstallRange install_chapter_list_3_11[23] = {
#include "file/install/install_chapter_list_3_11.inc"
};

InstallRange install_chapter_list_0_12[14] = {
#include "file/install/install_chapter_list_0_12.inc"
};

InstallRange install_chapter_list_2_12[16] = {
#include "file/install/install_chapter_list_2_12.inc"
};

InstallRange install_chapter_list_3_12[17] = {
#include "file/install/install_chapter_list_3_12.inc"
};

InstallRange install_chapter_list_0_13[28] = {
#include "file/install/install_chapter_list_0_13.inc"
};

InstallRange install_chapter_list_2_13[32] = {
#include "file/install/install_chapter_list_2_13.inc"
};

InstallRange install_chapter_list_3_13[35] = {
#include "file/install/install_chapter_list_3_13.inc"
};

InstallRange *install_chapter_lists_00[INSTALL_CHAPTERS] = {
    install_chapter_list_0_00, install_chapter_list_0_01,
    install_chapter_list_0_02, install_chapter_list_0_03,
    install_chapter_list_0_04, install_chapter_list_0_05,
    install_chapter_list_0_06, install_chapter_list_0_07,
    install_chapter_list_0_08, install_chapter_list_0_09,
    install_chapter_list_0_10, install_chapter_list_0_11,
    install_chapter_list_0_12, install_chapter_list_0_13,
    install_chapter_list_0_13, install_chapter_list_0_13,
};

InstallRange *install_chapter_lists_02[INSTALL_CHAPTERS] = {
    install_chapter_list_2_00, install_chapter_list_0_01,
    install_chapter_list_0_02, install_chapter_list_2_03,
    install_chapter_list_2_04, install_chapter_list_2_05,
    install_chapter_list_2_06, install_chapter_list_0_07,
    install_chapter_list_0_08, install_chapter_list_2_09,
    install_chapter_list_2_10, install_chapter_list_2_11,
    install_chapter_list_2_12, install_chapter_list_2_13,
    install_chapter_list_2_13, install_chapter_list_2_13,
};

InstallRange *install_chapter_lists_03[INSTALL_CHAPTERS] = {
    install_chapter_list_3_00, install_chapter_list_0_01,
    install_chapter_list_0_02, install_chapter_list_3_03,
    install_chapter_list_2_04, install_chapter_list_3_05,
    install_chapter_list_3_06, install_chapter_list_3_07,
    install_chapter_list_3_08, install_chapter_list_3_09,
    install_chapter_list_2_10, install_chapter_list_3_11,
    install_chapter_list_3_12, install_chapter_list_3_13,
    install_chapter_list_3_13, install_chapter_list_3_13,
};

InstallRange *install_chapter_lists_04[INSTALL_CHAPTERS] = {
    install_chapter_list_4_00, install_chapter_list_0_01,
    install_chapter_list_0_02, install_chapter_list_3_03,
    install_chapter_list_2_04, install_chapter_list_3_05,
    install_chapter_list_4_06, install_chapter_list_4_07,
    install_chapter_list_3_08, install_chapter_list_3_09,
    install_chapter_list_2_10, install_chapter_list_3_11,
    install_chapter_list_3_12, install_chapter_list_3_13,
    install_chapter_list_3_13, install_chapter_list_3_13,
};

// each difficulty's set of chapter lists, by chapter
InstallRange **install_chapter_list_sets[DIFFICULTIES] = {
    install_chapter_lists_00, install_chapter_lists_00,
    install_chapter_lists_02, install_chapter_lists_03,
    install_chapter_lists_04,
};

short install_chapter_order_00[3] = {
#include "file/install/install_chapter_order_00.inc"
};

short install_chapter_order_01[9] = {
#include "file/install/install_chapter_order_01.inc"
};

short install_chapter_order_02[3] = {
#include "file/install/install_chapter_order_02.inc"
};

short install_chapter_order_03[9] = {
#include "file/install/install_chapter_order_03.inc"
};

short install_chapter_order_04[7] = {
#include "file/install/install_chapter_order_04.inc"
};

short install_chapter_order_05[5] = {
#include "file/install/install_chapter_order_05.inc"
};

short install_chapter_order_06[6] = {
#include "file/install/install_chapter_order_06.inc"
};

short install_chapter_order_07[6] = {
#include "file/install/install_chapter_order_07.inc"
};

short install_chapter_order_08[7] = {
#include "file/install/install_chapter_order_08.inc"
};

short install_chapter_order_09[5] = {
#include "file/install/install_chapter_order_09.inc"
};

short install_chapter_order_10[6] = {
#include "file/install/install_chapter_order_10.inc"
};

short install_chapter_order_11[6] = {
#include "file/install/install_chapter_order_11.inc"
};

short install_chapter_order_12[8] = {
#include "file/install/install_chapter_order_12.inc"
};

short install_chapter_order_13[5] = {
#include "file/install/install_chapter_order_13.inc"
};

short install_chapter_order_14[4] = {
#include "file/install/install_chapter_order_14.inc"
};

short install_chapter_order_15[4] = {
#include "file/install/install_chapter_order_15.inc"
};

// each chapter's order: the lists install_chapter_step takes first for that
// chapter, each by its index in a difficulty's set. a null ends the
// orders
short *install_chapter_orders[INSTALL_CHAPTERS + 1] = {
    install_chapter_order_00,
    install_chapter_order_01,
    install_chapter_order_02,
    install_chapter_order_03,
    install_chapter_order_04,
    install_chapter_order_05,
    install_chapter_order_06,
    install_chapter_order_07,
    install_chapter_order_08,
    install_chapter_order_09,
    install_chapter_order_10,
    install_chapter_order_11,
    install_chapter_order_12,
    install_chapter_order_13,
    install_chapter_order_14,
    install_chapter_order_15,
    0,
};

InstallRange install_extra_list_0_00[12] = {
#include "file/install/install_extra_list_0_00.inc"
};

InstallRange install_extra_list_3_00[13] = {
#include "file/install/install_extra_list_3_00.inc"
};

InstallRange install_extra_list_0_01[12] = {
#include "file/install/install_extra_list_0_01.inc"
};

InstallRange install_extra_list_0_02[13] = {
#include "file/install/install_extra_list_0_02.inc"
};

InstallRange install_extra_list_0_03[7] = {
#include "file/install/install_extra_list_0_03.inc"
};

InstallRange install_extra_list_0_04[12] = {
#include "file/install/install_extra_list_0_04.inc"
};

InstallRange install_extra_list_0_05[15] = {
#include "file/install/install_extra_list_0_05.inc"
};

InstallRange install_extra_list_2_05[16] = {
#include "file/install/install_extra_list_2_05.inc"
};

InstallRange install_extra_list_3_05[16] = {
#include "file/install/install_extra_list_3_05.inc"
};

InstallRange install_extra_list_4_05[16] = {
#include "file/install/install_extra_list_4_05.inc"
};

InstallRange install_extra_list_0_06[12] = {
#include "file/install/install_extra_list_0_06.inc"
};

InstallRange install_extra_list_2_06[12] = {
#include "file/install/install_extra_list_2_06.inc"
};

InstallRange install_extra_list_4_06[12] = {
#include "file/install/install_extra_list_4_06.inc"
};

InstallRange install_extra_list_0_07[14] = {
#include "file/install/install_extra_list_0_07.inc"
};

InstallRange install_extra_list_2_07[14] = {
#include "file/install/install_extra_list_2_07.inc"
};

InstallRange install_extra_list_4_07[14] = {
#include "file/install/install_extra_list_4_07.inc"
};

InstallRange install_extra_list_0_08[16] = {
#include "file/install/install_extra_list_0_08.inc"
};

InstallRange install_extra_list_2_08[17] = {
#include "file/install/install_extra_list_2_08.inc"
};

InstallRange install_extra_list_4_08[17] = {
#include "file/install/install_extra_list_4_08.inc"
};

InstallRange install_extra_list_0_09[10] = {
#include "file/install/install_extra_list_0_09.inc"
};

InstallRange install_extra_list_2_09[10] = {
#include "file/install/install_extra_list_2_09.inc"
};

InstallRange install_extra_list_0_10[12] = {
#include "file/install/install_extra_list_0_10.inc"
};

InstallRange install_extra_list_4_10[13] = {
#include "file/install/install_extra_list_4_10.inc"
};

InstallRange install_extra_list_0_11[9] = {
#include "file/install/install_extra_list_0_11.inc"
};

InstallRange install_extra_list_0_12[10] = {
#include "file/install/install_extra_list_0_12.inc"
};

InstallRange install_extra_list_4_12[11] = {
#include "file/install/install_extra_list_4_12.inc"
};

InstallRange install_extra_list_0_13[12] = {
#include "file/install/install_extra_list_0_13.inc"
};

InstallRange install_extra_list_3_13[13] = {
#include "file/install/install_extra_list_3_13.inc"
};

InstallRange install_extra_list_0_14[8] = {
#include "file/install/install_extra_list_0_14.inc"
};

InstallRange install_extra_list_3_14[8] = {
#include "file/install/install_extra_list_3_14.inc"
};

InstallRange install_extra_list_0_15[8] = {
#include "file/install/install_extra_list_0_15.inc"
};

InstallRange install_extra_list_3_15[8] = {
#include "file/install/install_extra_list_3_15.inc"
};

InstallRange install_extra_list_0_16[8] = {
#include "file/install/install_extra_list_0_16.inc"
};

// an extra list no difficulty's table names. nothing reads it
InstallRange unread_install_extra_list_2_16[9] = {
#include "file/install/unread_install_extra_list_2_16.inc"
};

InstallRange install_extra_list_3_16[10] = {
#include "file/install/install_extra_list_3_16.inc"
};

InstallRange install_extra_list_0_17[9] = {
#include "file/install/install_extra_list_0_17.inc"
};

InstallRange install_extra_list_2_17[10] = {
#include "file/install/install_extra_list_2_17.inc"
};

InstallRange install_extra_list_3_17[11] = {
#include "file/install/install_extra_list_3_17.inc"
};

InstallRange install_extra_list_0_18[7] = {
#include "file/install/install_extra_list_0_18.inc"
};

InstallRange install_extra_list_0_19[1] = {
#include "file/install/install_extra_list_0_19.inc"
};

InstallRange install_extra_list_0_20[6] = {
#include "file/install/install_extra_list_0_20.inc"
};

InstallRange install_extra_list_2_20[7] = {
#include "file/install/install_extra_list_2_20.inc"
};

InstallRange install_extra_list_0_21[10] = {
#include "file/install/install_extra_list_0_21.inc"
};

InstallRange install_extra_list_2_21[13] = {
#include "file/install/install_extra_list_2_21.inc"
};

InstallRange install_extra_list_0_22[9] = {
#include "file/install/install_extra_list_0_22.inc"
};

InstallRange install_extra_list_2_22[10] = {
#include "file/install/install_extra_list_2_22.inc"
};

InstallRange install_extra_list_3_22[11] = {
#include "file/install/install_extra_list_3_22.inc"
};

InstallRange install_extra_list_0_23[9] = {
#include "file/install/install_extra_list_0_23.inc"
};

InstallRange install_extra_list_2_23[11] = {
#include "file/install/install_extra_list_2_23.inc"
};

InstallRange install_extra_list_0_24[7] = {
#include "file/install/install_extra_list_0_24.inc"
};

InstallRange install_extra_list_3_24[8] = {
#include "file/install/install_extra_list_3_24.inc"
};

InstallRange install_extra_list_0_25[8] = {
#include "file/install/install_extra_list_0_25.inc"
};

InstallRange install_extra_list_2_25[9] = {
#include "file/install/install_extra_list_2_25.inc"
};

InstallRange install_extra_list_3_25[10] = {
#include "file/install/install_extra_list_3_25.inc"
};

InstallRange install_extra_list_4_25[9] = {
#include "file/install/install_extra_list_4_25.inc"
};

InstallRange install_extra_list_0_26[7] = {
#include "file/install/install_extra_list_0_26.inc"
};

InstallRange install_extra_list_2_26[7] = {
#include "file/install/install_extra_list_2_26.inc"
};

InstallRange install_extra_list_3_26[7] = {
#include "file/install/install_extra_list_3_26.inc"
};

InstallRange install_extra_list_0_27[12] = {
#include "file/install/install_extra_list_0_27.inc"
};

InstallRange install_extra_list_2_27[14] = {
#include "file/install/install_extra_list_2_27.inc"
};

InstallRange install_extra_list_3_27[15] = {
#include "file/install/install_extra_list_3_27.inc"
};

InstallRange install_extra_list_0_28[9] = {
#include "file/install/install_extra_list_0_28.inc"
};

InstallRange install_extra_list_0_29[13] = {
#include "file/install/install_extra_list_0_29.inc"
};

InstallRange install_extra_list_4_29[13] = {
#include "file/install/install_extra_list_4_29.inc"
};

InstallRange install_extra_list_0_30[9] = {
#include "file/install/install_extra_list_0_30.inc"
};

InstallRange install_extra_list_0_31[13] = {
#include "file/install/install_extra_list_0_31.inc"
};

InstallRange install_extra_list_4_31[14] = {
#include "file/install/install_extra_list_4_31.inc"
};

InstallRange install_extra_list_0_32[7] = {
#include "file/install/install_extra_list_0_32.inc"
};

InstallRange install_extra_list_0_33[9] = {
#include "file/install/install_extra_list_0_33.inc"
};

InstallRange install_extra_list_2_33[10] = {
#include "file/install/install_extra_list_2_33.inc"
};

InstallRange install_extra_list_0_34[14] = {
#include "file/install/install_extra_list_0_34.inc"
};

InstallRange install_extra_list_0_35[11] = {
#include "file/install/install_extra_list_0_35.inc"
};

InstallRange install_extra_list_2_35[11] = {
#include "file/install/install_extra_list_2_35.inc"
};

InstallRange install_extra_list_0_36[6] = {
#include "file/install/install_extra_list_0_36.inc"
};

InstallRange install_extra_list_3_36[7] = {
#include "file/install/install_extra_list_3_36.inc"
};

InstallRange install_extra_list_0_37[8] = {
#include "file/install/install_extra_list_0_37.inc"
};

InstallRange install_extra_list_4_37[8] = {
#include "file/install/install_extra_list_4_37.inc"
};

InstallRange install_extra_list_0_38[7] = {
#include "file/install/install_extra_list_0_38.inc"
};

InstallRange install_extra_list_0_39[7] = {
#include "file/install/install_extra_list_0_39.inc"
};

InstallRange install_extra_list_0_40[8] = {
#include "file/install/install_extra_list_0_40.inc"
};

InstallRange install_extra_list_0_41[6] = {
#include "file/install/install_extra_list_0_41.inc"
};

InstallRange install_extra_list_0_47[10] = {
#include "file/install/install_extra_list_0_47.inc"
};

InstallRange install_extra_list_2_47[12] = {
#include "file/install/install_extra_list_2_47.inc"
};

InstallRange install_extra_list_0_48[6] = {
#include "file/install/install_extra_list_0_48.inc"
};

InstallRange install_extra_list_3_48[7] = {
#include "file/install/install_extra_list_3_48.inc"
};

InstallRange install_extra_list_0_49[7] = {
#include "file/install/install_extra_list_0_49.inc"
};

InstallRange install_extra_list_0_50[6] = {
#include "file/install/install_extra_list_0_50.inc"
};

InstallRange install_extra_list_3_50[7] = {
#include "file/install/install_extra_list_3_50.inc"
};

InstallRange *install_extra_lists_00[INSTALL_EXTRA_LISTS] = {
    install_extra_list_0_00, install_extra_list_0_01, install_extra_list_0_02,
    install_extra_list_0_03, install_extra_list_0_04, install_extra_list_0_05,
    install_extra_list_0_06, install_extra_list_0_07, install_extra_list_0_08,
    install_extra_list_0_09, install_extra_list_0_10, install_extra_list_0_11,
    install_extra_list_0_12, install_extra_list_0_13, install_extra_list_0_14,
    install_extra_list_0_15, install_extra_list_0_16, install_extra_list_0_17,
    install_extra_list_0_18, install_extra_list_0_19, install_extra_list_0_20,
    install_extra_list_0_21, install_extra_list_0_22, install_extra_list_0_23,
    install_extra_list_0_24, install_extra_list_0_25, install_extra_list_0_26,
    install_extra_list_0_27, install_extra_list_0_28, install_extra_list_0_29,
    install_extra_list_0_30, install_extra_list_0_31, install_extra_list_0_32,
    install_extra_list_0_33, install_extra_list_0_34, install_extra_list_0_35,
    install_extra_list_0_36, install_extra_list_0_37, install_extra_list_0_38,
    install_extra_list_0_39, install_extra_list_0_40, install_extra_list_0_41,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_0_38,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_0_47,
    install_extra_list_0_48, install_extra_list_0_49, install_extra_list_0_50,
};

InstallRange *install_extra_lists_02[INSTALL_EXTRA_LISTS] = {
    install_extra_list_0_00, install_extra_list_0_01, install_extra_list_0_02,
    install_extra_list_0_03, install_extra_list_0_04, install_extra_list_2_05,
    install_extra_list_2_06, install_extra_list_2_07, install_extra_list_2_08,
    install_extra_list_2_09, install_extra_list_0_10, install_extra_list_0_11,
    install_extra_list_0_12, install_extra_list_0_13, install_extra_list_0_14,
    install_extra_list_0_15, install_extra_list_0_16, install_extra_list_2_17,
    install_extra_list_0_18, install_extra_list_0_19, install_extra_list_2_20,
    install_extra_list_2_21, install_extra_list_2_22, install_extra_list_2_23,
    install_extra_list_0_24, install_extra_list_2_25, install_extra_list_2_26,
    install_extra_list_2_27, install_extra_list_0_28, install_extra_list_0_29,
    install_extra_list_0_30, install_extra_list_0_31, install_extra_list_0_32,
    install_extra_list_2_33, install_extra_list_0_34, install_extra_list_2_35,
    install_extra_list_0_36, install_extra_list_0_37, install_extra_list_0_38,
    install_extra_list_0_39, install_extra_list_0_40, install_extra_list_0_41,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_0_38,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_2_47,
    install_extra_list_0_48, install_extra_list_0_49, install_extra_list_0_50,
};

InstallRange *install_extra_lists_03[INSTALL_EXTRA_LISTS] = {
    install_extra_list_3_00, install_extra_list_0_01, install_extra_list_0_02,
    install_extra_list_0_03, install_extra_list_0_04, install_extra_list_3_05,
    install_extra_list_0_06, install_extra_list_0_07, install_extra_list_2_08,
    install_extra_list_2_09, install_extra_list_0_10, install_extra_list_0_11,
    install_extra_list_0_12, install_extra_list_3_13, install_extra_list_3_14,
    install_extra_list_3_15, install_extra_list_3_16, install_extra_list_3_17,
    install_extra_list_0_18, install_extra_list_0_19, install_extra_list_2_20,
    install_extra_list_2_21, install_extra_list_3_22, install_extra_list_2_23,
    install_extra_list_3_24, install_extra_list_3_25, install_extra_list_3_26,
    install_extra_list_3_27, install_extra_list_0_28, install_extra_list_0_29,
    install_extra_list_0_30, install_extra_list_0_31, install_extra_list_0_32,
    install_extra_list_2_33, install_extra_list_0_34, install_extra_list_2_35,
    install_extra_list_3_36, install_extra_list_0_37, install_extra_list_0_38,
    install_extra_list_0_39, install_extra_list_0_40, install_extra_list_0_41,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_0_38,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_2_47,
    install_extra_list_3_48, install_extra_list_0_49, install_extra_list_3_50,
};

InstallRange *install_extra_lists_04[INSTALL_EXTRA_LISTS] = {
    install_extra_list_3_00, install_extra_list_0_01, install_extra_list_0_02,
    install_extra_list_0_03, install_extra_list_0_04, install_extra_list_4_05,
    install_extra_list_4_06, install_extra_list_4_07, install_extra_list_4_08,
    install_extra_list_2_09, install_extra_list_4_10, install_extra_list_0_11,
    install_extra_list_4_12, install_extra_list_3_13, install_extra_list_3_14,
    install_extra_list_3_15, install_extra_list_3_16, install_extra_list_3_17,
    install_extra_list_0_18, install_extra_list_0_19, install_extra_list_2_20,
    install_extra_list_2_21, install_extra_list_3_22, install_extra_list_2_23,
    install_extra_list_3_24, install_extra_list_4_25, install_extra_list_3_26,
    install_extra_list_3_27, install_extra_list_0_28, install_extra_list_4_29,
    install_extra_list_0_30, install_extra_list_4_31, install_extra_list_0_32,
    install_extra_list_2_33, install_extra_list_0_34, install_extra_list_2_35,
    install_extra_list_3_36, install_extra_list_4_37, install_extra_list_0_38,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_0_38,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_0_38,
    install_extra_list_0_38, install_extra_list_0_38, install_extra_list_2_47,
    install_extra_list_3_48, install_extra_list_0_49, install_extra_list_3_50,
};

// each difficulty's extra lists, by SavedGame.install_list
InstallRange **install_extra_list_sets[DIFFICULTIES] = {
    install_extra_lists_00, install_extra_lists_00, install_extra_lists_02,
    install_extra_lists_03, install_extra_lists_04,
};

InstallRange install_map_list_04[8] = {
#include "file/install/install_map_list_04.inc"
};

InstallRange install_map_list_05[7] = {
#include "file/install/install_map_list_05.inc"
};

InstallRange install_map_list_07[5] = {
#include "file/install/install_map_list_07.inc"
};

InstallRange install_map_list_08[8] = {
#include "file/install/install_map_list_08.inc"
};

InstallRange install_map_list_09[5] = {
#include "file/install/install_map_list_09.inc"
};

InstallRange install_map_list_10[7] = {
#include "file/install/install_map_list_10.inc"
};

InstallRange install_map_list_11[6] = {
#include "file/install/install_map_list_11.inc"
};

InstallRange install_map_list_12[6] = {
#include "file/install/install_map_list_12.inc"
};

InstallRange install_map_list_13[7] = {
#include "file/install/install_map_list_13.inc"
};

InstallRange install_map_list_14[7] = {
#include "file/install/install_map_list_14.inc"
};

InstallRange install_map_list_15[7] = {
#include "file/install/install_map_list_15.inc"
};

InstallRange install_map_list_16[6] = {
#include "file/install/install_map_list_16.inc"
};

InstallRange install_map_list_17[5] = {
#include "file/install/install_map_list_17.inc"
};

InstallRange install_map_list_19[5] = {
#include "file/install/install_map_list_19.inc"
};

InstallRange install_map_list_20[7] = {
#include "file/install/install_map_list_20.inc"
};

InstallRange install_map_list_21[5] = {
#include "file/install/install_map_list_21.inc"
};

InstallRange install_map_list_22[7] = {
#include "file/install/install_map_list_22.inc"
};

InstallRange install_map_list_23[4] = {
#include "file/install/install_map_list_23.inc"
};

InstallRange install_map_list_24[5] = {
#include "file/install/install_map_list_24.inc"
};

InstallRange install_map_list_25[6] = {
#include "file/install/install_map_list_25.inc"
};

InstallRange install_map_list_27[6] = {
#include "file/install/install_map_list_27.inc"
};

InstallRange install_map_list_28[4] = {
#include "file/install/install_map_list_28.inc"
};

InstallRange install_map_list_38[5] = {
#include "file/install/install_map_list_38.inc"
};

InstallRange install_map_list_40[6] = {
#include "file/install/install_map_list_40.inc"
};

InstallRange install_map_list_41[7] = {
#include "file/install/install_map_list_41.inc"
};

InstallRange install_map_list_43[6] = {
#include "file/install/install_map_list_43.inc"
};

InstallRange install_map_list_46[4] = {
#include "file/install/install_map_list_46.inc"
};

InstallRange install_map_list_50[7] = {
#include "file/install/install_map_list_50.inc"
};

InstallRange install_map_list_62[7] = {
#include "file/install/install_map_list_62.inc"
};

InstallRange install_map_list_64[4] = {
#include "file/install/install_map_list_64.inc"
};

InstallRange install_map_list_65[4] = {
#include "file/install/install_map_list_65.inc"
};

InstallRange install_map_list_67[4] = {
#include "file/install/install_map_list_67.inc"
};

InstallRange install_map_list_70[6] = {
#include "file/install/install_map_list_70.inc"
};

InstallRange install_map_list_71[6] = {
#include "file/install/install_map_list_71.inc"
};

InstallRange install_map_list_72[8] = {
#include "file/install/install_map_list_72.inc"
};

InstallRange install_map_list_73[7] = {
#include "file/install/install_map_list_73.inc"
};

InstallRange install_map_list_74[5] = {
#include "file/install/install_map_list_74.inc"
};

InstallRange install_map_list_75[6] = {
#include "file/install/install_map_list_75.inc"
};

InstallRange install_map_list_77[5] = {
#include "file/install/install_map_list_77.inc"
};

InstallRange install_map_list_78[7] = {
#include "file/install/install_map_list_78.inc"
};

InstallRange install_map_list_79[6] = {
#include "file/install/install_map_list_79.inc"
};

InstallRange install_map_list_80[4] = {
#include "file/install/install_map_list_80.inc"
};

InstallRange install_map_list_81[5] = {
#include "file/install/install_map_list_81.inc"
};

InstallRange install_map_list_82[9] = {
#include "file/install/install_map_list_82.inc"
};

InstallRange install_map_list_01[1] = {
#include "file/install/install_map_list_01.inc"
};

InstallRange install_map_list_00[38] = {
#include "file/install/install_map_list_00.inc"
};

#define INSTALL_MAP_LISTS 89

InstallRange *install_map_lists[INSTALL_MAP_LISTS + 1] = {
    install_map_list_00, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_04, install_map_list_05,
    install_map_list_01, install_map_list_07, install_map_list_08,
    install_map_list_09, install_map_list_10, install_map_list_11,
    install_map_list_12, install_map_list_13, install_map_list_14,
    install_map_list_15, install_map_list_16, install_map_list_17,
    install_map_list_01, install_map_list_19, install_map_list_20,
    install_map_list_21, install_map_list_22, install_map_list_23,
    install_map_list_24, install_map_list_25, install_map_list_01,
    install_map_list_27, install_map_list_28, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_38,
    install_map_list_01, install_map_list_40, install_map_list_41,
    install_map_list_01, install_map_list_43, install_map_list_01,
    install_map_list_01, install_map_list_46, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_50,
    install_map_list_01, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_62,
    install_map_list_01, install_map_list_64, install_map_list_65,
    install_map_list_01, install_map_list_67, install_map_list_14,
    install_map_list_01, install_map_list_70, install_map_list_71,
    install_map_list_72, install_map_list_73, install_map_list_74,
    install_map_list_75, install_map_list_01, install_map_list_77,
    install_map_list_78, install_map_list_79, install_map_list_80,
    install_map_list_81, install_map_list_82, install_map_list_01,
    install_map_list_01, install_map_list_01, install_map_list_01,
    install_map_list_01, install_map_list_01, 0,
};

// the archives install_listed_remove removes, ended by -1
short install_archives_removed[52] = {
#include "file/install/install_archives_removed.inc"
};

// by SavedGame.player_set
short install_player_set_archives[8] = {
#include "file/install/install_player_set_archives.inc"
};

struct InstallRecord install_record;

void install_record_load(void)
{
    char path[128];
    install_record_read((char *)&install_record, sizeof(install_record));
    if (install_record.version == 0) {
        install_record.version = install_version;
        install_record_write((char *)&install_record, sizeof(install_record));
    } else if (install_version != install_record.version) {
        XFormatUtilityDrive();
        memset(&install_record, 0, sizeof(install_record));
        install_record.version = install_version;
        install_record_write((char *)&install_record, sizeof(install_record));
    }
    install_record_prune();
    if (install_record_get(INSTALL_STARTUP_ARCHIVE) &&
        partitions.states[INSTALL_STARTUP_ARCHIVE] != PARTITION_FROM_COPY) {
        sprintf(path, ARCHIVE_COPY_PATH_FORMAT_TEXT,
                archive_name(INSTALL_STARTUP_ARCHIVE));
        partition_set_path(INSTALL_STARTUP_ARCHIVE, path);
    }
}

int install_startup_archive_step(void)
{
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return 1;
    }
    int status = install_copy_status_take();
    if (status == INSTALL_COPYING) {
        return 1;
    }
    if (status == INSTALL_COPIED) {
        install_archive_finish(install_archive_copying);
        return 1;
    }
    if (status == INSTALL_COPY_TIMED_OUT) {
        disc_error_show();
        return 1;
    }
    // the archive is recorded as copied, so that the steps go on past it
    if (status == INSTALL_COPY_WRITE_FAILED) {
        install_record_set(install_archive_copying, 1);
        install_archive_use_disc(install_archive_copying);
        return 1;
    }
    if (!install_record_get(INSTALL_STARTUP_ARCHIVE)) {
        // here and below, an existing copy that the record lacks is deleted
        // first, and a later call makes it again
        if (archive_copy_exists(INSTALL_STARTUP_ARCHIVE)) {
            install_archive_use_disc(INSTALL_STARTUP_ARCHIVE);
            return 1;
        }
        install_archive_copying = INSTALL_STARTUP_ARCHIVE;
        install_archive_copy(install_archive_copying);
        return 1;
    }
    return 0;
}

void install_partitions_use_copies(void)
{
    char path[128];
    for (short archive = 0; archive < INSTALL_ARCHIVES; archive++) {
        if (!archive_stays_on_disc_inline(archive) &&
            install_record_get(archive) &&
            partitions.states[archive] != PARTITION_FROM_COPY) {
            sprintf(path, ARCHIVE_COPY_PATH_FORMAT_TEXT, archive_name(archive));
            partition_set_path(archive, path);
        }
    }
}

void install_chapter_lists_prune(void)
{
    if (!install_list_file()) {
        for (unsigned int i = 0; i < INSTALL_CHAPTERS; i++) {
            install_list_prune(
                install_chapter_list_sets[saved_game.difficulty][i]);
        }
    } else {
        for (InstallRange **list = install_list_file()->chapter_lists; *list;
             list++) {
            install_list_prune(*list);
        }
    }
}

void install_listed_remove(void)
{
    for (int i = 0; install_archives_removed[i] != -1; i++) {
        if (install_record_get(install_archives_removed[i])) {
            install_archive_remove(install_archives_removed[i], 1);
        }
    }
}

int install_extra_step(unsigned short index)
{
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return 1;
    }
    int status = install_copy_status_take();
    if (status == INSTALL_COPYING) {
        return 1;
    }
    if (status == INSTALL_COPIED) {
        install_archive_finish(install_archive_copying);
        return 1;
    }
    if (status == INSTALL_COPY_TIMED_OUT) {
        disc_error_show();
        return 1;
    }
    if (status == INSTALL_COPY_WRITE_FAILED) {
        install_record_set(install_archive_copying, 1);
        install_archive_use_disc(install_archive_copying);
        return 1;
    }
    InstallRange *list = 0;
    if (index < INSTALL_EXTRA_LISTS_TAKEN) {
        if (!install_list_file()) {
            list = install_extra_list_sets[saved_game.difficulty][index];
            install_extra_index = index;
        } else {
            list = install_list_file()->extra_lists[index];
        }
    }
    if (install_list_early_step(list)) {
        return 1;
    }
    return 0;
}

int install_chapter_list_step(void)
{
    install_extra_index = 0;
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return 1;
    }
    int status = install_copy_status_take();
    if (status == INSTALL_COPYING) {
        return 1;
    }
    if (status == INSTALL_COPIED) {
        install_archive_finish(install_archive_copying);
        return 1;
    }
    if (status == INSTALL_COPY_TIMED_OUT) {
        disc_error_show();
        return 1;
    }
    if (status == INSTALL_COPY_WRITE_FAILED) {
        install_record_set(install_archive_copying, 1);
        install_archive_use_disc(install_archive_copying);
        return 1;
    }
    // @hack spelling: test the result of the call in each branch. one test
    // after both branches would cover it
    if (!install_list_file()) {
        InstallRange **lists = install_chapter_list_sets[saved_game.difficulty];
        if (install_list_early_step(lists[chapter_current])) {
            return 1;
        }
    } else {
        InstallRange **lists = install_list_file()->chapter_lists;
        if (install_list_early_step(lists[chapter_current])) {
            return 1;
        }
    }
    return 0;
}

int install_map_list_step(unsigned short map)
{
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return 1;
    }
    int status = install_copy_status_take();
    if (status == INSTALL_COPYING) {
        return 1;
    }
    if (status == INSTALL_COPIED) {
        install_archive_finish(install_archive_copying);
        return 1;
    }
    if (status == INSTALL_COPY_TIMED_OUT) {
        disc_error_show();
        return 1;
    }
    if (status == INSTALL_COPY_WRITE_FAILED) {
        install_record_set(install_archive_copying, 1);
        install_archive_use_disc(install_archive_copying);
        return 1;
    }
    // convert the map id to a list index. MAP_ADVERTISE_01 onward reuses lists
    // starting at MAP_MISSION_51, MAP_ITEM_01_1 onward at MAP_MISSION_32
    if (map >= MAP_ITEM_01_1) {
        map = map - MAP_ITEM_01_1 + MAP_MISSION_32 - MAP_LIVE_STORY_00;
    } else if (map >= MAP_ADVERTISE_01) {
        map = map - MAP_ADVERTISE_01 + MAP_MISSION_51 - MAP_LIVE_STORY_00;
    } else {
        map -= MAP_LIVE_STORY_00;
    }
    if (!install_list_file()) {
        if (install_list_early_step(install_map_lists[map])) {
            return 1;
        }
    }
    return 0;
}

int install_chapter_step(unsigned short chapter)
{
    int status = install_copy_status_take();
    if ((movie_playing < MOVIE_NONE || load_queue_busy_inline()) &&
        status == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_PAUSE;
        return 0;
    }
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return 1;
    }
    if (status == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_RUN;
        return 1;
    }
    if (status == INSTALL_COPIED) {
        install_archive_finish(install_archive_copying);
        return 1;
    }
    if (status == INSTALL_COPY_TIMED_OUT) {
        disc_error_show();
        return 1;
    }
    if (status == INSTALL_COPY_WRITE_FAILED) {
        install_record_set(install_archive_copying, 1);
        install_archive_use_disc(install_archive_copying);
        return 1;
    }
    char taken[INSTALL_CHAPTERS]; // by list, so that none is taken twice
    memset(taken, 0, sizeof(taken));
    InstallRange **chapter_lists;
    short **chapter_orders;
    if (!install_list_file()) {
        if (install_extra_index != 0) {
            if (install_list_step(
                    install_extra_list_sets[saved_game.difficulty]
                                           [install_extra_index])) {
                return 1;
            }
            install_extra_index = 0;
        }
        chapter_lists = install_chapter_list_sets[saved_game.difficulty];
        chapter_orders = install_chapter_orders;
    } else {
        chapter_orders = install_list_file()->chapter_orders;
        chapter_lists = install_list_file()->chapter_lists;
    }
    for (short *index = chapter_orders[chapter]; *index < INSTALL_ORDER_END;
         index++) {
        if (install_list_step(chapter_lists[*index])) {
            return 1;
        }
        taken[*index] = 1;
    }
    for (unsigned short i = 0; chapter_orders[i]; i++) {
        if (i == chapter) {
            continue;
        }
        for (short *index = chapter_orders[i]; *index < INSTALL_ORDER_END;
             index++) {
            if (!taken[*index]) {
                if (install_list_step(chapter_lists[*index])) {
                    return 1;
                }
                taken[*index] = 1;
            }
        }
    }
    install_archive_copying = INSTALL_ARCHIVES;
    return 0;
}

int install_map_step(unsigned short map)
{
    int status = install_copy_status_take();
    if ((movie_playing < MOVIE_NONE || load_queue_busy_inline()) &&
        status == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_PAUSE;
        return 0;
    }
    if (partitions_load_status != PARTITIONS_LOAD_IDLE) {
        return 1;
    }
    if (status == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_RUN;
        return 1;
    }
    if (status == INSTALL_COPIED) {
        install_archive_finish(install_archive_copying);
        return 1;
    }
    if (status == INSTALL_COPY_TIMED_OUT) {
        disc_error_show();
        return 1;
    }
    if (status == INSTALL_COPY_WRITE_FAILED) {
        install_record_set(install_archive_copying, 1);
        install_archive_use_disc(install_archive_copying);
        return 1;
    }
    unsigned short index; // as in install_map_list_step
    if (map >= MAP_ITEM_01_1) {
        index = map - MAP_ITEM_01_1 + MAP_MISSION_32 - MAP_LIVE_STORY_00;
    } else if (map >= MAP_ADVERTISE_01) {
        index = map - MAP_ADVERTISE_01 + MAP_MISSION_51 - MAP_LIVE_STORY_00;
    } else {
        index = map - MAP_LIVE_STORY_00;
    }
    for (unsigned short i = index; install_map_lists[i]; i++) {
        if (install_list_step(install_map_lists[i])) {
            return 1;
        }
    }
    // @hack spelling: the loop condition is index != i. i < index stops at the
    // same point
    for (unsigned short i = 0; index != i; i++) {
        if (install_list_step(install_map_lists[i])) {
            return 1;
        }
    }
    install_archive_copying = INSTALL_ARCHIVES;
    return 0;
}

// the part of a step that copies the archive of saved_game's player_set
int install_player_set_step(void)
{
    if (!install_record_get(
            install_player_set_archives[saved_game.player_set])) {
        if (archive_copy_exists(
                install_player_set_archives[saved_game.player_set])) {
            install_archive_use_disc(
                install_player_set_archives[saved_game.player_set]);
            return 1;
        }
        install_archive_copy(
            install_player_set_archives[saved_game.player_set]);
        install_archive_copying =
            install_player_set_archives[saved_game.player_set];
        return 1;
    }
    return 0;
}

void install_list_prune(InstallRange *list)
{
    short chapter = chapter_current;
    for (; list->archive != -1; list++) {
        if (install_record_get(list->archive) &&
            !install_range_holds(list, chapter)) {
            install_archive_remove(list->archive, 1);
        }
    }
}

// copy the archives needed before a map can start. list may be null
int install_list_early_step(InstallRange *list)
{
    short chapter = chapter_current;
    if (!install_record_get(INSTALL_PLAY_ARCHIVE)) {
        if (archive_copy_exists(INSTALL_PLAY_ARCHIVE)) {
            install_archive_use_disc(INSTALL_PLAY_ARCHIVE);
            return 1;
        }
        install_archive_copy(INSTALL_PLAY_ARCHIVE);
        install_archive_copying = INSTALL_PLAY_ARCHIVE;
        return 1;
    }
    if (install_player_set_step()) {
        return 1;
    }
    if (!list) {
        return 0;
    }
    while (list->archive != -1) {
        if (list->early && !install_record_get(list->archive) &&
            install_range_holds(list, chapter)) {
            if (archive_copy_exists(list->archive)) {
                install_archive_use_disc(list->archive);
                return 1;
            }
            if (!install_archive_copy(list->archive)) {
                install_archive_copying = list->archive;
                return 1;
            }
        }
        list++;
    }
    return 0;
}

// the part of a step in play that copies or removes an archive of list
int install_list_step(InstallRange *list)
{
    short chapter = chapter_current;
    while (list->archive != -1) {
        if (!install_record_get(list->archive)) {
            if (install_range_holds(list, chapter)) {
                if (archive_copy_exists(list->archive)) {
                    install_archive_use_disc(list->archive);
                    return 1;
                }
                if (!install_archive_copy(list->archive)) {
                    install_archive_copying = list->archive;
                    return 1;
                }
            }
        } else if (!install_range_holds(list, chapter)) {
            install_archive_remove(list->archive, 0);
            return 1;
        }
        list++;
    }
    return 0;
}
