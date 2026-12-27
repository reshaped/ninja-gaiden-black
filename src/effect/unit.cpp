// the effects that come and go with a unit by its kind, and those that an item
// in the hand is given

#include <string.h>
#include "effect/kinds.h"
#include "actor/actor.h"
#include "character/info.h"
#include "collision/probe.h"
#include "effect/effect.h"
#include "effect/pending.h"
#include "effect/record.h"
#include "effect/request.h"
#include "effect/skinned.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "effect/unit.h"
#include "item/drop.h"
#include "item/unit.h"
#include "lighting/effect_light.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/model.h"
#include "particle/list.h"
#include "scene/scene.h"
#include "screen/overlay.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/routine.h"
#include "unit/unit.h"

void player_item_effects_end(Unit *unit);

void unit_item_effect_start(unsigned short index, unsigned short id,
                            unsigned short word, short value)
{
    Unit *unit = &units[index];
    // @hack redundant: unit is non-null and already points at the indexed entry
    // in units
    if (unit && units[index].sounds_and_effects_off == 1) {
        return;
    }
    switch (id) {
    case EFFECT_BLADE_TRAIL:
    case EFFECT_RIBBON_TRAIL:
    case EFFECT_HAND_TRAIL:
    case EFFECT_OTHER_HAND_TRAIL:
    case EFFECT_BOTH_ENDS_TRAIL:
    case EFFECT_SECOND_PART_TRAIL:
    case EFFECT_FIRST_PART_TRAIL:
        unit_trail_set(id, unit, word, 0);
        break;
    case EFFECT_STREAKS:
        effect_request(id, unit, &value, word);
        break;
    case EFFECT_HOLD_EFFECTS:
        effect_request(id, unit, &value, word);
        break;
    case EFFECT_KATANA_OVERLAY:
    case EFFECT_POINT_LIGHT:
        effect_request(id, unit, &value, word);
        break;
    case EFFECT_WEAPON_OVERLAY:
    case EFFECT_WEAPON_FLASH:
        effect_request(id, unit, &value, word);
        break;
    case EFFECT_YOTO:
        effect_request(id, unit, &value, word);
        break;
    case EFFECT_ACTOR_START:
        actor_start(unit, word, value);
        break;
    }
}

// the probe for a surface runs this far above and below an ITEM_OK_LASER
#define OK_LASER_PROBE_REACH 1.6F
// initial item script, if present in the model
#define ITEM_START_SCRIPT 0x100

#define EFFECT_BLAST_00_BLAST_SOUND                                            \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_YOKU, 0x16)

