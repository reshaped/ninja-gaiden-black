// the scenes' lists and places, and what starts and closes a scene

#ifdef NGB_ARM64
#include <stdio.h>
#include <stdlib.h>
#endif
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/read.h"
#include "game/requests.h"
#include "item/table.h"
#include "map/load_list.h"
#include "map/map.h"
#include "scene/list.h"
#include "scene/scene.h"
#include "screen/screen.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/sprite_animation.h"
#include "ui/text_box.h"
#include "unit/lookup.h"
#include "scene/list/text.inc"
#include "scene/list/values.inc"

// map sentinel for scenes that use the player's stage
#define SCENE_PLACE_NONE 0xffff

// map, stage and loading options returned by scene_place_get
struct ScenePlace {
    unsigned short map; // or SCENE_PLACE_NONE
    unsigned short stage;
    unsigned char with_characters;
    unsigned char with_objects;
    unsigned char with_items;
    unsigned char unused;
    int reserve;
};

int scene_count = SCENE_COUNT_INITIAL;

int unread_42d490 = UNREAD_42D490_INITIAL;

// lists, places and sound bank files for each scene, in game order. this order
// puts a few places before their lists
SceneListEntry scene_0_list[1] = {
#include "scene/list/scene_0_list.inc"
};

ScenePlace scene_0_place = {
#include "scene/list/scene_0_place.inc"
};

unsigned short scene_0_sound_bank_files[2] = {
#include "scene/list/scene_0_sound_bank_files.inc"
};

SceneListEntry scene_1_list[7] = {
#include "scene/list/scene_1_list.inc"
};

ScenePlace scene_1_place = {
#include "scene/list/scene_1_place.inc"
};

unsigned short scene_1_sound_bank_files[4] = {
#include "scene/list/scene_1_sound_bank_files.inc"
};

ScenePlace scene_2_place = {
#include "scene/list/scene_2_place.inc"
};

SceneListEntry scene_2_list[10] = {
#include "scene/list/scene_2_list.inc"
};

unsigned short scene_2_sound_bank_files[2] = {
#include "scene/list/scene_2_sound_bank_files.inc"
};

ScenePlace scene_3_place = {
#include "scene/list/scene_3_place.inc"
};

SceneListEntry scene_3_list[8] = {
#include "scene/list/scene_3_list.inc"
};

unsigned short scene_3_sound_bank_files[2] = {
#include "scene/list/scene_3_sound_bank_files.inc"
};

SceneListEntry scene_4_list[8] = {
#include "scene/list/scene_4_list.inc"
};

ScenePlace scene_4_place = {
#include "scene/list/scene_4_place.inc"
};

unsigned short scene_4_sound_bank_files[2] = {
#include "scene/list/scene_4_sound_bank_files.inc"
};

SceneListEntry scene_5_list[9] = {
#include "scene/list/scene_5_list.inc"
};

ScenePlace scene_5_place = {
#include "scene/list/scene_5_place.inc"
};

unsigned short scene_5_sound_bank_files[4] = {
#include "scene/list/scene_5_sound_bank_files.inc"
};

SceneListEntry scene_6_list[9] = {
#include "scene/list/scene_6_list.inc"
};

ScenePlace scene_6_place = {
#include "scene/list/scene_6_place.inc"
};

unsigned short scene_6_sound_bank_files[2] = {
#include "scene/list/scene_6_sound_bank_files.inc"
};

SceneListEntry scene_7_list[10] = {
#include "scene/list/scene_7_list.inc"
};

ScenePlace scene_7_place = {
#include "scene/list/scene_7_place.inc"
};

unsigned short scene_7_sound_bank_files[4] = {
#include "scene/list/scene_7_sound_bank_files.inc"
};

SceneListEntry scene_8_list[9] = {
#include "scene/list/scene_8_list.inc"
};

ScenePlace scene_8_place = {
#include "scene/list/scene_8_place.inc"
};

unsigned short scene_8_sound_bank_files[2] = {
#include "scene/list/scene_8_sound_bank_files.inc"
};

SceneListEntry scene_9_list[9] = {
#include "scene/list/scene_9_list.inc"
};

ScenePlace scene_9_place = {
#include "scene/list/scene_9_place.inc"
};

unsigned short scene_9_sound_bank_files[4] = {
#include "scene/list/scene_9_sound_bank_files.inc"
};

SceneListEntry scene_10_list[11] = {
#include "scene/list/scene_10_list.inc"
};

ScenePlace scene_10_place = {
#include "scene/list/scene_10_place.inc"
};

unsigned short scene_10_sound_bank_files[4] = {
#include "scene/list/scene_10_sound_bank_files.inc"
};

SceneListEntry scene_11_list[12] = {
#include "scene/list/scene_11_list.inc"
};

ScenePlace scene_11_place = {
#include "scene/list/scene_11_place.inc"
};

unsigned short scene_11_sound_bank_files[2] = {
#include "scene/list/scene_11_sound_bank_files.inc"
};

SceneListEntry scene_12_list[7] = {
#include "scene/list/scene_12_list.inc"
};

ScenePlace scene_12_place = {
#include "scene/list/scene_12_place.inc"
};

unsigned short scene_12_sound_bank_files[2] = {
#include "scene/list/scene_12_sound_bank_files.inc"
};

SceneListEntry scene_13_list[10] = {
#include "scene/list/scene_13_list.inc"
};

ScenePlace scene_13_place = {
#include "scene/list/scene_13_place.inc"
};

unsigned short scene_13_sound_bank_files[2] = {
#include "scene/list/scene_13_sound_bank_files.inc"
};

SceneListEntry scene_14_list[9] = {
#include "scene/list/scene_14_list.inc"
};

ScenePlace scene_14_place = {
#include "scene/list/scene_14_place.inc"
};

unsigned short scene_14_sound_bank_files[2] = {
#include "scene/list/scene_14_sound_bank_files.inc"
};

SceneListEntry scene_15_list[12] = {
#include "scene/list/scene_15_list.inc"
};

ScenePlace scene_15_place = {
#include "scene/list/scene_15_place.inc"
};

unsigned short scene_15_sound_bank_files[2] = {
#include "scene/list/scene_15_sound_bank_files.inc"
};

SceneListEntry scene_16_list[13] = {
#include "scene/list/scene_16_list.inc"
};

ScenePlace scene_16_place = {
#include "scene/list/scene_16_place.inc"
};

unsigned short scene_16_sound_bank_files[2] = {
#include "scene/list/scene_16_sound_bank_files.inc"
};

SceneListEntry scene_17_list[14] = {
#include "scene/list/scene_17_list.inc"
};

ScenePlace scene_17_place = {
#include "scene/list/scene_17_place.inc"
};

