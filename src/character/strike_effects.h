// moves and items share strike IDs. reactions can test an exact ID even
// when several strikes share a flash and delay. a single ID can also
// appear in several move tables, as 0x47 does for CHAR_RYU and CHAR_WHIP
#ifndef CHARACTER_STRIKE_EFFECTS_H
#define CHARACTER_STRIKE_EFFECTS_H

#include "character/strike.h"

// @hack spelling: range tests change the code in blow_make and
// current_blow_resolve. keep one comparison per ID in the order below
#define STRIKE_STARTS_PUFF_HIT(kind) ((kind) == 0x10 || (kind) == 0x11)

#define STRIKE_STARTS_OFFSET_EFFECT(kind)                                      \
    ((kind) == 0x12 || (kind) == 0x13 || (kind) == 0x14 || (kind) == 0x15 ||   \
     (kind) == 0x16 || (kind) == 0x17 || (kind) == 0x2b || (kind) == 0x33 ||   \
     (kind) == 0x3f || (kind) == 0x40 || (kind) == 0x58 || (kind) == 0x59 ||   \
     (kind) == 0x5a || (kind) == 0x5b || (kind) == 0x5c || (kind) == 0x5d ||   \
     (kind) == 0x8a)

#define STRIKE_STARTS_SHOCK_ARCS(kind)                                         \
    ((kind) == STRIKE_KIND_SPARK_00 || (kind) == 0x03 || (kind) == 0x41 ||     \
     (kind) == 0x6d || (kind) == 0x8b || (kind) == STRIKE_KIND_BEAM_02 ||      \
     (kind) == 0x65 || (kind) == 0x66)

#define STRIKE_STARTS_BODY_PUFFS(kind)                                         \
    ((kind) == 0x63 || (kind) == 0x02 || (kind) == 0x64 ||                     \
     (kind) == STRIKE_KIND_BEAM_01 || (kind) == 0x70 || (kind) == 0x71 ||      \
     (kind) == 0x92 || (kind) == 0x23 || (kind) == 0x24 ||                     \
     (kind) == STRIKE_KIND_CV_MAG || (kind) == 0x29 || (kind) == 0x06 ||       \
     (kind) == 0x09 || (kind) == 0x32 || (kind) == 0x36 || (kind) == 0x79 ||   \
     (kind) == 0x49 || (kind) == 0x7d || (kind) == 0x7f || (kind) == 0x81 ||   \
     (kind) == 0x94)

#define STRIKE_STARTS_HYOGA_PIECES(kind)                                       \
    ((kind) == STRIKE_KIND_HYOGA_1 || (kind) == 0x04 || (kind) == 0x43)

// direction of a character hit. most strikes use the line between units
#define STRIKE_ALONG_ATTACKER_Z(kind)                                          \
    ((kind) == 0x4f || (kind) == 0x50 || (kind) == 0x8e || (kind) == 0x8f ||   \
     (kind) == 0x90 || (kind) == 0x93 || (kind) == 0x95 || (kind) == 0x94)
#define STRIKE_ALONG_TRAVEL(kind) ((kind) == 0x57 || (kind) == 0x5d)

// TRANSITION_HIT_STRIKE checks the carrier's strike from the previous step
#define STRIKE_TRIGGERS_OBJECT(kind)                                           \
    (STRIKE_STARTS_PUFF_HIT(kind) || STRIKE_STARTS_OFFSET_EFFECT(kind) ||      \
     (kind) == 0x4f || (kind) == 0x50)

// blow_make starts with a two-step delay. these tests shorten it to zero
// or one step. parries and ACTION_HOLD_HIT_OWNER can cancel it on contact
#define STRIKE_REACTS_IMMEDIATELY(kind)                                        \
    (STRIKE_STARTS_SHOCK_ARCS(kind) || STRIKE_STARTS_BODY_PUFFS(kind) ||       \
     STRIKE_STARTS_HYOGA_PIECES(kind) ||                                       \
     ((kind) == STRIKE_KIND_ARIO_NO_EFFECT_FAST || (kind) == 0x5f ||           \
      (kind) == STRIKE_KIND_UFO))

#define STRIKE_WAITS_ONE_STEP(kind)                                            \
    (STRIKE_STARTS_PUFF_HIT(kind) || STRIKE_STARTS_OFFSET_EFFECT(kind) ||      \
     (kind) == 0x20 || (kind) == STRIKE_KIND_RYU_OVERRIDE ||                   \
     (kind) == STRIKE_KIND_SYURI_MARK || (kind) == STRIKE_KIND_SYURI_SECOND || \
     (kind) == STRIKE_KIND_SYURI_THIRD ||                                      \
     (kind) == STRIKE_KIND_SYURI_FOURTH || (kind) == 0x1c ||                   \
     (kind) == STRIKE_KIND_FU_SYURI_FIRST ||                                   \
     (kind) == STRIKE_KIND_FU_SYURI_SECOND || (kind) == 0x22 ||                \
     (kind) == STRIKE_KIND_ARIO_NO_EFFECT_DELAYED || (kind) == 0x68 ||         \
     (kind) == STRIKE_KIND_TM_TOGEA || (kind) == 0x69 || (kind) == 0x6b ||     \
     (kind) == 0x6e || (kind) == 0x6f || (kind) == 0x72 || (kind) == 0x8c ||   \
     (kind) == 0x91)

// keep the ordinary or tallied parry flash at full size
#define STRIKE_KEEPS_FULL_PARRY(kind)                                          \
    ((kind) == 0x27 || (kind) == 0x28 || (kind) == 0x29 || (kind) == 0x2a ||   \
     (kind) == 0x05 || (kind) == 0x06 || (kind) == 0x07 || (kind) == 0x08 ||   \
     (kind) == 0x09 || (kind) == 0x2f || (kind) == 0x30 || (kind) == 0x31 ||   \
     (kind) == 0x32 || (kind) == 0x0a || (kind) == 0x0b || (kind) == 0x0c ||   \
     (kind) == 0x0d || (kind) == 0x0e || (kind) == 0x0f || (kind) == 0x35 ||   \
     (kind) == 0x36 || (kind) == 0x37 || (kind) == 0x38 || (kind) == 0x45 ||   \
     (kind) == 0x46 || (kind) == 0x47 || (kind) == 0x78 || (kind) == 0x79 ||   \
     (kind) == 0x7a || (kind) == 0x7b || (kind) == 0x39 || (kind) == 0x3a ||   \
     (kind) == 0x3b || (kind) == 0x48 || (kind) == 0x49 || (kind) == 0x4a ||   \
     (kind) == 0x4b || (kind) == 0x7c || (kind) == 0x7d || (kind) == 0x7e ||   \
     (kind) == 0x7f || (kind) == 0x80 || (kind) == 0x81 || (kind) == 0x3c ||   \
     (kind) == 0x3d || (kind) == 0x3e || (kind) == 0x4c || (kind) == 0x4d ||   \
     (kind) == 0x4e || (kind) == 0x4f || (kind) == 0x50 || (kind) == 0x51 ||   \
     (kind) == 0x52 || (kind) == 0x53 || (kind) == 0x54 || (kind) == 0x55 ||   \
     (kind) == 0x56 || (kind) == 0x57 || (kind) == 0x82 || (kind) == 0x83 ||   \
     (kind) == 0x84 || (kind) == 0x85 || (kind) == 0x86 || (kind) == 0x87 ||   \
     (kind) == 0x88 || (kind) == 0x89 || STRIKE_STARTS_PUFF_HIT(kind) ||       \
     STRIKE_STARTS_OFFSET_EFFECT(kind))

#endif