void unit_kind_effects_start(Unit *unit, int first)
{
    switch (unit->family) {
    case UNIT_ITEM:
        switch (unit->kind) {
        case ITEM_SKATA:
        case ITEM_E_SKATA: {
            int variant = EFFECT_ITEM_GLOW_SKATA;
            trail_start(unit, TRAIL_BLADE, 2, 0);
            if (first) {
                effect_start(EFFECT_ITEM_GLOW, unit, &variant, 1);
            }
            break;
        }
        case ITEM_SSABE:
        case ITEM_E_SSABE: {
            int variant = EFFECT_ITEM_GLOW_SSABE;
            trail_start(unit, TRAIL_BLADE, 2, 0);
            if (first) {
                effect_start(EFFECT_ITEM_GLOW, unit, &variant, 1);
            }
            break;
        }
        case ITEM_HAMMER:
        case ITEM_E_HAMMER:
        case ITEM_E_HAMMER2: {
            Unit *carrier = item_unit_carrier_or_owner(unit);
            int variant = EFFECT_ITEM_GLOW_HAMMER;
            if (!carrier) {
                break;
            }
            if (carrier->family == UNIT_CHARACTER &&
                (carrier->kind == CHAR_RYU || carrier->kind == CHAR_E_RYU)) {
                trail_start(unit, TRAIL_BLADE, 2, 0);
            }
            if (first) {
                effect_start(EFFECT_ITEM_GLOW, unit, &variant, 1);
            }
            break;
        }
        case ITEM_HAM: {
            int variant = EFFECT_ITEM_GLOW_HAMMER;
            if (first) {
                effect_start(EFFECT_ITEM_GLOW, unit, &variant, 1);
            }
            break;
        }
        case ITEM_ZANBA:
        case ITEM_E_ZANBA:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3: {
            int variant = EFFECT_ITEM_GLOW_ZANBA;
            trail_start(unit, TRAIL_BLADE, 2, 0);
            if (first) {
                effect_start(EFFECT_ITEM_GLOW, unit, &variant, 1);
            }
            break;
        }
        case ITEM_BOKU:
        case ITEM_E_BOKU:
            if (first) {
                int variant = EFFECT_BOKU_LOW_HEALTH;
                effect_start(EFFECT_BOKU, unit, &variant, 1);
            }
            // fall through
        case ITEM_KATANA:
        case ITEM_AMY_GUN:
        case ITEM_NINJATOU:
        case ITEM_SAI:
        case ITEM_ONO:
        case ITEM_G_FL:
        case ITEM_SPEAR:
        case ITEM_DO_SW:
        case ITEM_MU_SW:
        case ITEM_SM_SW:
        case ITEM_SAMY_GUN:
        case ITEM_JYONINTO:
        case ITEM_YOTO:
        case ITEM_SABER:
        case ITEM_YOTO2:
        case ITEM_KUROTO:
        case ITEM_D_AX:
        case ITEM_HANINTO:
        case ITEM_M_A_GUN:
        case ITEM_E_KATA:
        case ITEM_E_YOTO:
        case ITEM_E_SABER:
        case ITEM_E_YOTO2:
        case ITEM_AKATOU:
        case ITEM_GINTOU:
        case ITEM_YOTO_1:
        case ITEM_YOTO_3:
            trail_start(unit, TRAIL_BLADE, 2, 0);
            break;
        case ITEM_BOKUX:
        case ITEM_E_BOKUX: {
            int variant = EFFECT_BOKU_LOW_HEALTH;
            effect_start(EFFECT_BOKU, unit, &variant, 1);
            trail_start(unit, TRAIL_BLADE, 2, 0);
            break;
        }
        case ITEM_SM_SY:
            if (first) {
                effect_start(EFFECT_SM_SY, unit, 0, 1);
            }
            trail_start(unit, TRAIL_BANDS, 1, 0);
            break;
        case ITEM_KOKU:
        case ITEM_E_KOKU:
            if (!scene_is_playing()) {
                trail_start(unit, TRAIL_BLADE, 2, 0);
            }
            if (unit->move == 3) {
                int variant = 0;
                effect_start(EFFECT_KOKU, unit, &variant, 1);
            }
            break;
        case ITEM_SYURI:
        case ITEM_EX_SYURI:
        case ITEM_SYURI_02:
        case ITEM_SYURI_03:
        case ITEM_AY_KU:
        case ITEM_EX_SYU2:
        case ITEM_E_SYURI:
        case ITEM_E_EX_SYU:
            trail_start(unit, TRAIL_RIBBON, 2, 0);
            break;
        case ITEM_FU_SYURI:
        case ITEM_FU_SYU2:
        case ITEM_E_FU_SYU: {
            int variant = 0;
            effect_start(EFFECT_FU_SYURI, unit, &variant, 1);
            trail_start(unit, TRAIL_RIBBON, 2, 0);
            break;
        }
        case ITEM_STICK_00:
        case ITEM_M_STICK:
            if (!scene_is_playing()) {
                effect_start(EFFECT_STICK_GLOW, unit, 0, 1);
            }
            break;
        case ITEM_CMNHAND:
            switch (units[unit->carrier].kind) {
            case CHAR_KAGE:
                trail_start(unit, TRAIL_HAND, 6, 0);
                trail_start(unit, TRAIL_OTHER_HAND, 6, 0);
                break;
            case CHAR_KAGEX:
            case CHAR_ARIO:
            case CHAR_S_KAG:
                trail_start(unit, TRAIL_HAND, 2, 0);
                trail_start(unit, TRAIL_OTHER_HAND, 2, 0);
                break;
            }
            break;
        case ITEM_NCHAK:
        case ITEM_MCHAK:
        case ITEM_RCHAK:
        case ITEM_FLAIL:
        case ITEM_E_NCHAK:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
            trail_start(unit, TRAIL_BOTH_ENDS, 4, 0);
            trail_start(unit, TRAIL_SECOND_PART, 2, 0);
            trail_start(unit, TRAIL_FIRST_PART, 2, 0);
            break;
        case ITEM_S_SPR:
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
            trail_start(unit, TRAIL_BLADE, 4, 0);
            break;
        case ITEM_SD_SW: {
            int variant = EFFECT_S_DOK_SWORD;
            effect_start(EFFECT_S_DOK, unit, &variant, 1);
            channels_stop(EFFECT_S_DOK_SOUND);
            trail_start(unit, TRAIL_BLADE, 4, 0);
            break;
        }
        case ITEM_ONIBI:
        case ITEM_E_ONIBI:
            effect_request(EFFECT_ONIBI, unit, 0, 1);
            break;
        case ITEM_SA_BALL: {
            int variant = EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_BALL;
            effect_request(EFFECT_ARUMA, unit, &variant, 1);
            break;
        }
        case ITEM_AR_BALL:
        case ITEM_AB_BALL: {
            int variant = EFFECT_ARUMA_BALL;
            effect_request(EFFECT_ARUMA, unit, &variant, 1);
            break;
        }
        case ITEM_SA_LASER: {
            int variant = EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_LASER;
            effect_request(EFFECT_ARUMA, unit, &variant, 1);
            break;
        }
        case ITEM_AR_LASER:
        case ITEM_AB_LASER: {
            int variant = EFFECT_ARUMA_LASER;
            effect_request(EFFECT_ARUMA, unit, &variant, 1);
            break;
        }
        case ITEM_SA_MARIO: {
            int variant = EFFECT_ARUMA_S_ARU + EFFECT_ARUMA_MARIO;
            effect_request(EFFECT_ARUMA, unit, &variant, 1);
            break;
        }
        case ITEM_AR_MARIO:
        case ITEM_AB_MARIO: {
            int variant = EFFECT_ARUMA_MARIO;
            effect_request(EFFECT_ARUMA, unit, &variant, 1);
            break;
        }
        case ITEM_S_BALL: {
            int variant = EFFECT_SWAT_BALL;
            effect_request(EFFECT_SWAT, unit, &variant, 1);
            break;
        }
        case ITEM_HITODAMA: {
            int variant = EFFECT_HITODAMA_PULSE;
            effect_request(EFFECT_HITODAMA, unit, &variant, 1);
            break;
        }
        case ITEM_FL_LASER:
            if (first) {
                int variant = EFFECT_UFO_BEAM;
                // @bug memory: pending_effect_add reads two ints, one of them
                // past variant, here and for the two YT_ICE items. neither
                // request uses the second
                pending_effect_add(EFFECT_UFO, unit, 1, 1, &variant);
            }
            break;
        case ITEM_KK_BONE:
            effect_request(EFFECT_BONE_TAIL, unit, 0, 1);
            break;
        case ITEM_CLLCT: {
            int variant = EFFECT_MOTES_SPARSE;
            effect_start(EFFECT_MOTES, unit, &variant, 1);
            break;
        }
        case ITEM_YT_ICE: {
            int variant = EFFECT_FURAU_ICE_STAND;
            pending_effect_add(EFFECT_FURAU_ICE, unit, 1, 1, &variant);
            break;
        }
        case ITEM_YT_ICE2: {
            int variant = EFFECT_FURAU_ICE_TRAIL;
            pending_effect_add(EFFECT_FURAU_ICE, unit, 1, 1, &variant);
            break;
        }
        case ITEM_SG_FIRE: {
            int variant = EFFECT_SUMAU_FIRE;
            effect_request(EFFECT_SUMAU, unit, &variant, 1);
            break;
        }
        case ITEM_SG_BALL: {
            int variant = EFFECT_SUMAU_BALL;
            effect_request(EFFECT_SUMAU, unit, &variant, 1);
            break;
        }
        case ITEM_SG_WAVE: {
            int variant = EFFECT_SUMAU_WAVE;
            effect_request(EFFECT_SUMAU, unit, &variant, 1);
            break;
        }
        case ITEM_BEAM_03: {
            int variant = EFFECT_UNAGI_BALL_FLIGHT;
            effect_request(EFFECT_UNAGI_BALL, unit, &variant, 1);
            break;
        }
        case ITEM_KO_WATER:
        case ITEM_KO_LASER:
        case ITEM_KO_RING: {
            int variant = EFFECT_KOTEI_SPIN;
            effect_request(EFFECT_KOTEI, unit, &variant, 1);
            break;
        }
        case ITEM_BULLT_07:
        case ITEM_M_BLT_07: {
            int variant = EFFECT_ARMY_ROCKET_FLIGHT;
            effect_start(EFFECT_ARMY, unit, &variant, 1);
            break;
        }
        case ITEM_BULLT_02:
            if (first) {
                int variant = EFFECT_HELI_MUZZLE_FLASH;
                effect_start(EFFECT_HELI, unit, &variant, 0);
                pending_effect_add(EFFECT_TRACER, unit, 1, 1, 0);
            }
            break;
        case ITEM_BULLT_03:
            if (first) {
                int variant = EFFECT_HELI_ROUND;
                effect_start(EFFECT_HELI, unit, &variant, 0);
            }
            break;
        case ITEM_BULLT_09: {
            int variant = EFFECT_HELI_ROCKET_FLIGHT;
            effect_start(EFFECT_HELI, unit, &variant, 0);
            break;
        }
        case ITEM_BULLT_08: {
            int variant = EFFECT_TANK_MUZZLE_FLASH;
            effect_start(EFFECT_TANK, unit, &variant, 0);
            pending_effect_add(EFFECT_TRACER, unit, 1, 1, 0);
            break;
        }
        case ITEM_BULLT_01:
            if (!first) {
                int variant = EFFECT_TANK_SHELL;
                effect_start(EFFECT_TANK, unit, &variant, 0);
                variant = EFFECT_TANK_MUZZLE_FLARE;
                effect_start(EFFECT_TANK, unit, &variant, 0);
                actor_start(unit, 0x8000, 0);
            }
            break;
        case ITEM_BULLT_10:
        case ITEM_M_BLT_10: {
            int variant = EFFECT_ARMY_MUZZLE_FLASH;
            effect_start(EFFECT_ARMY, unit, &variant, 0);
            if (first) {
                pending_effect_add(EFFECT_TRACER, unit, 1, 2, 0);
            }
            break;
        }
        case ITEM_BULLT_11: {
            int variant = EFFECT_TRUCK_SHOT_MUZZLE_FLASH;
            effect_start(EFFECT_TRUCK_SHOT, unit, &variant, 0);
            if (first) {
                pending_effect_add(EFFECT_TRACER, unit, 1, 2, 0);
            }
            break;
        }
        case ITEM_BULLT_12:
        case ITEM_BULLT_13: {
            int variant = EFFECT_TRUCK_SHOT_FLIGHT;
            effect_start(EFFECT_TRUCK_SHOT, unit, &variant, 0);
            break;
        }
        case ITEM_ENMY_BL:
            if (first) {
                int variant = 0;
                effect_start(EFFECT_ENMY_BL, unit, &variant, 0);
            }
            break;
        case ITEM_HY_SPIT:
            actor_start(unit, 0x8000, 0);
            break;
        case ITEM_KL_TWIST:
            if (first) {
                int variant = 1;
                effect_start(EFFECT_KL_TWIST, unit, &variant, 1);
            }
            break;
        case ITEM_BLAST_00:
            if (!first) {
                int value = 1;
                effect_start(EFFECT_BLAST_00, unit, &value, 1);
                effect_sound(EFFECT_BLAST_00, EFFECT_BLAST_00_BLAST_SOUND,
                             &unit->positions[0], unit - units, 0);
            }
            break;
        case ITEM_OK_LASER:
            if (first) {
                Unit *carrier = item_unit_carrier_or_owner(unit);
                if (carrier && carrier->family == UNIT_CHARACTER &&
                    carrier->kind == CHAR_ARIO) {
                    effect_start(EFFECT_OK_LASER_BEAM, unit, unit, 1);
                    break;
                }
                Vector from, to, point;
                vector_copy3(&from, &unit->positions[0]);
                vector_copy3(&to, &unit->positions[0]);
                from.y += OK_LASER_PROBE_REACH;
                to.y -= OK_LASER_PROBE_REACH;
                if (probe_segment(0, &from.x, &to.x, &point, 0, 0, 0)) {
                    vector_copy3(&unit->positions[0], &point);
                }
                // a CHAR_ARIO that has the first laser among the units gets the
                // burst, at this laser's point
                int i;
                Unit *other;
                for (i = 0, other = units; i < UNITS; i++, other++) {
                    if (other->family == UNIT_ITEM &&
                        other->kind == ITEM_OK_LASER) {
                        Unit *other_carrier = item_unit_carrier_or_owner(other);
                        if (other_carrier &&
                            other_carrier->family == UNIT_CHARACTER &&
                            other_carrier->kind == CHAR_ARIO) {
                            effect_start(EFFECT_OK_LASER_BURST, other_carrier,
                                         unit, 1);
                        }
                        break;
                    }
                }
            }
            break;
        case ITEM_ARW01:
            effect_start(EFFECT_ARW01_TRAIL, unit, 0, 0);
            break;
        case ITEM_SO_MAGIC: {
            short pair[2] = {EFFECT_SOHEI_MAGIC_SHOWN, 1};
            effect_request(EFFECT_SOHEI_MAGIC, unit, pair, 1);
            break;
        }
        case ITEM_T_FIRE:
            if (unit->move == 9) {
                actor_start(unit, 0x8200, 0);
            } else if (unit->move == 1) {
                actor_start(unit, 0x8300, 0);
            } else if (unit->move == 10) {
                effect_request(EFFECT_T_FIRE, unit, 0, 1);
            }
            break;
        case ITEM_WH_LASER:
            actor_start(unit, 0x8200, 0);
            break;
        case ITEM_WH_BALL:
            trail_start(unit, TRAIL_ITEM_BANDS, 1, 0);
            unit_trail_set(EFFECT_ITEM_BAND_TRAIL, unit, TRAIL_SET_HOLD, 0);
            break;
        case ITEM_BOMB:
            effect_request(EFFECT_BOMB_BURST, unit, 0, 1);
            break;
        }
        if (unit->model &&
            model_file_find_id(unit->model->file, ITEM_START_SCRIPT)) {
            actor_start(unit, ITEM_START_SCRIPT, 0);
        }
        break;
    case UNIT_OBJECT:
        switch (unit->kind) {
        case SOBJ_GL_MSQUARE2: {
            int variant = EFFECT_MSQUARE_RISING;
            effect_request(EFFECT_MSQUARE, unit, &variant, 1);
            break;
        }
        case SOBJ_GL_MSQUARE1: {
            int variant = EFFECT_MSQUARE_FULL;
            // @hack spelling: each move from 2 to 8 has its own case. move + 1
            // gives the same variant
            switch (unit->move) {
            case 3:
                variant = EFFECT_MSQUARE_HALF_MOVE_3;
                break;
            case 2:
                variant = EFFECT_MSQUARE_HALF_MOVE_2;
                break;
            case 4:
                variant = EFFECT_MSQUARE_HALF_MOVE_4;
                break;
            case 5:
                variant = EFFECT_MSQUARE_WIDE_MOVE_5;
                break;
            case 6:
                variant = EFFECT_MSQUARE_HALF_MOVE_6;
                break;
            case 7:
                variant = EFFECT_MSQUARE_WIDE_MOVE_7;
                break;
            case 8:
                variant = EFFECT_MSQUARE_STRETCHED;
                break;
            }
            if (unit->move != 9) {
                effect_request(EFFECT_MSQUARE, unit, &variant, 1);
            }
            break;
        }
        }
        break;
    case UNIT_CHARACTER:
        switch (unit->kind) {
        case CHAR_ARMY:
        case CHAR_TAN_K:
            trail_start(unit, TRAIL_LINES, 3, 0);
            unit_trail_set(EFFECT_LINE_TRAIL, unit, TRAIL_SET_HOLD, 0);
            break;
        case CHAR_M_ARM:
            trail_start(unit, TRAIL_LINES, 2, 0);
            unit_trail_set(EFFECT_LINE_TRAIL, unit, TRAIL_SET_HOLD, 0);
            break;
        case CHAR_ARUMA:
        case CHAR_S_ARU:
        case CHAR_ARUB:
            trail_start(unit, TRAIL_BLADE_14, 2, 0);
            trail_start(unit, TRAIL_BLADE_15, 2, 0);
            trail_start(unit, TRAIL_BLADE_16, 2, 0);
            trail_start(unit, TRAIL_BLADE_17, 2, 0);
            break;
        case CHAR_MARUB:
            trail_start(unit, TRAIL_SPRITES, 3, 0);
            unit_trail_set(EFFECT_SPRITE_TRAIL, unit, TRAIL_SET_HOLD, 0);
            break;
        case CHAR_DOKU:
            effect_start(EFFECT_DOKU_AURA, unit, 0, 1);
            break;
        case CHAR_S_DOK:
            effect_start(EFFECT_S_DOK_AURA, unit, 0, 1);
            break;
        case CHAR_DOK_R:
        case CHAR_DOK_L: {
            int variant = EFFECT_S_DOK_TRAIL;
            effect_start(EFFECT_S_DOK, unit, &variant, 1);
            break;
        }
        case CHAR_KAGE:
            effect_start(EFFECT_KAGE_GLOW, unit, 0, 1);
            break;
        case CHAR_SOHEI:
            trail_start(unit, TRAIL_SOHEI, 2, 0);
            break;
        case CHAR_TANK: {
            int variant = EFFECT_TANK_CHAIN_JETS;
            effect_start(EFFECT_TANK, unit, &variant, 0);
            break;
        }
        case CHAR_HELI: {
            int variant = EFFECT_HELI_DOWNWASH;
            effect_start(EFFECT_HELI, unit, &variant, 0);
            break;
        }
        case CHAR_TRUCK: {
            int variant = 0;
            effect_start(EFFECT_TRUCK_SHOT, unit, &variant, 0);
            break;
        }
        case CHAR_UFO: {
            int variant = EFFECT_UFO_TURNING_PAIR;
            effect_start(EFFECT_UFO, unit, &variant, 0);
            trail_start(unit, TRAIL_BANDS, 1, 0);
            break;
        }
        case CHAR_DRAGN:
            if (first) {
                int variant = EFFECT_DRAGN_BODY;
                effect_start(EFFECT_DRAGN, unit, &variant, 1);
            }
            break;
        case CHAR_CAT:
        case CHAR_G_CAT:
            trail_start(unit, TRAIL_BLADE_18, 4, 0);
            trail_start(unit, TRAIL_BLADE_19, 4, 0);
            break;
        case CHAR_TITAN:
        case CHAR_DINO:
        case CHAR_WHIPW:
            trail_start(unit, TRAIL_BLADE_18, 2, 0);
            break;
        case CHAR_WHIP:
            trail_start(unit, TRAIL_BLADE_19, 6, 0);
            trail_start(unit, TRAIL_LINES, 1, 0);
            unit_trail_set(EFFECT_LINE_TRAIL, unit, TRAIL_SET_HOLD, 0);
            break;
        // @hack redundant: an empty default
        default:;
        }
        break;
    default:
        return;
    }
    if (first) {
        unit_effect_records_attach(unit);
    }
}