unsigned short scene_17_sound_bank_files[4] = {
#include "scene/list/scene_17_sound_bank_files.inc"
};

SceneListEntry scene_18_list[12] = {
#include "scene/list/scene_18_list.inc"
};

ScenePlace scene_18_place = {
#include "scene/list/scene_18_place.inc"
};

unsigned short scene_18_sound_bank_files[2] = {
#include "scene/list/scene_18_sound_bank_files.inc"
};

SceneListEntry scene_19_list[11] = {
#include "scene/list/scene_19_list.inc"
};

ScenePlace scene_19_place = {
#include "scene/list/scene_19_place.inc"
};

unsigned short scene_19_sound_bank_files[2] = {
#include "scene/list/scene_19_sound_bank_files.inc"
};

SceneListEntry scene_20_list[8] = {
#include "scene/list/scene_20_list.inc"
};

ScenePlace scene_20_place = {
#include "scene/list/scene_20_place.inc"
};

unsigned short scene_20_sound_bank_files[4] = {
#include "scene/list/scene_20_sound_bank_files.inc"
};

SceneListEntry scene_21_list[11] = {
#include "scene/list/scene_21_list.inc"
};

ScenePlace scene_21_place = {
#include "scene/list/scene_21_place.inc"
};

unsigned short scene_21_sound_bank_files[2] = {
#include "scene/list/scene_21_sound_bank_files.inc"
};

ScenePlace scene_22_place = {
#include "scene/list/scene_22_place.inc"
};

SceneListEntry scene_22_list[8] = {
#include "scene/list/scene_22_list.inc"
};

unsigned short scene_22_sound_bank_files[4] = {
#include "scene/list/scene_22_sound_bank_files.inc"
};

ScenePlace scene_23_place = {
#include "scene/list/scene_23_place.inc"
};

SceneListEntry scene_23_list[11] = {
#include "scene/list/scene_23_list.inc"
};

unsigned short scene_23_sound_bank_files[4] = {
#include "scene/list/scene_23_sound_bank_files.inc"
};

ScenePlace scene_24_place = {
#include "scene/list/scene_24_place.inc"
};

SceneListEntry scene_24_list[13] = {
#include "scene/list/scene_24_list.inc"
};

unsigned short scene_24_sound_bank_files[4] = {
#include "scene/list/scene_24_sound_bank_files.inc"
};

SceneListEntry scene_25_list[10] = {
#include "scene/list/scene_25_list.inc"
};

ScenePlace scene_25_place = {
#include "scene/list/scene_25_place.inc"
};

unsigned short scene_25_sound_bank_files[2] = {
#include "scene/list/scene_25_sound_bank_files.inc"
};

SceneListEntry scene_26_list[10] = {
#include "scene/list/scene_26_list.inc"
};

ScenePlace scene_26_place = {
#include "scene/list/scene_26_place.inc"
};

unsigned short scene_26_sound_bank_files[4] = {
#include "scene/list/scene_26_sound_bank_files.inc"
};

SceneListEntry scene_27_list[9] = {
#include "scene/list/scene_27_list.inc"
};

ScenePlace scene_27_place = {
#include "scene/list/scene_27_place.inc"
};

unsigned short scene_27_sound_bank_files[4] = {
#include "scene/list/scene_27_sound_bank_files.inc"
};

SceneListEntry scene_28_list[10] = {
#include "scene/list/scene_28_list.inc"
};

ScenePlace scene_28_place = {
#include "scene/list/scene_28_place.inc"
};

unsigned short scene_28_sound_bank_files[4] = {
#include "scene/list/scene_28_sound_bank_files.inc"
};

SceneListEntry scene_29_list[12] = {
#include "scene/list/scene_29_list.inc"
};

ScenePlace scene_29_place = {
#include "scene/list/scene_29_place.inc"
};

unsigned short scene_29_sound_bank_files[4] = {
#include "scene/list/scene_29_sound_bank_files.inc"
};

SceneListEntry scene_30_list[8] = {
#include "scene/list/scene_30_list.inc"
};

ScenePlace scene_30_place = {
#include "scene/list/scene_30_place.inc"
};

unsigned short scene_30_sound_bank_files[4] = {
#include "scene/list/scene_30_sound_bank_files.inc"
};

SceneListEntry scene_31_list[10] = {
#include "scene/list/scene_31_list.inc"
};

ScenePlace scene_31_place = {
#include "scene/list/scene_31_place.inc"
};

unsigned short scene_31_sound_bank_files[4] = {
#include "scene/list/scene_31_sound_bank_files.inc"
};

SceneListEntry scene_32_list[10] = {
#include "scene/list/scene_32_list.inc"
};

ScenePlace scene_32_place = {
#include "scene/list/scene_32_place.inc"
};

unsigned short scene_32_sound_bank_files[4] = {
#include "scene/list/scene_32_sound_bank_files.inc"
};

SceneListEntry scene_33_list[8] = {
#include "scene/list/scene_33_list.inc"
};

ScenePlace scene_33_place = {
#include "scene/list/scene_33_place.inc"
};

unsigned short scene_33_sound_bank_files[2] = {
#include "scene/list/scene_33_sound_bank_files.inc"
};

SceneListEntry scene_34_list[12] = {
#include "scene/list/scene_34_list.inc"
};

ScenePlace scene_34_place = {
#include "scene/list/scene_34_place.inc"
};

unsigned short scene_34_sound_bank_files[2] = {
#include "scene/list/scene_34_sound_bank_files.inc"
};

SceneListEntry scene_35_list[10] = {
#include "scene/list/scene_35_list.inc"
};

ScenePlace scene_35_place = {
#include "scene/list/scene_35_place.inc"
};

unsigned short scene_35_sound_bank_files[2] = {
#include "scene/list/scene_35_sound_bank_files.inc"
};

SceneListEntry scene_36_list[9] = {
#include "scene/list/scene_36_list.inc"
};

ScenePlace scene_36_place = {
#include "scene/list/scene_36_place.inc"
};

unsigned short scene_36_sound_bank_files[4] = {
#include "scene/list/scene_36_sound_bank_files.inc"
};

SceneListEntry scene_37_list[9] = {
#include "scene/list/scene_37_list.inc"
};

ScenePlace scene_37_place = {
#include "scene/list/scene_37_place.inc"
};

unsigned short scene_37_sound_bank_files[4] = {
#include "scene/list/scene_37_sound_bank_files.inc"
};

SceneListEntry scene_38_list[8] = {
#include "scene/list/scene_38_list.inc"
};

ScenePlace scene_38_place = {
#include "scene/list/scene_38_place.inc"
};

