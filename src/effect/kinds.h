// the kinds of effect, which particles, requests and trails take too
#ifndef EFFECT_KINDS_H
#define EFFECT_KINDS_H

// @hack type: an enum here changes the code in unrelated functions

// draws nothing and lends its vectors to EFFECT_KAEN_BALL
#define EFFECT_EXTRA_VECTORS 0x2
#define EFFECT_SCATTERED_LIGHT 0x3
// a request: a flash and puffs, or a splash in water
#define EFFECT_ITEM_HIT 0x4
// never starts, because of a bug in EFFECT_TRACER's step
#define EFFECT_BULLET_HIT 0x5
#define EFFECT_BLOOD 0x6
#define EFFECT_MUZZLE_DRIFT 0x7
#define EFFECT_OVERHEAD_DRIFT 0x8
#define EFFECT_RISING_PUFFS 0x9
#define EFFECT_WATER_RING 0xa
#define EFFECT_SPLASH 0xb
// a particle, as a unit enters water slowly, wades or exits
#define EFFECT_SMALL_SPLASH 0xc
#define EFFECT_FORWARD_PAIR 0xd
// a particle, thrown up and out as some units are defeated
#define EFFECT_FLICKER_SPARKS 0xf
#define EFFECT_WATER_DROPS 0x11
#define EFFECT_RISING_DISTORTION 0x13
// on ITEM_KATANA and most other weapons
#define EFFECT_BLADE_TRAIL 0x15
// on ITEM_SYURI, ITEM_AY_KU and the like
#define EFFECT_RIBBON_TRAIL 0x16
// tints the whole screen and fades out over 16 steps
#define EFFECT_WHITE_FLASH 0x18
#define EFFECT_BOMB_BURST_REQUEST 0x19
// a request: the splashes, rings and wake of a unit in water
#define EFFECT_UNIT_IN_WATER 0x1a
// on CHAR_ARMY, CHAR_M_ARM, CHAR_TAN_K and CHAR_WHIP
#define EFFECT_LINE_TRAIL 0x1b
// a muzzle flash, for CHAR_ARMY and CHAR_M_ARM alone
#define EFFECT_GUNSHOT 0x1c
// also thrown off some struck units that have no blood
#define EFFECT_BLADE_SPARKS 0x1d
// keep the ribbon trail, and add copies on eligible shuriken
#define EFFECT_SYURI_TRAIL 0x1e
// effect_gunshot_emit can eject a casing, but gunshot requests start the muzzle
// flash without calling the emitter
#define EFFECT_SHELL_CASING 0x21
// a request: blood, sparks or debris, by unit and weapon
#define EFFECT_HIT 0x22
// EFFECT_HIT, for a blow of strength 3
#define EFFECT_STRONG_HIT 0x23
#define EFFECT_PARRY 0x24
// ACTION_FULL_PARRY_TURN and ACTION_FULL_PARRY_NO_TURN skip the size check
#define EFFECT_FULL_PARRY 0x25
// shares the Kage glow draw, skips the update
#define EFFECT_KAGE_GLOW_26 0x26
// on CHAR_KAGE, CHAR_KAGEX, CHAR_ARIO and CHAR_S_KAG
#define EFFECT_HAND_TRAIL 0x27
// on the same characters as EFFECT_HAND_TRAIL
#define EFFECT_OTHER_HAND_TRAIL 0x28
// on CHAR_KAGE alone, coloured by its tag
#define EFFECT_KAGE_GLOW 0x29
// a request: a landed blow that raises puffs, not blood
#define EFFECT_PUFF_HIT 0x2a
// its flash is half the size of EFFECT_PARRY's
#define EFFECT_SMALL_PARRY 0x2b
#define EFFECT_BLOOD_2C 0x2c
#define EFFECT_DECAL_2D 0x2d
#define EFFECT_PART_PUFF 0x2f
// puffs in a ring, thrown out from its centre
#define EFFECT_OUTWARD_PUFFS 0x30
#define EFFECT_SHORT_PART_PUFF 0x32
// a mesh that slides along the blade as it shrinks and fades
#define EFFECT_BLADE_GLINT 0x33
// on the first surface in its unit's path
#define EFFECT_WALL_BLOOD 0x34
// over CHAR_RYU or CHAR_UNAGI, with a flickering light
#define EFFECT_LIT_ARCS 0x35
#define EFFECT_BLOOD_36 0x36
#define EFFECT_DECAL_37 0x37
// a ring of puffs on the ground under CHAR_HELI
#define EFFECT_DOWNWASH 0x38
// a thrown ITEM_SYURI's mesh, repeated back along its path
#define EFFECT_SYURI_COPIES 0x39
// meshes and screen distortion, emitted by EFFECT_HELI
#define EFFECT_REAR_JETS 0x3a
#define EFFECT_STRETCH_FADE 0x3b
// over the whole screen for 100 steps, brightening
#define EFFECT_WHITE_FLICKER 0x3c
// thrown anew at every step until it is requested with on 0
#define EFFECT_LASTING_BLOOD 0x3d
// screen distortion with no meshes, emitted by EFFECT_HELI
#define EFFECT_FRONT_JETS 0x3e
// from the tail of an ITEM_EX_SYURI that has struck
#define EFFECT_FUSE_SPARKS 0x3f
// same emitter as EFFECT_MUZZLE_DRIFT
#define EFFECT_MUZZLE_DRIFT_40 0x40
#define EFFECT_GUN_BLAST 0x41
// fades a unit to 0.1 and textures its meshes with the frame
#define EFFECT_SKINNED_PASS 0x42
// with EFFECT_FUSE_SPARKS, from the same tail
#define EFFECT_FUSE_PUFFS 0x43
// at the point where CHAR_YOKU's beam ended 30 steps before
#define EFFECT_BEAM_BURST 0x44
// over a CHAR_RYU or CHAR_UNAGI that a strike shocks
#define EFFECT_SHOCK_ARCS 0x47
// on a sphere about its unit, with CHAR_UNAGI's sound
#define EFFECT_UNAGI_ARCS 0x48
// about the carrier of an ITEM_NINPO_00 or ITEM_KAEN_ item
#define EFFECT_FIRE_NINPO 0x49
#define EFFECT_KAEN_VARIANT 0x4a
// rising from points on a struck unit's parts
#define EFFECT_BODY_PUFFS 0x4b
// a particle that carries off meshes of a broken unit
#define EFFECT_BROKEN_PIECE 0x4c
// across the marks by which an item holds units
#define EFFECT_ITEM_ARCS 0x4d
// behind an arrow or an ITEM_SARW in flight
#define EFFECT_ARROW_STREAK 0x4e
#define EFFECT_ARROW_HIT 0x4f
// puffs from below one of its unit's parts
#define EFFECT_SURFACE_SPRAY 0x51
// water drops and a splash below one of its unit's parts
#define EFFECT_SURFACE_SPLASH 0x52
#define EFFECT_GROUND_BLOOD 0x53
// a hit of strength 4, with a hit stop and a shade flash
#define EFFECT_HEAVY_HIT 0x54
// zooms the screen overlay about its unit
#define EFFECT_OVERLAY_ON_UNIT 0x55
// only one runs at a time. its companion uses mesh 2
#define EFFECT_CARRIER_FLASH_1 0x56
// a flash or a distortion at a hit or a burst, by variant
#define EFFECT_IMPACT 0x58
// the screen's shade taken to preset 2 and back
#define EFFECT_SHADE_FLASH 0x59
#define EFFECT_OFFSET_PUFF_HIT 0x5a
// parry against a strike that would start EFFECT_OFFSET_PUFF_HIT
#define EFFECT_OFFSET_PARRY 0x5b
// a trail brightening the screen along the swing that hit
#define EFFECT_SLASH_HAZE 0x5c
#define EFFECT_LIT_BURST 0x5d
// armed by EFFECT_IMPACT_ARM_FLASH for the next hit
#define EFFECT_ARMED_FLASH 0x5e
// started by EFFECT_ITEM_HIT, unless the item lands in water
#define EFFECT_ITEM_HIT_FLASH 0x5f
// where a blow lands on CHAR_RYU or CHAR_E_RYU
#define EFFECT_RYU_HIT_FLASH 0x60
// a particle strip along a bullet's flight
#define EFFECT_TRACER 0x61
// lines thrown out from a point or drawn in to it, by pattern
#define EFFECT_STREAKS 0x62
// a hit stop: the game stands still for its steps
#define EFFECT_HOLD_EFFECTS 0x63
#define EFFECT_STATIC_LOOP 0x65
// on ITEM_STICK_00, and pulsing on ITEM_M_STICK
#define EFFECT_STICK_GLOW 0x66
#define EFFECT_CARRIER_FLASH_2 0x67
#define EFFECT_VELOCITY_ALIGNED 0x69
// CHAR_SOHEI's, held until its motion changes
#define EFFECT_SOHEI_TRAIL 0x6a
// draws a second EFFECT_GUN_BLAST, not its own four points
#define EFFECT_BLAST_SCATTER 0x6b
// particles thrown from the muzzle with EFFECT_GUN_BLAST
#define EFFECT_BLAST_SPARKS 0x6c
// a flare on CHAR_SOHEI, or meshes on its ITEM_SO_MAGIC
#define EFFECT_SOHEI_MAGIC 0x6d
// a trail alone, off both parts of a weapon like ITEM_NCHAK
#define EFFECT_BOTH_ENDS_TRAIL 0x70
// one of CHAR_SOHEI's own meshes, stood off its part 15
#define EFFECT_SOHEI_MESH 0x71
// starts round EFFECT_SOHEI_MESH's point, but is never drawn
#define EFFECT_SOHEI_SCATTER 0x72
// rings that bend the picture for 120 steps, a request alone
#define EFFECT_RIPPLE_LONG 0x74
// from CHAR_YOKU's part 2 to the point it is handed
#define EFFECT_YOKU_BEAM 0x76
// the beam saves its endpoint here at age two
#define EFFECT_YOKU_BEAM_POINT 0x77
// a particle alone, thrown with a gun's sparks
#define EFFECT_GUN_EMBER 0x78
// laid from the unit's part 11 to the ITEM_DA_RAIL
#define EFFECT_DA_RAIL 0x79
// stands at an ITEM_YT_ICE, or in an ITEM_YT_ICE2's wake
#define EFFECT_FURAU_ICE 0x7a
// CHAR_MARUB's ball, beam, flash, burst or pillar, by variant
#define EFFECT_MARUB 0x7c
// a particle alone, of EFFECT_MARUB_SHRINKING_BURST and EFFECT_MARUB_BURST
#define EFFECT_MARUB_PIECE 0x7d
// fades some struck characters to another coloring and back
#define EFFECT_HIT_RECOLOR 0x7e
// holds off a defeated character's removal while it runs
#define EFFECT_DEFEAT 0x7f
// the character selects whirl, flakes, pillar, ripple, puffs or dragon
#define EFFECT_CHARACTER_VARIANT 0x80
// a particle off an ITEM_SARW while the player is underwater
#define EFFECT_SARW_BUBBLE 0x82
// a whole list of particles, thrown up from the unit to fall
#define EFFECT_STRIP_BURST 0x85
// fades in, holds and fades out over a SOBJ_GL_WARP01
#define EFFECT_WARP 0x86
// particles close in on the player after the revive screen
#define EFFECT_REVIVE 0x87
// a request alone; with a unit, EFFECT_KASEK_DEBRIS starts too
#define EFFECT_PUFF_PAIR 0x88
// grows and fades in over an ITEM_KATANA or ITEM_E_KATA
#define EFFECT_KATANA_OVERLAY 0x89
// grows at the carrier's part 11, then follows the item
#define EFFECT_KAEN_BALL 0x8b
// takes EFFECT_BLOOD's place on some of the units struck
#define EFFECT_HIT_DEBRIS 0x8c
// falls from random parts of CHAR_KASEK and CHAR_KAS_F
#define EFFECT_KASEK_DEBRIS 0x8d
// a trail alone, drawn off CHAR_MARUB's part 2
#define EFFECT_SPRITE_TRAIL 0x8e
// of ITEM_BOMB, ITEM_EX_SYURI, ITEM_EX_SYU2 or ITEM_E_EX_SYU
#define EFFECT_BOMB_BURST 0x8f
// round CHAR_KAGE, CHAR_KAGEX, CHAR_S_KAG or CHAR_ARIO
#define EFFECT_KAGE_PUFFS 0x90
// from an ITEM_HAMMER's head or a CHAR_DINO's part 5
#define EFFECT_GROUND_IMPACT 0x91
// no mesh, only a leased PointLight that dims or pulses
#define EFFECT_POINT_LIGHT 0x92
// meshes and puffs in place of CHAR_S_DOK's part 0
#define EFFECT_S_DOK_AURA 0x93
// four meshes and intermittent puffs at CHAR_DOKU's part 1
#define EFFECT_DOKU_AURA 0x94
// particles only, in place of EFFECT_BLOOD on the DOK units
#define EFFECT_DOKU_HIT 0x95
// meshes that widen and fade about an ITEM_DA_STAMP
#define EFFECT_DA_STAMP 0x96
// a head and five fainter copies behind it, on an ITEM_ONIBI
#define EFFECT_ONIBI 0x98
// a mesh on an ITEM_KK_BONE, stretched along z from age 60
#define EFFECT_BONE_TAIL 0x99
// goes off at an ITEM_KK_BONE as its EFFECT_BONE_TAIL ends
#define EFFECT_BONE_BURST 0x9a
// of CHAR_ARUMA, CHAR_ARUB and CHAR_S_ARU, by their item
#define EFFECT_ARUMA 0x9b
// puffs and tumbling pieces, or a splash on water
#define EFFECT_GROUND_BURST 0x9c
// the carried weapon's own meshes, ended by the next motion
#define EFFECT_WEAPON_OVERLAY 0x9d
// round the player, for ITEM_HYOGA_1 to ITEM_HYOGA_3
#define EFFECT_HYOGA 0x9e
// stuck in a unit that an ITEM_HYOGA_ touched, then thrown off
#define EFFECT_HYOGA_PIECES 0x9f
#define EFFECT_PLAYER_BILLBOARDS 0xa0
// from the player to a unit EFFECT_SPARK hits, or the ground
#define EFFECT_SPARK_BOLT 0xa1
// round the player, for ITEM_SPARK_1 to ITEM_SPARK_3
#define EFFECT_SPARK 0xa2
#define EFFECT_PART_UPDRAFT 0xa4
// draws nothing: its start asks the fog for one flash
#define EFFECT_FOG_FLASH 0xa5
// for ITEM_KATANA, ITEM_SKATA, ITEM_SABER and ITEM_SSABE
#define EFFECT_KATANA_SWELL 0xa6
// also the particles that EFFECT_FU_SYURI and scene 15 throw
#define EFFECT_WEAPON_SPARKS 0xa7
// on ITEM_HAM, ITEM_HAMMER, ITEM_ZANBA, CHAR_HAMU, CHAR_ARIO
#define EFFECT_GLINT 0xa8
// only a trail: TRAIL_BANDS through the unit's own position
#define EFFECT_BAND_TRAIL 0xa9
// throws the player's blood off the unit, 20 steps in 40
#define EFFECT_PULSING_SPURT 0xaa
// for ITEM_HAND_G, ITEM_AMY_ROC, ITEM_FORT and ITEM_SAMY_GUN
#define EFFECT_ARMY 0xab
// for ITEM_GRENADE, ITEM_STICK_00, ITEM_S_BALL, ITEM_SMOKEBOM
#define EFFECT_SWAT 0xac
// ITEM_FL_LASER's beam, its hit, and meshes on CHAR_UFO
#define EFFECT_UFO 0xad
#define EFFECT_TANK 0xae
#define EFFECT_HELI 0xaf
// bursts once on CHAR_RYU, and runs until its motion changes
#define EFFECT_CHARGE_FULL 0xb0
// drift up from an ITEM_CLLCT
#define EFFECT_MOTES 0xb1
// only a trail, on part 1 of an ITEM_NCHAK or ITEM_FLAIL
#define EFFECT_SECOND_PART_TRAIL 0xb2
// only a trail, on part 0 of an ITEM_NCHAK or ITEM_FLAIL
#define EFFECT_FIRST_PART_TRAIL 0xb3
// in one line or three ahead of an ITEM_ZANBA's carrier
#define EFFECT_ZANBA 0xb4
// ITEM_BOKU has a burst and a separate effect for low carrier health
#define EFFECT_BOKU 0xb5
// at the item in the unit's first slot
#define EFFECT_WEAPON_FLASH 0xb6
// blood, from one of the unit's parts picked at random
#define EFFECT_PART_SPURT 0xb7
// debris and fading meshes over a limb of CHAR_KASEK
#define EFFECT_KASEK 0xb8
// CHAR_DOKU's fire and burst, and ITEM_DO_SW's flash
#define EFFECT_DOKU 0xb9
// where an item meets a unit such as CHAR_DOKU or CHAR_WHIP
#define EFFECT_DEFLECT 0xba
// faces the camera on ITEM_HITODAMA, pulsing, then fading
#define EFFECT_HITODAMA 0xbb
// grows and turns ahead of an ITEM_KO_LASER, _RING or _WATER
#define EFFECT_KOTEI 0xbc
// CHAR_SUMAU's ITEM_SG_FIRE, ITEM_SG_BALL and ITEM_SG_WAVE
#define EFFECT_SUMAU 0xbd
// sparks and a light in ITEM_FU_SYURI's moves 8 and 9
#define EFFECT_FU_SYURI 0xc0
// only a request, for the actor script its data names
#define EFFECT_ACTOR_START 0xc1
// as a CHAR_TANK or CHAR_HELI is defeated
#define EFFECT_WRECK_SPARKS 0xc2
// as an ITEM_ARW03 ends its flight, with a rumble
#define EFFECT_ARW03_BLAST 0xc3
// spins over an ITEM_ENMY_BL, its alpha rising and falling
#define EFFECT_ENMY_BL 0xc4
#define EFFECT_ACTOR_COMMAND 0xc5
// on an ITEM_YOTO, or flying from it to the player
#define EFFECT_YOTO 0xc6
// only a trail, of EFFECT_DOKU, EFFECT_S_DOK and EFFECT_YOTO
#define EFFECT_BAND_TRAIL_OF_EFFECT 0xc7
// only a request, for the splash of a thrown item or arrow
#define EFFECT_WATER_ENTRY 0xc8
// CHAR_TRUCK's ITEM_BULLT_11 and _12, and CHAR_TANK's _13
#define EFFECT_TRUCK_SHOT 0xc9
// every fourth step of a CHAR_UFO's or CHAR_TRU_K's defeat
#define EFFECT_WRECK_BURST 0xca
// on the unit an ITEM_DA_STAMP or ITEM_DA_RAIL strikes
#define EFFECT_DAINA_HIT 0xcb
#define EFFECT_BLOOD_CC 0xcc
#define EFFECT_DECAL_CD 0xcd
// starts on an ITEM_KL_TWIST, follows CHAR_RIDER or CHAR_S_RID
#define EFFECT_KL_TWIST 0xce
// on a CHAR_S_DOK, CHAR_DOK_R or CHAR_DOK_L, or an ITEM_SD_SW
#define EFFECT_S_DOK 0xcf
// a CHAR_UNAGI's ITEM_BEAM_03, which grows and then bursts
#define EFFECT_UNAGI_BALL 0xd0
#define EFFECT_PART_FLICKER 0xd1
// on an ITEM_KOKU in its move 3, or while a scene plays
#define EFFECT_KOKU 0xd2
// meshes that turn and pulse over an SOBJ_GL_MSQUARE1 or 2
#define EFFECT_MSQUARE 0xd3
// CHAR_DAINA's meshes, flickering over the player's body
#define EFFECT_DAINA_PLAYER 0xd4
// of a CHAR_S_HOR, CHAR_M_HOR, CHAR_FURAU or CHAR_DINO
#define EFFECT_BREATH 0xd5
// particles over the ground under an ITEM_BLAST_00
#define EFFECT_BLAST_00 0xd6
// on an ITEM_HAMMER, _HAM, _ZANBA, _SKATA or _SSABE
#define EFFECT_ITEM_GLOW 0xd7
// on part 10 of a CHAR_ARUMA, CHAR_ARUB or CHAR_S_ARU
#define EFFECT_BLADE_14_TRAIL 0xd8
// on part 13 of a CHAR_ARUMA or CHAR_ARUB, 14 of a CHAR_S_ARU
#define EFFECT_BLADE_15_TRAIL 0xd9
// on part 16 of a CHAR_ARUMA or CHAR_ARUB, 11 of a CHAR_S_ARU
#define EFFECT_BLADE_16_TRAIL 0xda
// on part 20 of a CHAR_ARUMA or CHAR_ARUB, 15 of a CHAR_S_ARU
#define EFFECT_BLADE_17_TRAIL 0xdb
// from a CHAR_ARIO along the ITEM_OK_LASER it carries
#define EFFECT_OK_LASER_BEAM 0xdc
// at an ITEM_OK_LASER set on the ground, once its move is 2
#define EFFECT_OK_LASER_BURST 0xdd
// on the screen at effect_burst_point, but nothing starts it
#define EFFECT_BURST_FLARE 0xde
// for ITEM_BULLT_02, 08, 10, 11 and ITEM_M_BLT_10, at move 5
#define EFFECT_BULLET_BURST 0xdf
// on a CHAR_S_MUR's ITEM_SM_SY, and bursts at its move 4
#define EFFECT_SM_SY 0xe0
// particles around CHAR_DRAGN and at its points of contact with surfaces
#define EFFECT_DRAGN 0xe1
// the player's charge as it rises, short of full
#define EFFECT_CHARGE_RISING 0xe2
// of the whole screen, run by an EffectSlot
#define EFFECT_RED_FLASH 0xe3
// lays an EFFECT_IMPACT every other step behind an ITEM_ARW01
#define EFFECT_ARW01_TRAIL 0xe4
// on a character that an ITEM_ARW01 hits
#define EFFECT_ARW01_HIT 0xe5
// on the screen over the unit's part 11
#define EFFECT_RAY_FLARE 0xe6
// a parry that calls reaction_tally_bonus for the player
#define EFFECT_TALLIED_PARRY 0xe7
// EFFECT_TALLIED_PARRY with the impact of EFFECT_SMALL_PARRY
#define EFFECT_SMALL_TALLIED_PARRY 0xe8
#define EFFECT_OFFSET_TALLIED_PARRY 0xe9
// on CHAR_CAT, CHAR_G_CAT, CHAR_DINO, CHAR_TITAN, CHAR_WHIPW
#define EFFECT_BLADE_18_TRAIL 0xea
// on part 5 of a CHAR_CAT or CHAR_G_CAT, 8 of a CHAR_WHIP
#define EFFECT_BLADE_19_TRAIL 0xeb
// only for a rod that a CHAR_RYU or CHAR_E_RYU carries
#define EFFECT_ROD_HIT 0xec
// occupies a slot without updating or drawing
#define EFFECT_EMPTY 0xed
// runs an actor on an ITEM_T_FIRE, and another at its move 2
#define EFFECT_T_FIRE 0xee
// only a request: EFFECT_DAINA_HIT on the unit in data
#define EFFECT_DAINA_HIT_OTHER 0xef
// on the player, with meshes for the Drop's kind
#define EFFECT_DROP_COLLECT 0xf0
// behind an ITEM_WH_BALL
#define EFFECT_ITEM_BAND_TRAIL 0xf2
// an ITEM_ROD's meshes, turning, where CHAR_RYU stood
#define EFFECT_ROD_RISE 0xf3
// an ITEM_ROD's meshes at CHAR_RYU, wider as they fade
#define EFFECT_ROD_SPREAD 0xf4
// turns EFFECT_BREATH on for 20 steps after each 40 off
#define EFFECT_BREATH_PULSE 0xf6
// emit from the player's part 0. scenes 0x6b and 0x6e can use the effect unit's
// part 0 instead
#define EFFECT_SCENE_BLOOD 0xf7
// fades in over the view as its unit comes above the player
#define EFFECT_OVERHEAD_OVERLAY 0xf8
// a particle a step, forward from the player's part 0
#define EFFECT_PLAYER_BLOOD_SPRAY 0xf9
// only a request: a ring bends the picture for 60 steps
#define EFFECT_RIPPLE_SHORT 0xfa
// thrown back from the player's part 0, all at once
#define EFFECT_PLAYER_BLOOD_BURST 0xfb
// whitens the screen as pad_control_toggle turns off
#define EFFECT_TOGGLE_OFF_FLASH 0xfc
// white, as pad_control_toggle turns on or the aim reverses
#define EFFECT_TOGGLE_FLASH 0xfd
// runs actors on a CHAR_TITAN at random and at ITEM_T_SW hits
#define EFFECT_TITAN_SWORD 0xfe

#endif