void unit_effects_and_routines_end(Unit *unit)
{
    unit_kind_effects_end(unit, 1);
    UnitRoutines *routines = &unit_routines[unit - units];
    routines->count = 0;
    routines->defeat_routine_started = 0;
    memset(routines->routines, 0, sizeof(routines->routines));
}

void unit_kind_effects_end(Unit *unit, int last)
{
    switch (unit->family) {
    case UNIT_ITEM:
        switch (unit->kind) {
        case ITEM_KATANA:
        case ITEM_SABER:
        case ITEM_ROD:
        case ITEM_ROD2:
        case ITEM_ROD3:
        case ITEM_E_KATA:
        case ITEM_E_SABER:
        case ITEM_E_ROD:
        case ITEM_E_ROD2:
        case ITEM_E_ROD3:
            unit_trail_end(unit, TRAIL_BLADE);
            unit_trail_end(unit, TRAIL_HAZE);
            player_item_effects_end(unit);
            break;
        case ITEM_SKATA:
        case ITEM_SSABE:
        case ITEM_E_SKATA:
        case ITEM_E_SSABE:
            unit_trail_end(unit, TRAIL_BLADE);
            unit_trail_end(unit, TRAIL_HAZE);
            player_item_effects_end(unit);
            if (last) {
                effects_end_on_unit(EFFECT_ITEM_GLOW, unit);
            }
            break;
        case ITEM_HAMMER:
        case ITEM_E_HAMMER:
        case ITEM_E_HAMMER2:
            unit_trail_end(unit, TRAIL_BLADE);
            if (last) {
                effects_end_on_unit(EFFECT_ITEM_GLOW, unit);
            }
            player_item_effects_end(unit);
            break;
        case ITEM_HAM:
            if (last) {
                effects_end_on_unit(EFFECT_ITEM_GLOW, unit);
            }
            break;
        case ITEM_ZANBA:
        case ITEM_E_ZANBA:
        case ITEM_E_ZANBA2:
        case ITEM_E_ZANBA3:
            unit_trail_end(unit, TRAIL_BLADE);
            unit_trail_end(unit, TRAIL_HAZE);
            if (last) {
                effects_end_on_unit(EFFECT_ITEM_GLOW, unit);
            }
            player_item_effects_end(unit);
            break;
        case ITEM_BOKU:
        case ITEM_E_BOKU:
            if (last) {
                effects_end_on_unit(EFFECT_BOKU, unit);
            }
            unit_trail_end(unit, TRAIL_BLADE);
            player_item_effects_end(unit);
            break;
        case ITEM_BOKUX:
        case ITEM_E_BOKUX:
            effects_end_on_unit(EFFECT_BOKU, unit);
            unit_trail_end(unit, TRAIL_BLADE);
            player_item_effects_end(unit);
            break;
        case ITEM_YOTO:
        case ITEM_YOTO2:
        case ITEM_E_YOTO:
        case ITEM_E_YOTO2:
            unit_trail_end(unit, TRAIL_BLADE);
            player_item_effects_end(unit);
            break;
        case ITEM_KOKU:
        case ITEM_E_KOKU:
            if (!scene_is_playing()) {
                unit_trail_end(unit, TRAIL_BLADE);
            }
            player_item_effects_end(unit);
            effects_end_on_unit_state(EFFECT_KOKU, unit, 0);
            break;
        case ITEM_FU_SYURI:
        case ITEM_FU_SYU2:
        case ITEM_E_FU_SYU:
            effects_end_on_unit(EFFECT_FU_SYURI, unit);
            // fall through
        case ITEM_SYURI:
        case ITEM_EX_SYURI:
        case ITEM_SYURI_02:
        case ITEM_SYURI_03:
        case ITEM_AY_KU:
        case ITEM_EX_SYU2:
        case ITEM_E_SYURI:
        case ITEM_E_EX_SYU:
            unit_trail_end(unit, TRAIL_RIBBON);
            break;
        case ITEM_CMNHAND:
            switch (units[unit->carrier].kind) {
            case CHAR_KAGE:
            case CHAR_KAGEX:
            case CHAR_ARIO:
            case CHAR_S_KAG:
                unit_trail_end(unit, TRAIL_HAND);
                unit_trail_end(unit, TRAIL_OTHER_HAND);
                break;
            }
            break;
        case ITEM_STICK_00:
        case ITEM_M_STICK:
            effects_end_on_unit(EFFECT_STICK_GLOW, unit);
            break;
        case ITEM_FLAIL:
        case ITEM_E_FLAIL:
        case ITEM_E_FLAIL2:
            unit_trail_end(unit, TRAIL_BOTH_ENDS);
            unit_trail_end(unit, TRAIL_FIRST_PART);
            unit_trail_end(unit, TRAIL_SECOND_PART);
            unit_trail_end(unit, TRAIL_HAZE);
            player_item_effects_end(unit);
            break;
        case ITEM_NCHAK:
        case ITEM_E_NCHAK:
            unit_trail_end(unit, TRAIL_BOTH_ENDS);
            unit_trail_end(unit, TRAIL_FIRST_PART);
            unit_trail_end(unit, TRAIL_SECOND_PART);
            player_item_effects_end(unit);
            break;
        case ITEM_MCHAK:
        case ITEM_RCHAK:
            unit_trail_end(unit, TRAIL_BOTH_ENDS);
            unit_trail_end(unit, TRAIL_FIRST_PART);
            unit_trail_end(unit, TRAIL_SECOND_PART);
            break;
        case ITEM_S_SPR: {
            Effect *effect = effects;
            int i = 0;
            while (i < EFFECTS) {
                if (effect->kind == EFFECT_WEAPON_OVERLAY &&
                    effect->unit == unit) {
                    effect_release(effect);
                    break;
                }
                i++;
                effect++;
            }
            unit_trail_end(unit, TRAIL_BLADE);
            break;
        }
        case ITEM_SD_SW:
            effects_end_on_unit(EFFECT_S_DOK, unit);
            // fall through
        case ITEM_AMY_GUN:
        case ITEM_NINJATOU:
        case ITEM_SAI:
        case ITEM_ONO:
        case ITEM_G_FL:
        case ITEM_SPEAR:
        case ITEM_DO_SW:
        case ITEM_MU_SW:
        case ITEM_SM_SW:
        case ITEM_SAMY_GUN:
        case ITEM_JYONINTO:
        case ITEM_KUROTO:
        case ITEM_D_AX:
        case ITEM_HANINTO:
        case ITEM_M_A_GUN:
        case ITEM_AKATOU:
        case ITEM_GINTOU:
            unit_trail_end(unit, TRAIL_BLADE);
            break;
        case ITEM_DO_FIRE:
        case ITEM_SD_FIRE:
            effects_end_on_unit_state(EFFECT_DOKU, unit, EFFECT_DOKU_FIRE);
            break;
        case ITEM_NINPO_00:
        case ITEM_KAEN_1:
        case ITEM_KAEN_2:
        case ITEM_E_KAEN_1:
        case ITEM_E_KAEN_2:
        case ITEM_E_KAEN_3:
            channels_stop(EFFECT_KAEN_BALL_FLASH_SOUND);
            channels_stop(EFFECT_KAEN_BALL_FORM_SOUND);
            channels_stop(EFFECT_FIRE_NINPO_START_SOUND);
            channels_stop(EFFECT_KAEN_BALL_FLIGHT_SOUND);
            break;
        case ITEM_HYOGA_1:
        case ITEM_HYOGA_2:
        case ITEM_HYOGA_3:
            channels_stop(EFFECT_HYOGA_START_FIRST_SOUND);
            channels_stop(EFFECT_HYOGA_START_SECOND_SOUND);
            channels_stop(EFFECT_HYOGA_BURST_SOUND);
            channels_stop(EFFECT_HYOGA_BURST_SECOND_SOUND);
            channels_stop(EFFECT_HYOGA_AGE_0_SOUND);
            effects_end_on_unit(EFFECT_HYOGA, unit);
            effects_end_on_unit(EFFECT_HYOGA_PIECES, unit);
            break;
        case ITEM_ONIBI:
        case ITEM_E_ONIBI:
            channels_stop(EFFECT_ONIBI_SOUND);
            effects_end_on_unit(EFFECT_ONIBI, unit);
            break;
        case ITEM_SPARK_1:
        case ITEM_SPARK_2:
        case ITEM_SPARK_3: {
            Effect *effect = effects;
            int i = 0;
            while (i < EFFECTS) {
                if (effect->kind == EFFECT_POINT_LIGHT &&
                    effect->variant == EFFECT_LIGHT_PRESET_SPARK) {
                    // @hack redundant: effect_release releases the light too
                    effect_light_release(effect->light);
                    effect_release(effect);
                }
                i++;
                effect++;
            }
            channels_stop(EFFECT_SPARK_STRIKE_SOUND);
            channels_stop(EFFECT_SPARK_START_SOUND);
            break;
        }
        case ITEM_AR_LASER:
        case ITEM_SA_LASER:
        case ITEM_AB_LASER:
            // @hack redundant: here and below, unit_trail_end immediately frees
            // the trail just released
            unit_trail_set(EFFECT_BAND_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_BANDS);
            effects_end_on_unit(EFFECT_ARUMA, unit);
            break;
        case ITEM_AR_BALL:
        case ITEM_AR_MARIO:
        case ITEM_SA_BALL:
        case ITEM_SA_MARIO:
        case ITEM_AB_BALL:
        case ITEM_AB_MARIO:
            effects_end_on_unit(EFFECT_ARUMA, unit);
            break;
        case ITEM_SO_MAGIC:
            effects_end_on_unit(EFFECT_SOHEI_MAGIC, unit);
            channels_stop(EFFECT_SOHEI_MAGIC_SOUND);
            break;
        case ITEM_S_BALL:
            effects_end_on_unit(EFFECT_SWAT, unit);
            break;
        case ITEM_HITODAMA: {
            short variant = EFFECT_HITODAMA_PULSE;
            effect_request(EFFECT_HITODAMA, unit, &variant, 0);
            break;
        }
        case ITEM_FL_LASER:
            if (last) {
                short variant = EFFECT_UFO_BEAM;
                effect_request(EFFECT_UFO, unit, &variant, 0);
            }
            break;
        case ITEM_CLLCT:
            effects_end_on_unit(EFFECT_MOTES, unit);
            break;
        case ITEM_YT_ICE2:
        case ITEM_YT_ICE:
            effects_end_on_unit(EFFECT_FURAU_ICE, unit);
            channels_stop(EFFECT_FURAU_ICE_TRAIL_SOUND);
            break;
        case ITEM_SG_FIRE: {
            short variant = EFFECT_SUMAU_FIRE;
            effect_request(EFFECT_SUMAU, unit, &variant, 0);
            break;
        }
        case ITEM_SG_BALL: {
            short variant = EFFECT_SUMAU_BALL;
            effect_request(EFFECT_SUMAU, unit, &variant, 0);
            break;
        }
        case ITEM_SG_WAVE: {
            short variant = EFFECT_SUMAU_WAVE;
            effect_request(EFFECT_SUMAU, unit, &variant, 0);
            break;
        }
        case ITEM_BEAM_01:
            if (last) {
                Unit *carrier = item_unit_carrier_or_owner(unit);
                if (carrier) {
                    effects_end_on_unit(EFFECT_YOKU_BEAM, carrier);
                }
            }
            break;
        case ITEM_BEAM_03: {
            short variant = EFFECT_UNAGI_BALL_FLIGHT;
            effect_request(EFFECT_UNAGI_BALL, unit, &variant, 0);
            break;
        }
        case ITEM_KO_WATER:
        case ITEM_KO_LASER:
        case ITEM_KO_RING: {
            short variant = EFFECT_KOTEI_SPIN;
            effect_request(EFFECT_KOTEI, unit, &variant, 0);
            break;
        }
        case ITEM_BULLT_07:
        case ITEM_HAND_G:
        case ITEM_M_BLT_07:
        case ITEM_M_HAND_G:
            effects_end_on_unit(EFFECT_ARMY, unit);
            break;
        case ITEM_BULLT_09:
            effects_end_on_unit_state(EFFECT_HELI, unit,
                                      EFFECT_HELI_ROCKET_FLIGHT);
            break;
        case ITEM_BULLT_02:
        case ITEM_BULLT_08:
        case ITEM_BULLT_10:
        case ITEM_BULLT_11:
        case ITEM_M_BLT_10:
            particle_lists_remove_unit(unit);
            break;
        case ITEM_DA_RAIL:
            effects_end_on_unit(EFFECT_DA_RAIL, unit);
            break;
        case ITEM_DA_STAMP:
            effect_request(EFFECT_DA_STAMP, unit, 0, 0);
            break;
        case ITEM_ENMY_BL:
            if (last) {
                effects_end_on_unit(EFFECT_ENMY_BL, unit);
                channels_stop(EFFECT_ENMY_BL_SOUND);
            }
            break;
        case ITEM_OK_LASER:
            if (last) {
                Unit *carrier = item_unit_carrier_or_owner(unit);
                if (carrier) {
                    effects_end_on_unit(EFFECT_OK_LASER_BEAM, carrier);
                }
            }
            break;
        case ITEM_ARW01:
            effects_end_on_unit(EFFECT_ARW01_TRAIL, unit);
            break;
        case ITEM_WH_BALL:
            unit_trail_set(EFFECT_ITEM_BAND_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_ITEM_BANDS);
            break;
        case ITEM_T_FIRE:
            effect_request(EFFECT_T_FIRE, unit, 0, 0);
            break;
        case ITEM_YOTO_1:
        case ITEM_YOTO_3:
            unit_trail_end(unit, TRAIL_BLADE);
            player_item_effects_end(unit);
            break;
        case ITEM_SM_SY:
            unit_trail_end(unit, TRAIL_BANDS);
            break;
        }
        if (last) {
            unit_effect_records_release(unit);
        }
        break;
    case UNIT_OBJECT:
        if (last) {
            unit_effect_records_release(unit);
        }
        break;
    case UNIT_CHARACTER:
        switch (unit->kind) {
        case CHAR_ARMY:
        case CHAR_TAN_K:
        case CHAR_M_ARM:
            unit_trail_set(EFFECT_LINE_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_LINES);
            break;
        case CHAR_MARUB:
            unit_trail_set(EFFECT_SPRITE_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_SPRITES);
            break;
        case CHAR_ARUMA: {
            int i = 0;
            Unit *other = units;
            while (i < UNITS) {
                if (other->family == UNIT_ITEM &&
                    other->kind == ITEM_AR_LASER) {
                    unit_trail_set(EFFECT_BAND_TRAIL, other, TRAIL_SET_LET_GO,
                                   0);
                    unit_trail_end(other, TRAIL_BANDS);
                    break;
                }
                i++;
                other++;
            }
            Effect *effect = effects;
            i = 0;
            while (i < EFFECTS) {
                if (effect->kind == EFFECT_ARUMA) {
                    effect_release(effect);
                }
                i++;
                effect++;
            }
            unit_trail_end(unit, TRAIL_BLADE_14);
            unit_trail_end(unit, TRAIL_BLADE_15);
            unit_trail_end(unit, TRAIL_BLADE_16);
            unit_trail_end(unit, TRAIL_BLADE_17);
            break;
        }
        case CHAR_ARUB: {
            int i = 0;
            Unit *other = units;
            while (i < UNITS) {
                if (other->family == UNIT_ITEM &&
                    other->kind == ITEM_AB_LASER) {
                    unit_trail_set(EFFECT_BAND_TRAIL, other, TRAIL_SET_LET_GO,
                                   0);
                    unit_trail_end(other, TRAIL_BANDS);
                    break;
                }
                i++;
                other++;
            }
            Effect *effect = effects;
            i = 0;
            while (i < EFFECTS) {
                if (effect->kind == EFFECT_ARUMA) {
                    effect_release(effect);
                }
                i++;
                effect++;
            }
            unit_trail_end(unit, TRAIL_BLADE_14);
            unit_trail_end(unit, TRAIL_BLADE_15);
            unit_trail_end(unit, TRAIL_BLADE_16);
            unit_trail_end(unit, TRAIL_BLADE_17);
            break;
        }
        case CHAR_S_ARU:
            unit_trail_end(unit, TRAIL_BLADE_14);
            unit_trail_end(unit, TRAIL_BLADE_15);
            unit_trail_end(unit, TRAIL_BLADE_16);
            unit_trail_end(unit, TRAIL_BLADE_17);
            break;
        case CHAR_DOKU: {
            effects_end_on_unit(EFFECT_DOKU_AURA, unit);
            Effect *effect = effects;
            int i = 0;
            while (i < EFFECTS) {
                if (effect->kind == EFFECT_DOKU) {
                    effect_release(effect);
                }
                i++;
                effect++;
            }
            break;
        }
        case CHAR_S_DOK:
            effects_end_on_unit(EFFECT_S_DOK_AURA, unit);
            break;
        case CHAR_DOK_R:
        case CHAR_DOK_L:
            effects_end_on_unit(EFFECT_S_DOK, unit);
            unit_trail_set(EFFECT_BAND_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_BANDS);
            break;
        case CHAR_KAGE:
            effects_end_on_unit(EFFECT_KAGE_GLOW, unit);
            effects_end_on_unit(EFFECT_KAGE_GLOW_26, unit);
            break;
        case CHAR_SOHEI:
            unit_trail_end(unit, TRAIL_SOHEI);
            effects_end_on_unit(EFFECT_SOHEI_MESH, unit);
            unit_skinned_pass_set(unit, 0);
            channels_stop(EFFECT_SOHEI_MAGIC_SOUND);
            break;
        case CHAR_TANK:
            effects_end_on_unit(EFFECT_TANK, unit);
            break;
        case CHAR_HELI:
            effects_end_on_unit(EFFECT_HELI, unit);
            break;
        case CHAR_TRUCK:
            effects_end_on_unit(EFFECT_TRUCK_SHOT, unit);
            break;
        case CHAR_UFO:
            effects_end_on_unit(EFFECT_UFO, unit);
            unit_trail_end(unit, TRAIL_BANDS);
            break;
        case CHAR_CAT:
        case CHAR_G_CAT:
            unit_trail_end(unit, TRAIL_BLADE_18);
            unit_trail_end(unit, TRAIL_BLADE_19);
            break;
        case CHAR_TITAN:
            unit_trail_end(unit, TRAIL_BLADE_18);
            effects_end_on_unit(EFFECT_TITAN_SWORD, unit);
            break;
        case CHAR_DINO:
        case CHAR_WHIPW:
            unit_trail_end(unit, TRAIL_BLADE_18);
            break;
        case CHAR_WHIP:
            unit_trail_set(EFFECT_LINE_TRAIL, unit, TRAIL_SET_LET_GO, 0);
            unit_trail_end(unit, TRAIL_LINES);
            unit_trail_end(unit, TRAIL_BLADE_19);
            break;
        }
        if (last) {
            unit_effect_records_release(unit);
        }
        break;
    }
    unit_trails_end(unit);
    if (last) {
        unit_held_effect_done[unit - units] = HELD_EFFECT_DONE;
        unit_effects_end(unit);
        particle_lists_remove_unit(unit);
    }
    actors_release_unit(unit);
}