unsigned short scene_38_sound_bank_files[4] = {
#include "scene/list/scene_38_sound_bank_files.inc"
};

SceneListEntry scene_39_list[8] = {
#include "scene/list/scene_39_list.inc"
};

ScenePlace scene_39_place = {
#include "scene/list/scene_39_place.inc"
};

unsigned short scene_39_sound_bank_files[2] = {
#include "scene/list/scene_39_sound_bank_files.inc"
};

SceneListEntry scene_40_list[5] = {
#include "scene/list/scene_40_list.inc"
};

ScenePlace scene_40_place = {
#include "scene/list/scene_40_place.inc"
};

unsigned short scene_40_sound_bank_files[2] = {
#include "scene/list/scene_40_sound_bank_files.inc"
};

SceneListEntry scene_41_list[11] = {
#include "scene/list/scene_41_list.inc"
};

ScenePlace scene_41_place = {
#include "scene/list/scene_41_place.inc"
};

unsigned short scene_41_sound_bank_files[2] = {
#include "scene/list/scene_41_sound_bank_files.inc"
};

SceneListEntry scene_42_list[10] = {
#include "scene/list/scene_42_list.inc"
};

ScenePlace scene_42_place = {
#include "scene/list/scene_42_place.inc"
};

unsigned short scene_42_sound_bank_files[2] = {
#include "scene/list/scene_42_sound_bank_files.inc"
};

SceneListEntry scene_43_list[11] = {
#include "scene/list/scene_43_list.inc"
};

ScenePlace scene_43_place = {
#include "scene/list/scene_43_place.inc"
};

unsigned short scene_43_sound_bank_files[2] = {
#include "scene/list/scene_43_sound_bank_files.inc"
};

SceneListEntry scene_44_list[7] = {
#include "scene/list/scene_44_list.inc"
};

ScenePlace scene_44_place = {
#include "scene/list/scene_44_place.inc"
};

unsigned short scene_44_sound_bank_files[2] = {
#include "scene/list/scene_44_sound_bank_files.inc"
};

SceneListEntry scene_45_list[12] = {
#include "scene/list/scene_45_list.inc"
};

ScenePlace scene_45_place = {
#include "scene/list/scene_45_place.inc"
};

unsigned short scene_45_sound_bank_files[2] = {
#include "scene/list/scene_45_sound_bank_files.inc"
};

SceneListEntry scene_46_list[9] = {
#include "scene/list/scene_46_list.inc"
};

ScenePlace scene_46_place = {
#include "scene/list/scene_46_place.inc"
};

unsigned short scene_46_sound_bank_files[2] = {
#include "scene/list/scene_46_sound_bank_files.inc"
};

SceneListEntry scene_47_list[8] = {
#include "scene/list/scene_47_list.inc"
};

ScenePlace scene_47_place = {
#include "scene/list/scene_47_place.inc"
};

unsigned short scene_47_sound_bank_files[2] = {
#include "scene/list/scene_47_sound_bank_files.inc"
};

SceneListEntry scene_48_list[8] = {
#include "scene/list/scene_48_list.inc"
};

ScenePlace scene_48_place = {
#include "scene/list/scene_48_place.inc"
};

unsigned short scene_48_sound_bank_files[2] = {
#include "scene/list/scene_48_sound_bank_files.inc"
};

SceneListEntry scene_49_list[11] = {
#include "scene/list/scene_49_list.inc"
};

ScenePlace scene_49_place = {
#include "scene/list/scene_49_place.inc"
};

unsigned short scene_49_sound_bank_files[4] = {
#include "scene/list/scene_49_sound_bank_files.inc"
};

SceneListEntry scene_50_list[12] = {
#include "scene/list/scene_50_list.inc"
};

ScenePlace scene_50_place = {
#include "scene/list/scene_50_place.inc"
};

unsigned short scene_50_sound_bank_files[6] = {
#include "scene/list/scene_50_sound_bank_files.inc"
};

SceneListEntry scene_51_list[13] = {
#include "scene/list/scene_51_list.inc"
};

ScenePlace scene_51_place = {
#include "scene/list/scene_51_place.inc"
};

unsigned short scene_51_sound_bank_files[4] = {
#include "scene/list/scene_51_sound_bank_files.inc"
};

SceneListEntry scene_52_list[8] = {
#include "scene/list/scene_52_list.inc"
};

ScenePlace scene_52_place = {
#include "scene/list/scene_52_place.inc"
};

unsigned short scene_52_sound_bank_files[2] = {
#include "scene/list/scene_52_sound_bank_files.inc"
};

SceneListEntry scene_53_list[10] = {
#include "scene/list/scene_53_list.inc"
};

ScenePlace scene_53_place = {
#include "scene/list/scene_53_place.inc"
};

unsigned short scene_53_sound_bank_files[2] = {
#include "scene/list/scene_53_sound_bank_files.inc"
};

SceneListEntry scene_54_list[10] = {
#include "scene/list/scene_54_list.inc"
};

ScenePlace scene_54_place = {
#include "scene/list/scene_54_place.inc"
};

unsigned short scene_54_sound_bank_files[2] = {
#include "scene/list/scene_54_sound_bank_files.inc"
};

SceneListEntry scene_55_list[9] = {
#include "scene/list/scene_55_list.inc"
};

ScenePlace scene_55_place = {
#include "scene/list/scene_55_place.inc"
};

unsigned short scene_55_sound_bank_files[2] = {
#include "scene/list/scene_55_sound_bank_files.inc"
};

SceneListEntry scene_56_list[9] = {
#include "scene/list/scene_56_list.inc"
};

ScenePlace scene_56_place = {
#include "scene/list/scene_56_place.inc"
};

unsigned short scene_56_sound_bank_files[2] = {
#include "scene/list/scene_56_sound_bank_files.inc"
};

SceneListEntry scene_57_list[9] = {
#include "scene/list/scene_57_list.inc"
};

ScenePlace scene_57_place = {
#include "scene/list/scene_57_place.inc"
};

unsigned short scene_57_sound_bank_files[2] = {
#include "scene/list/scene_57_sound_bank_files.inc"
};

SceneListEntry scene_58_list[10] = {
#include "scene/list/scene_58_list.inc"
};

ScenePlace scene_58_place = {
#include "scene/list/scene_58_place.inc"
};

unsigned short scene_58_sound_bank_files[2] = {
#include "scene/list/scene_58_sound_bank_files.inc"
};

SceneListEntry scene_59_list[10] = {
#include "scene/list/scene_59_list.inc"
};

ScenePlace scene_59_place = {
#include "scene/list/scene_59_place.inc"
};

unsigned short scene_59_sound_bank_files[2] = {
#include "scene/list/scene_59_sound_bank_files.inc"
};

