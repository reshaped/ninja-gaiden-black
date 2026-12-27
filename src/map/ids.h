// map names follow the game's own list
#ifndef MAP_IDS_H
#define MAP_IDS_H

// sparse IDs from map_names. gaps belong to maps without named references
enum MapId {
    MAP_YASIKI_00 = 0x0,
    MAP_SSATO_00 = 0x1,
    MAP_SSATO_02 = 0x2,
    MAP_ZEPPELIN_01 = 0x3,
    MAP_TAILON_A_01 = 0x4,
    MAP_TAILON_A_03 = 0x5,
    MAP_TAILON_A_04 = 0x6,
    MAP_TAILON_B_01 = 0x7,
    MAP_TAILON_B_02 = 0x8,
    MAP_TAILON_B_03 = 0x9,
    MAP_TAILON_B_04 = 0xa,
    MAP_CHURCH_01 = 0xb,
    MAP_CHURCH_02 = 0xc,
    MAP_CHURCH_03 = 0xd,
    MAP_STADIUM = 0xe,
    MAP_TOMB_01 = 0xf,
    MAP_TOMB_02 = 0x10,
    MAP_TOMB_11 = 0x11,
    MAP_TOMB_12 = 0x12,
    MAP_RAIL_11 = 0x13,
    MAP_SUIRO_00 = 0x14,
    MAP_BOFF_01 = 0x15,
    MAP_HORI = 0x16,
    MAP_ISLAND_01 = 0x17,
    MAP_CAVE = 0x18,
    MAP_JIGOKU = 0x19,
    MAP_CORE_01 = 0x1a,
    MAP_MAKAI = 0x1b,
    MAP_MEIKAI = 0x1c,
    MAP_CHIJO = 0x1d,
    MAP_KOTEI = 0x3d,
    MAP_MAKAI_01 = 0x3e,
    MAP_MAKAI_11 = 0x3f,
    MAP_VS_MURAI = 0x40,
    MAP_VS_KIBAMUSYA = 0x41,
    MAP_VS_KIBAMUSYA_LEADER = 0x42,
    MAP_VS_DAINAMO = 0x43,
    MAP_VS_KASEKI_KYOURYU = 0x45,
    MAP_VS_ARUMA = 0x47,
    MAP_VS_TANK = 0x48,
    MAP_VS_HELI = 0x49,
    MAP_VS_UNAGI = 0x4a,
    MAP_VS_YOKURYUU = 0x4c,
    MAP_VS_DOKU = 0x4d,
    MAP_VS_YOTUN_FURAU = 0x4e,
    MAP_VS_FIRE_UNAGI = 0x4f,
    MAP_VS_SMOUGON = 0x50,
    MAP_VS_SUPER_ARUMA = 0x51,
    MAP_VS_HOLY_EMPEROR = 0x56,
    MAP_VS_SUPER_MURAI = 0x57,
    MAP_TOMB_03 = 0x5a,
    MAP_VS_HOLY_EMPEROR_2ND = 0x5b,
    MAP_TAILON_A_05 = 0x62,
    MAP_TAILON_B_05 = 0x63,
    MAP_CHURCH_04 = 0x64,
    MAP_LIVE_STORY_00 = 0x65,
    MAP_LIVE_STORY_01 = 0x66,
    MAP_LIVE_STORY_02 = 0x67,
    MAP_LIVE_STORY_03 = 0x68,
    MAP_MISSION_00 = 0x69,
    MAP_MISSION_14 = 0x77,
    MAP_MISSION_15 = 0x78,
    MAP_MISSION_32 = 0x89,
    MAP_MISSION_36 = 0x8d,
    MAP_MISSION_51 = 0x9b,
    MAP_MISSION_56 = 0xa0,
    MAP_MISSION_59 = 0xa3,
    MAP_ADVERTISE_01 = 0xa9,
    MAP_MISSION_67 = 0xb9,
    MAP_ITEM_01_1 = 0xc1,
    MAP_IDS = 0xf5
};

// @hack type: adding these IDs to MapId changes the generated code for
// trail_haze_queue
#define MAP_VS_HYDRABUCCUS_1 0x44
#define MAP_VS_HYDRABUCCUS_2 0x46
#define MAP_VS_UNAGI_X_2 0x4b
#define MAP_VS_DOHKUS_SPIRIT 0x52
#define MAP_VS_MARUBASU_1 0x53
#define MAP_VS_MARUBASU_2 0x54
#define MAP_VS_MARUBASU_3 0x55
#define MAP_YASIKI_01_RTM 0x5c
#define MAP_YASIKI_02_RTM 0x5d
#define MAP_VS_HELI_IN_TAYLON 0x61

#endif