void unit_item_effects_end(Unit *unit)
{
    player_item_effects_end(unit);
    switch (unit->kind) {
    case ITEM_NCHAK:
    case ITEM_FLAIL:
    case ITEM_E_NCHAK:
    case ITEM_E_FLAIL:
    case ITEM_E_FLAIL2:
        unit_trail_set(EFFECT_BOTH_ENDS_TRAIL, unit, TRAIL_SET_CLEAR_LIFE, 0);
        unit_trail_set(EFFECT_SECOND_PART_TRAIL, unit, TRAIL_SET_CLEAR_LIFE, 0);
        unit_trail_set(EFFECT_FIRST_PART_TRAIL, unit, TRAIL_SET_CLEAR_LIFE, 0);
        break;
    case ITEM_YOTO:
    case ITEM_YOTO2:
    case ITEM_E_YOTO:
    case ITEM_E_YOTO2:
    case ITEM_YOTO_1:
    case ITEM_YOTO_3:
        effects_end_untimed_on_unit(EFFECT_YOTO, unit);
        unit_trail_set(EFFECT_BLADE_TRAIL, unit, TRAIL_SET_CLEAR_LIFE, 0);
        break;
    default:
        unit_trail_set(EFFECT_BLADE_TRAIL, unit, TRAIL_SET_CLEAR_LIFE, 0);
        break;
    }
}