SceneListEntry scene_60_list[9] = {
#include "scene/list/scene_60_list.inc"
};

ScenePlace scene_60_place = {
#include "scene/list/scene_60_place.inc"
};

unsigned short scene_60_sound_bank_files[2] = {
#include "scene/list/scene_60_sound_bank_files.inc"
};

SceneListEntry scene_61_list[9] = {
#include "scene/list/scene_61_list.inc"
};

ScenePlace scene_61_place = {
#include "scene/list/scene_61_place.inc"
};

unsigned short scene_61_sound_bank_files[2] = {
#include "scene/list/scene_61_sound_bank_files.inc"
};

SceneListEntry scene_62_list[9] = {
#include "scene/list/scene_62_list.inc"
};

ScenePlace scene_62_place = {
#include "scene/list/scene_62_place.inc"
};

unsigned short scene_62_sound_bank_files[2] = {
#include "scene/list/scene_62_sound_bank_files.inc"
};

SceneListEntry scene_63_list[9] = {
#include "scene/list/scene_63_list.inc"
};

ScenePlace scene_63_place = {
#include "scene/list/scene_63_place.inc"
};

unsigned short scene_63_sound_bank_files[2] = {
#include "scene/list/scene_63_sound_bank_files.inc"
};

SceneListEntry scene_64_list[9] = {
#include "scene/list/scene_64_list.inc"
};

ScenePlace scene_64_place = {
#include "scene/list/scene_64_place.inc"
};

unsigned short scene_64_sound_bank_files[4] = {
#include "scene/list/scene_64_sound_bank_files.inc"
};

SceneListEntry scene_65_list[12] = {
#include "scene/list/scene_65_list.inc"
};

ScenePlace scene_65_place = {
#include "scene/list/scene_65_place.inc"
};

unsigned short scene_65_sound_bank_files[2] = {
#include "scene/list/scene_65_sound_bank_files.inc"
};

SceneListEntry scene_66_list[10] = {
#include "scene/list/scene_66_list.inc"
};

ScenePlace scene_66_place = {
#include "scene/list/scene_66_place.inc"
};

unsigned short scene_66_sound_bank_files[2] = {
#include "scene/list/scene_66_sound_bank_files.inc"
};

SceneListEntry scene_67_list[10] = {
#include "scene/list/scene_67_list.inc"
};

ScenePlace scene_67_place = {
#include "scene/list/scene_67_place.inc"
};

unsigned short scene_67_sound_bank_files[2] = {
#include "scene/list/scene_67_sound_bank_files.inc"
};

SceneListEntry scene_68_list[8] = {
#include "scene/list/scene_68_list.inc"
};

ScenePlace scene_68_place = {
#include "scene/list/scene_68_place.inc"
};

unsigned short scene_68_sound_bank_files[2] = {
#include "scene/list/scene_68_sound_bank_files.inc"
};

SceneListEntry scene_69_list[8] = {
#include "scene/list/scene_69_list.inc"
};

ScenePlace scene_69_place = {
#include "scene/list/scene_69_place.inc"
};

unsigned short scene_69_sound_bank_files[2] = {
#include "scene/list/scene_69_sound_bank_files.inc"
};

SceneListEntry scene_70_list[8] = {
#include "scene/list/scene_70_list.inc"
};

ScenePlace scene_70_place = {
#include "scene/list/scene_70_place.inc"
};

unsigned short scene_70_sound_bank_files[2] = {
#include "scene/list/scene_70_sound_bank_files.inc"
};

SceneListEntry scene_71_list[8] = {
#include "scene/list/scene_71_list.inc"
};

ScenePlace scene_71_place = {
#include "scene/list/scene_71_place.inc"
};

unsigned short scene_71_sound_bank_files[2] = {
#include "scene/list/scene_71_sound_bank_files.inc"
};

SceneListEntry scene_72_list[8] = {
#include "scene/list/scene_72_list.inc"
};

ScenePlace scene_72_place = {
#include "scene/list/scene_72_place.inc"
};

unsigned short scene_72_sound_bank_files[2] = {
#include "scene/list/scene_72_sound_bank_files.inc"
};

SceneListEntry scene_73_list[9] = {
#include "scene/list/scene_73_list.inc"
};

ScenePlace scene_73_place = {
#include "scene/list/scene_73_place.inc"
};

unsigned short scene_73_sound_bank_files[2] = {
#include "scene/list/scene_73_sound_bank_files.inc"
};

SceneListEntry scene_74_list[8] = {
#include "scene/list/scene_74_list.inc"
};

ScenePlace scene_74_place = {
#include "scene/list/scene_74_place.inc"
};

unsigned short scene_74_sound_bank_files[2] = {
#include "scene/list/scene_74_sound_bank_files.inc"
};

SceneListEntry scene_75_list[10] = {
#include "scene/list/scene_75_list.inc"
};

ScenePlace scene_75_place = {
#include "scene/list/scene_75_place.inc"
};

unsigned short scene_75_sound_bank_files[2] = {
#include "scene/list/scene_75_sound_bank_files.inc"
};

SceneListEntry scene_76_list[9] = {
#include "scene/list/scene_76_list.inc"
};

ScenePlace scene_76_place = {
#include "scene/list/scene_76_place.inc"
};

unsigned short scene_76_sound_bank_files[4] = {
#include "scene/list/scene_76_sound_bank_files.inc"
};

SceneListEntry scene_77_list[12] = {
#include "scene/list/scene_77_list.inc"
};

ScenePlace scene_77_place = {
#include "scene/list/scene_77_place.inc"
};

unsigned short scene_77_sound_bank_files[2] = {
#include "scene/list/scene_77_sound_bank_files.inc"
};

SceneListEntry scene_78_list[10] = {
#include "scene/list/scene_78_list.inc"
};

ScenePlace scene_78_place = {
#include "scene/list/scene_78_place.inc"
};

unsigned short scene_78_sound_bank_files[4] = {
#include "scene/list/scene_78_sound_bank_files.inc"
};

SceneListEntry scene_79_list[11] = {
#include "scene/list/scene_79_list.inc"
};

ScenePlace scene_79_place = {
#include "scene/list/scene_79_place.inc"
};

unsigned short scene_79_sound_bank_files[4] = {
#include "scene/list/scene_79_sound_bank_files.inc"
};

SceneListEntry scene_80_list[11] = {
#include "scene/list/scene_80_list.inc"
};

ScenePlace scene_80_place = {
#include "scene/list/scene_80_place.inc"
};

unsigned short scene_80_sound_bank_files[4] = {
#include "scene/list/scene_80_sound_bank_files.inc"
};

SceneListEntry scene_81_list[11] = {
#include "scene/list/scene_81_list.inc"
};