// stop the player's weapon effects if this item matches the first slot. see
// unit_item_effects_end
void player_item_effects_end(Unit *unit)
{
    if (unit->kind != character_infos[units[0].record].slot_items[0]) {
        return;
    }
    if (unit->kind != ITEM_BOKU) {
        effects_end_on_unit(EFFECT_KATANA_OVERLAY, &units[0]);
        // @bug arithmetic: every weapon overlay particle gets life 0. only this
        // unit's particles are removed. particle_step divides by zero for
        // surviving overlays, leaving nonfinite alpha
        particle_list_set_kind_life(effect_weapon_overlay_particles,
                                    EFFECT_WEAPON_OVERLAY, 0);
    }
    Effect *effect = effects;
    int i = 0;
    while (i < EFFECTS) {
        if (effect->kind == EFFECT_CHARGE_FULL && effect->unit == unit) {
            effect_release(effect);
            screen_overlay_reset();
            channels_stop(EFFECT_CHARGE_SOUND);
            player_charge_filled = 0;
            break;
        }
        i++;
        effect++;
    }
    effect = effects;
    i = 0;
    while (i < EFFECTS) {
        if (effect->kind == EFFECT_CHARGE_RISING && effect->unit == unit) {
            effect_release(effect);
            screen_overlay_reset();
            channels_stop(EFFECT_CHARGE_SOUND);
            break;
        }
        i++;
        effect++;
    }
    effects_end_on_unit(EFFECT_POINT_LIGHT, unit);
    effects_end_on_unit(EFFECT_POINT_LIGHT, &units[0]);
    if (unit->kind != ITEM_BOKU) {
        particle_lists_remove_unit(unit);
    }
    particle_list_remove_effect_unit(trail_particles, unit);
}