ScenePlace scene_81_place = {
#include "scene/list/scene_81_place.inc"
};

unsigned short scene_81_sound_bank_files[4] = {
#include "scene/list/scene_81_sound_bank_files.inc"
};

SceneListEntry scene_82_list[11] = {
#include "scene/list/scene_82_list.inc"
};

ScenePlace scene_82_place = {
#include "scene/list/scene_82_place.inc"
};

unsigned short scene_82_sound_bank_files[2] = {
#include "scene/list/scene_82_sound_bank_files.inc"
};

SceneListEntry scene_83_list[10] = {
#include "scene/list/scene_83_list.inc"
};

ScenePlace scene_83_place = {
#include "scene/list/scene_83_place.inc"
};

unsigned short scene_83_sound_bank_files[2] = {
#include "scene/list/scene_83_sound_bank_files.inc"
};

SceneListEntry scene_84_list[8] = {
#include "scene/list/scene_84_list.inc"
};

ScenePlace scene_84_place = {
#include "scene/list/scene_84_place.inc"
};

unsigned short scene_84_sound_bank_files[4] = {
#include "scene/list/scene_84_sound_bank_files.inc"
};

SceneListEntry scene_85_list[10] = {
#include "scene/list/scene_85_list.inc"
};

ScenePlace scene_85_place = {
#include "scene/list/scene_85_place.inc"
};

unsigned short scene_85_sound_bank_files[4] = {
#include "scene/list/scene_85_sound_bank_files.inc"
};

SceneListEntry scene_86_list[10] = {
#include "scene/list/scene_86_list.inc"
};

ScenePlace scene_86_place = {
#include "scene/list/scene_86_place.inc"
};

unsigned short scene_86_sound_bank_files[4] = {
#include "scene/list/scene_86_sound_bank_files.inc"
};

SceneListEntry scene_87_list[10] = {
#include "scene/list/scene_87_list.inc"
};

ScenePlace scene_87_place = {
#include "scene/list/scene_87_place.inc"
};

unsigned short scene_87_sound_bank_files[2] = {
#include "scene/list/scene_87_sound_bank_files.inc"
};

SceneListEntry scene_88_list[8] = {
#include "scene/list/scene_88_list.inc"
};

ScenePlace scene_88_place = {
#include "scene/list/scene_88_place.inc"
};

unsigned short scene_88_sound_bank_files[4] = {
#include "scene/list/scene_88_sound_bank_files.inc"
};

SceneListEntry scene_89_list[8] = {
#include "scene/list/scene_89_list.inc"
};

ScenePlace scene_89_place = {
#include "scene/list/scene_89_place.inc"
};

unsigned short scene_89_sound_bank_files[4] = {
#include "scene/list/scene_89_sound_bank_files.inc"
};

SceneListEntry scene_90_list[8] = {
#include "scene/list/scene_90_list.inc"
};

ScenePlace scene_90_place = {
#include "scene/list/scene_90_place.inc"
};

unsigned short scene_90_sound_bank_files[4] = {
#include "scene/list/scene_90_sound_bank_files.inc"
};

SceneListEntry scene_91_list[10] = {
#include "scene/list/scene_91_list.inc"
};

ScenePlace scene_91_place = {
#include "scene/list/scene_91_place.inc"
};

unsigned short scene_91_sound_bank_files[2] = {
#include "scene/list/scene_91_sound_bank_files.inc"
};

SceneListEntry scene_92_list[8] = {
#include "scene/list/scene_92_list.inc"
};

ScenePlace scene_92_place = {
#include "scene/list/scene_92_place.inc"
};

unsigned short scene_92_sound_bank_files[4] = {
#include "scene/list/scene_92_sound_bank_files.inc"
};

SceneListEntry scene_93_list[8] = {
#include "scene/list/scene_93_list.inc"
};

ScenePlace scene_93_place = {
#include "scene/list/scene_93_place.inc"
};

unsigned short scene_93_sound_bank_files[2] = {
#include "scene/list/scene_93_sound_bank_files.inc"
};

SceneListEntry scene_94_list[8] = {
#include "scene/list/scene_94_list.inc"
};

ScenePlace scene_94_place = {
#include "scene/list/scene_94_place.inc"
};

unsigned short scene_94_sound_bank_files[4] = {
#include "scene/list/scene_94_sound_bank_files.inc"
};

SceneListEntry scene_95_list[11] = {
#include "scene/list/scene_95_list.inc"
};

ScenePlace scene_95_place = {
#include "scene/list/scene_95_place.inc"
};

unsigned short scene_95_sound_bank_files[2] = {
#include "scene/list/scene_95_sound_bank_files.inc"
};

SceneListEntry scene_96_list[7] = {
#include "scene/list/scene_96_list.inc"
};

ScenePlace scene_96_place = {
#include "scene/list/scene_96_place.inc"
};

unsigned short scene_96_sound_bank_files[2] = {
#include "scene/list/scene_96_sound_bank_files.inc"
};

SceneListEntry scene_97_list[8] = {
#include "scene/list/scene_97_list.inc"
};

ScenePlace scene_97_place = {
#include "scene/list/scene_97_place.inc"
};

unsigned short scene_97_sound_bank_files[2] = {
#include "scene/list/scene_97_sound_bank_files.inc"
};

SceneListEntry scene_98_list[12] = {
#include "scene/list/scene_98_list.inc"
};

ScenePlace scene_98_place = {
#include "scene/list/scene_98_place.inc"
};

unsigned short scene_98_sound_bank_files[2] = {
#include "scene/list/scene_98_sound_bank_files.inc"
};

SceneListEntry scene_99_list[9] = {
#include "scene/list/scene_99_list.inc"
};

ScenePlace scene_99_place = {
#include "scene/list/scene_99_place.inc"
};

unsigned short scene_99_sound_bank_files[2] = {
#include "scene/list/scene_99_sound_bank_files.inc"
};

SceneListEntry scene_100_list[11] = {
#include "scene/list/scene_100_list.inc"
};

ScenePlace scene_100_place = {
#include "scene/list/scene_100_place.inc"
};

unsigned short scene_100_sound_bank_files[4] = {
#include "scene/list/scene_100_sound_bank_files.inc"
};

SceneListEntry scene_101_list[12] = {
#include "scene/list/scene_101_list.inc"
};

ScenePlace scene_101_place = {
#include "scene/list/scene_101_place.inc"
};

unsigned short scene_101_sound_bank_files[2] = {
#include "scene/list/scene_101_sound_bank_files.inc"
};

SceneListEntry scene_102_list[8] = {
#include "scene/list/scene_102_list.inc"
};

ScenePlace scene_102_place = {
#include "scene/list/scene_102_place.inc"
};

unsigned short scene_102_sound_bank_files[2] = {
#include "scene/list/scene_102_sound_bank_files.inc"
};

SceneListEntry scene_103_list[8] = {
#include "scene/list/scene_103_list.inc"
};

ScenePlace scene_103_place = {
#include "scene/list/scene_103_place.inc"
};

unsigned short scene_103_sound_bank_files[2] = {
#include "scene/list/scene_103_sound_bank_files.inc"
};

SceneListEntry scene_104_list[9] = {
#include "scene/list/scene_104_list.inc"
};

ScenePlace scene_104_place = {
#include "scene/list/scene_104_place.inc"
};

unsigned short scene_104_sound_bank_files[2] = {
#include "scene/list/scene_104_sound_bank_files.inc"
};

SceneListEntry scene_105_list[10] = {
#include "scene/list/scene_105_list.inc"
};

ScenePlace scene_105_place = {
#include "scene/list/scene_105_place.inc"
};

unsigned short scene_105_sound_bank_files[2] = {
#include "scene/list/scene_105_sound_bank_files.inc"
};

SceneListEntry scene_106_list[9] = {
#include "scene/list/scene_106_list.inc"
};

ScenePlace scene_106_place = {
#include "scene/list/scene_106_place.inc"
};

unsigned short scene_106_sound_bank_files[4] = {
#include "scene/list/scene_106_sound_bank_files.inc"
};

SceneListEntry scene_107_list[17] = {
#include "scene/list/scene_107_list.inc"
};

ScenePlace scene_107_place = {
#include "scene/list/scene_107_place.inc"
};

unsigned short scene_107_sound_bank_files[2] = {
#include "scene/list/scene_107_sound_bank_files.inc"
};

SceneListEntry scene_108_list[14] = {
#include "scene/list/scene_108_list.inc"
};

ScenePlace scene_108_place = {
#include "scene/list/scene_108_place.inc"
};

unsigned short scene_108_sound_bank_files[2] = {
#include "scene/list/scene_108_sound_bank_files.inc"
};

SceneListEntry scene_109_list[10] = {
#include "scene/list/scene_109_list.inc"
};

ScenePlace scene_109_place = {
#include "scene/list/scene_109_place.inc"
};

unsigned short scene_109_sound_bank_files[2] = {
#include "scene/list/scene_109_sound_bank_files.inc"
};

SceneListEntry scene_110_list[11] = {
#include "scene/list/scene_110_list.inc"
};

ScenePlace scene_110_place = {
#include "scene/list/scene_110_place.inc"
};

unsigned short scene_110_sound_bank_files[2] = {
#include "scene/list/scene_110_sound_bank_files.inc"
};

ScenePlace scene_111_place = {
#include "scene/list/scene_111_place.inc"
};

SceneListEntry scene_111_list[10] = {
#include "scene/list/scene_111_list.inc"
};

unsigned short scene_111_sound_bank_files[2] = {
#include "scene/list/scene_111_sound_bank_files.inc"
};

SceneListEntry scene_112_list[10] = {
#include "scene/list/scene_112_list.inc"
};

ScenePlace scene_112_place = {
#include "scene/list/scene_112_place.inc"
};

unsigned short scene_112_sound_bank_files[2] = {
#include "scene/list/scene_112_sound_bank_files.inc"
};

SceneListEntry scene_113_list[8] = {
#include "scene/list/scene_113_list.inc"
};

ScenePlace scene_113_place = {
#include "scene/list/scene_113_place.inc"
};

unsigned short scene_113_sound_bank_files[2] = {
#include "scene/list/scene_113_sound_bank_files.inc"
};

SceneListEntry scene_114_list[9] = {
#include "scene/list/scene_114_list.inc"
};

ScenePlace scene_114_place = {
#include "scene/list/scene_114_place.inc"
};

unsigned short scene_114_sound_bank_files[2] = {
#include "scene/list/scene_114_sound_bank_files.inc"
};

SceneListEntry scene_115_list[5] = {
#include "scene/list/scene_115_list.inc"
};

ScenePlace scene_115_place = {
#include "scene/list/scene_115_place.inc"
};

unsigned short scene_115_sound_bank_files[2] = {
#include "scene/list/scene_115_sound_bank_files.inc"
};

SceneListEntry scene_116_list[5] = {
#include "scene/list/scene_116_list.inc"
};

ScenePlace scene_116_place = {
#include "scene/list/scene_116_place.inc"
};

unsigned short scene_116_sound_bank_files[2] = {
#include "scene/list/scene_116_sound_bank_files.inc"
};

SceneListEntry scene_117_list[10] = {
#include "scene/list/scene_117_list.inc"
};

ScenePlace scene_117_place = {
#include "scene/list/scene_117_place.inc"
};

unsigned short scene_117_sound_bank_files[2] = {
#include "scene/list/scene_117_sound_bank_files.inc"
};

SceneListEntry scene_118_list[13] = {
#include "scene/list/scene_118_list.inc"
};

ScenePlace scene_118_place = {
#include "scene/list/scene_118_place.inc"
};

unsigned short scene_118_sound_bank_files[2] = {
#include "scene/list/scene_118_sound_bank_files.inc"
};

SceneListEntry scene_119_list[9] = {
#include "scene/list/scene_119_list.inc"
};

ScenePlace scene_119_place = {
#include "scene/list/scene_119_place.inc"
};

unsigned short scene_119_sound_bank_files[2] = {
#include "scene/list/scene_119_sound_bank_files.inc"
};

SceneListEntry scene_120_list[6] = {
#include "scene/list/scene_120_list.inc"
};

ScenePlace scene_120_place = {
#include "scene/list/scene_120_place.inc"
};

unsigned short scene_120_sound_bank_files[4] = {
#include "scene/list/scene_120_sound_bank_files.inc"
};

SceneListEntry scene_121_list[14] = {
#include "scene/list/scene_121_list.inc"
};

ScenePlace scene_121_place = {
#include "scene/list/scene_121_place.inc"
};

unsigned short scene_121_sound_bank_files[4] = {
#include "scene/list/scene_121_sound_bank_files.inc"
};

SceneListEntry scene_122_list[14] = {
#include "scene/list/scene_122_list.inc"
};

ScenePlace scene_122_place = {
#include "scene/list/scene_122_place.inc"
};

unsigned short scene_122_sound_bank_files[2] = {
#include "scene/list/scene_122_sound_bank_files.inc"
};

SceneListEntry scene_123_list[10] = {
#include "scene/list/scene_123_list.inc"
};

ScenePlace scene_123_place = {
#include "scene/list/scene_123_place.inc"
};

unsigned short scene_123_sound_bank_files[2] = {
#include "scene/list/scene_123_sound_bank_files.inc"
};

SceneListEntry scene_124_list[12] = {
#include "scene/list/scene_124_list.inc"
};

ScenePlace scene_124_place = {
#include "scene/list/scene_124_place.inc"
};

unsigned short scene_124_sound_bank_files[2] = {
#include "scene/list/scene_124_sound_bank_files.inc"
};

SceneListEntry scene_125_list[14] = {
#include "scene/list/scene_125_list.inc"
};

ScenePlace scene_125_place = {
#include "scene/list/scene_125_place.inc"
};

unsigned short scene_125_sound_bank_files[4] = {
#include "scene/list/scene_125_sound_bank_files.inc"
};

SceneListEntry scene_126_list[14] = {
#include "scene/list/scene_126_list.inc"
};

ScenePlace scene_126_place = {
#include "scene/list/scene_126_place.inc"
};

unsigned short scene_126_sound_bank_files[2] = {
#include "scene/list/scene_126_sound_bank_files.inc"
};

SceneListEntry scene_127_list[10] = {
#include "scene/list/scene_127_list.inc"
};

ScenePlace scene_127_place = {
#include "scene/list/scene_127_place.inc"
};

unsigned short scene_127_sound_bank_files[2] = {
#include "scene/list/scene_127_sound_bank_files.inc"
};

SceneListEntry scene_128_list[20] = {
#include "scene/list/scene_128_list.inc"
};

ScenePlace scene_128_place = {
#include "scene/list/scene_128_place.inc"
};

unsigned short scene_128_sound_bank_files[2] = {
#include "scene/list/scene_128_sound_bank_files.inc"
};

SceneListEntry scene_129_list[13] = {
#include "scene/list/scene_129_list.inc"
};

ScenePlace scene_129_place = {
#include "scene/list/scene_129_place.inc"
};

unsigned short scene_129_sound_bank_files[2] = {
#include "scene/list/scene_129_sound_bank_files.inc"
};

SceneListEntry scene_130_list[14] = {
#include "scene/list/scene_130_list.inc"
};

ScenePlace scene_130_place = {
#include "scene/list/scene_130_place.inc"
};

unsigned short scene_130_sound_bank_files[4] = {
#include "scene/list/scene_130_sound_bank_files.inc"
};

SceneListEntry scene_131_list[16] = {
#include "scene/list/scene_131_list.inc"
};

ScenePlace scene_131_place = {
#include "scene/list/scene_131_place.inc"
};

unsigned short scene_131_sound_bank_files[2] = {
#include "scene/list/scene_131_sound_bank_files.inc"
};

SceneListEntry scene_132_list[19] = {
#include "scene/list/scene_132_list.inc"
};

ScenePlace scene_132_place = {
#include "scene/list/scene_132_place.inc"
};

unsigned short scene_132_sound_bank_files[4] = {
#include "scene/list/scene_132_sound_bank_files.inc"
};

SceneListEntry scene_133_list[19] = {
#include "scene/list/scene_133_list.inc"
};

ScenePlace scene_133_place = {
#include "scene/list/scene_133_place.inc"
};

unsigned short scene_133_sound_bank_files[4] = {
#include "scene/list/scene_133_sound_bank_files.inc"
};

SceneListEntry scene_134_list[18] = {
#include "scene/list/scene_134_list.inc"
};

ScenePlace scene_134_place = {
#include "scene/list/scene_134_place.inc"
};

unsigned short scene_134_sound_bank_files[4] = {
#include "scene/list/scene_134_sound_bank_files.inc"
};

SceneListEntry scene_135_list[21] = {
#include "scene/list/scene_135_list.inc"
};

ScenePlace scene_135_place = {
#include "scene/list/scene_135_place.inc"
};

unsigned short scene_135_sound_bank_files[2] = {
#include "scene/list/scene_135_sound_bank_files.inc"
};

SceneListEntry scene_136_list[12] = {
#include "scene/list/scene_136_list.inc"
};

ScenePlace scene_136_place = {
#include "scene/list/scene_136_place.inc"
};

unsigned short scene_136_sound_bank_files[2] = {
#include "scene/list/scene_136_sound_bank_files.inc"
};

SceneListEntry scene_137_list[9] = {
#include "scene/list/scene_137_list.inc"
};

ScenePlace scene_137_place = {
#include "scene/list/scene_137_place.inc"
};

unsigned short scene_137_sound_bank_files[2] = {
#include "scene/list/scene_137_sound_bank_files.inc"
};

SceneListEntry scene_138_list[11] = {
#include "scene/list/scene_138_list.inc"
};

ScenePlace scene_138_place = {
#include "scene/list/scene_138_place.inc"
};

unsigned short scene_138_sound_bank_files[4] = {
#include "scene/list/scene_138_sound_bank_files.inc"
};

SceneListEntry *scene_lists[SCENE_LISTS] = {
#include "scene/list/scene_lists.inc"
};

ScenePlace *scene_places[SCENE_LISTS] = {
#include "scene/list/scene_places.inc"
};

unsigned short *scene_sound_bank_files[SCENE_LISTS] = {
#include "scene/list/scene_sound_bank_files.inc"
};

// texts that tell the player of an item picked up. nothing reads them
const char *pickup_notices[10] = {
    0,
    PICKUP_NOTICE_1_TEXT,
    0,
    0,
    PICKUP_NOTICE_4_TEXT,
    PICKUP_NOTICE_5_TEXT,
    0,
    0,
    PICKUP_NOTICE_8_TEXT,
    PICKUP_NOTICE_9_TEXT,
};

short scene_state;

unsigned short scene_index;

unsigned short scene_sound_bank_file;

void scene_play(unsigned short index)
{
    if (scene_count <= index) {
        return;
    }
    scene_index = index;
    scene_state = SCENE_STARTING;
    task_start(SCENE_TASK, scene_task);
}

int scene_is_playing(void)
{
    int result = 1;
    if (scene_state != SCENE_STARTING && scene_state != SCENE_RUNNING &&
        scene_state != SCENE_WAITING) {
        result = 0;
    }
    return result;
}

void scene_close(void)
{
    read_queue_cancel();
    scene_state = SCENE_IDLE;
    if (scene_current != SCENE_NONE || scene_index != SCENE_NONE) {
        screen_effects_clear();
        text_boxes_reset();
        sprite_animations_reset();
        scene_end();
    }
    task_end(SCENE_TASK);
}

void load_list_add_scene_units(int scene)
{
    if (scene_count <= scene) {
        return;
    }
    // @hack spelling: SCENE_LOAD_ITEM_KEY is tested before SCENE_LOAD_END and
    // entry advances at the end of the loop body, though a for loop can end at
    // SCENE_LOAD_END
    const SceneListEntry *entry = scene_lists[scene];
    for (;;) {
        if (entry->kind == SCENE_LOAD_ITEM_KEY) {
            // @hack type: cast item_inventory_list_inline's char result to
            // unsigned char for the switch
            switch ((unsigned char)item_inventory_list_inline(entry->value)) {
            case INVENTORY_LIST_SLOT_0:
                player_items_pending[0] = entry->value;
                break;
            case INVENTORY_LIST_SLOT_1:
                player_items_pending[1] = entry->value;
                break;
            case INVENTORY_LIST_SLOT_2:
                player_items_pending[2] = entry->value;
                break;
            }
        } else if (entry->kind == SCENE_LOAD_END) {
            break;
        }
        entry++;
    }
    player_item_files_reload(player_items_pending);
    // @hack spelling: the three kinds that load_list_add_scene_files adds
    // are tested ahead of SCENE_LOAD_END, though the loop condition can test
    // for the end
    for (entry = scene_lists[scene];; entry++) {
        if (entry->kind == SCENE_LOAD_SCRIPT ||
            entry->kind == SCENE_LOAD_CAMERA_PATHS ||
            entry->kind == SCENE_LOAD_SOUND_BANK) {
            continue;
        }
        if (entry->kind == SCENE_LOAD_END) {
            return;
        }
        // @hack spelling: this switch duplicates scene_list_entry_add,
        // including the calls to load_list_add_stage_row,
        // load_list_add_stage_row_at and load_list_add
        switch (entry->kind) {
        case SCENE_LOAD_CHARACTER:
            file_list_add_kind_row(
                &load_list, UNIT_CHARACTER,
                unit_kind_remap(UNIT_CHARACTER, entry->value), entry->number);
            break;
        case SCENE_LOAD_OBJECT:
            file_list_add_kind_row(&load_list, UNIT_OBJECT,
                                   unit_kind_remap(UNIT_OBJECT, entry->value),
                                   entry->number);
            break;
        case SCENE_LOAD_ITEM:
        case SCENE_LOAD_ITEM_KEY:
            file_list_add_kind_row(&load_list, UNIT_ITEM,
                                   unit_kind_remap(UNIT_ITEM, entry->value),
                                   entry->number);
            break;
        case SCENE_LOAD_STAGE: {
            int trail = stage_row_trail(entry->value);
            // @hack redundant: ROW_CHOSEN calls load_list_add_stage_row, though
            // load_list_add_stage_row_at with entry->number covers it
            if (entry->number == ROW_CHOSEN) {
                load_list_add_stage_row(entry->value, trail);
            } else {
                load_list_add_stage_row_at(entry->value, trail, entry->number);
            }
            break;
        }
        case SCENE_LOAD_SCRIPT:
        case SCENE_LOAD_FILE:
        case SCENE_LOAD_CAMERA_PATHS:
        case SCENE_LOAD_SOUND_BANK:
            load_list_add(entry->value);
            break;
        }
    }
}

void load_list_add_scene_files(int scene)
{
    if (scene_count <= scene) {
        return;
    }
    // @hack spelling: the loop tests SCENE_LOAD_SCRIPT, SCENE_LOAD_CAMERA_PATHS
    // and SCENE_LOAD_SOUND_BANK before SCENE_LOAD_END. the end test can be the
    // loop condition
    for (const SceneListEntry *entry = scene_lists[scene];; entry++) {
        if (entry->kind == SCENE_LOAD_SCRIPT ||
            entry->kind == SCENE_LOAD_CAMERA_PATHS ||
            entry->kind == SCENE_LOAD_SOUND_BANK) {
            scene_list_entry_add(entry);
        } else if (entry->kind == SCENE_LOAD_END) {
            return;
        }
    }
}

void scene_place_get(int scene, unsigned short *map, unsigned short *stage,
                     unsigned char *with_characters,
                     unsigned char *with_objects, unsigned char *with_items,
                     unsigned char *unused, int *reserve)
{
    if (scene_count <= scene) {
        return;
    }
    const ScenePlace *place = scene_places[scene];
    if (place->map != SCENE_PLACE_NONE) {
        *map = place->map;
        *stage = place->stage;
        *with_characters = place->with_characters;
        *with_objects = place->with_objects;
        *with_items = place->with_items;
        *unused = place->unused;
        *reserve = place->reserve;
    } else {
        *map = MAP_NONE;
        *stage = STAGE_ID_NONE;
        *with_characters = 0;
        *with_objects = 0;
        *with_items = 0;
        *unused = 0;
        *reserve = 0;
    }
}

unsigned short scene_script_file(int scene)
{
    unsigned short file = FILE_KEY_NONE;
    if (scene_count > scene) {
        // @hack spelling: a SCENE_LOAD_SCRIPT match sets file and breaks, ahead
        // of the SCENE_LOAD_END test. a loop that ends at SCENE_LOAD_END can
        // return the file from inside
        for (const SceneListEntry *entry = scene_lists[scene];; entry++) {
            if (entry->kind == SCENE_LOAD_SCRIPT) {
                file = entry->value;
                break;
            }
            if (entry->kind == SCENE_LOAD_END) {
                break;
            }
        }
    }
    return file;
}

SoundBank *scene_sound_bank(void)
{
    // @hack type: file is an unsigned int, not the unsigned short that the
    // entry and scene_sound_bank_file hold
    unsigned int file;
#ifdef NGB_ARM64
    file = FILE_KEY_NONE;
#endif
    if (scene_sound_bank_file != FILE_KEY_NONE) {
        file = scene_sound_bank_file;
    } else {
        // @hack spelling: the SCENE_LOAD_SOUND_BANK check comes before the
        // SCENE_LOAD_END test. the loop condition can stop at SCENE_LOAD_END
        for (const SceneListEntry *entry = scene_lists[scene_index];; entry++) {
            if (entry->kind == SCENE_LOAD_SOUND_BANK) {
                file = entry->value;
                break;
            }
            if (entry->kind == SCENE_LOAD_END) {
                break;
            }
        }
    }
    FileAddress start;
    FileAddress end;
#ifdef NGB_ARM64
    // the xbox takes whatever its stack holds. there is no bank to give
    if (file == FILE_KEY_NONE) {
        fprintf(stderr, "scene %d lists no sound bank\n", scene_index);
        abort();
    }
#endif
    // @bug uninitialized: without SCENE_LOAD_SOUND_BANK, file is undefined.
    // if it happens to equal FILE_KEY_NONE, start is uninitialized too
    file_range_kept(file, &start, &end);
    return (SoundBank *)start;
}
