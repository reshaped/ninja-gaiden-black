// the starts of EFFECT_SUMAU and EFFECT_UNAGI_BALL, and of their states

#include <stddef.h>
#include "contact/contact.h"
#include "effect/effect.h"
#include "effect/start.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/unit.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "particle/emit.h"
#include "sound/play.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_sumau_fire_start(Effect *effect, Unit *unit);
void effect_sumau_ball_start(Effect *effect, Unit *unit);
void effect_sumau_burst_start(Effect *effect, Unit *unit);
void effect_sumau_hit_start(Effect *effect, Unit *unit);
void effect_sumau_wave_start(Effect *effect, Unit *unit);
void effect_sumau_pulse_start(Effect *effect, Unit *unit);
void effect_unagi_ball_flight_start(Effect *effect, Unit *unit);
void effect_unagi_ball_hit_start(Effect *effect, Unit *unit);

void effect_sumau_start(Effect *effect, Unit *unit,
                        const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!effect->unit) {
        effect_release(effect);
        return;
    }
    if (effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    effect->sumau_words.state = state;
    // @hack redundant: the state initialisers replace model and life before
    // either is read
    effect->model = effect->unit->model;
    effect->bound = 1;
    effect->animates = 0;
    effect->life = -1;
    vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
    switch (effect->sumau_words.state) {
    case EFFECT_SUMAU_FIRE:
        effect_sumau_fire_start(effect, unit);
        return;
    case EFFECT_SUMAU_BALL:
        effect_sumau_ball_start(effect, unit);
        return;
    case EFFECT_SUMAU_BURST:
        effect_sumau_burst_start(effect, unit);
        return;
    case EFFECT_SUMAU_HIT:
        effect_sumau_hit_start(effect, unit);
        return;
    case EFFECT_SUMAU_WAVE:
        effect_sumau_wave_start(effect, unit);
        return;
    case EFFECT_SUMAU_PULSE:
        effect_sumau_pulse_start(effect, unit);
        return;
    default:
        effect_release(effect);
        return;
    }
}

void effect_sumau_fire_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else if (!carrier->model) {
        effect_release(effect);
    } else {
        effect->unit = carrier;
        effect->other = unit;
        effect->model = carrier->model;
        // @hack redundant: effect_reset already cleared throwing and words[2]
        effect->sumau_fire_words.throwing = 0;
        effect->words[2] = 0;
        effect->life = -1;
        vector_set(&effect->sumau_fire.scale, 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set_xyz(&effect->sumau_fire.scale, 2.5F, 2.5F, 1.0F);
        vector_set_xyz(&effect->sumau_fire.throw_offset, 0.0F, 1.5F, 0.05F);
        vector_set_xyz(&effect->sumau_fire.aim_offset, 0.0F, 1.35F, 0.8F);
    }
}

#define EFFECT_SUMAU_BALL_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SUMAU, 3)

void effect_sumau_ball_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
        return;
    }
    effect->unit = carrier;
    effect->other = unit;
    effect->model = carrier->model;
    effect->sumau_ball_words.followed_move = unit->move;
    effect->life = -1;
    vector_set(&effect->sumau_ball.scale, 0.9F, 0.9F, 0.9F, 1.0F);
    vector_set(&effect->sumau_ball.second_scale, 0.9F, 0.9F, 0.9F, 1.0F);
    effect->sumau_ball.full_scale = effect->sumau_ball.scale.x;
    effect->sumau_ball.full_second_scale = effect->sumau_ball.second_scale.x;
    effect_sound(EFFECT_SUMAU, EFFECT_SUMAU_BALL_SOUND,
                 &effect->other->positions[0], effect->other - units, 0);
}

#define EFFECT_SUMAU_RUMBLE_KIND 0xf4
#define EFFECT_SUMAU_RUMBLE_PRIORITY 5
#define EFFECT_SUMAU_BURST_SOUND                                               \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SUMAU, 4)

void effect_sumau_burst_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    // @hack redundant: the position, as effect_start copied it
    floats3_copy(&effect->position.x, unit->position);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
        return;
    }
    // @hack spelling: store throws_rising before model, then rise_end_age after
    // flash_steps, out of record order
    effect->unit = carrier;
    effect->other = unit;
    effect->sumau_burst_words.throws_rising = 1;
    effect->model = carrier->model;
    effect->life = 90;
    effect->sumau_burst_words.first_scale_steps = 30;
    vector_set(&effect->sumau_burst.first_scale, 1.5F, 1.5F, 1.5F, 1.0F);
    effect->sumau_burst_words.second_scale_steps = 40;
    vector_set(&effect->sumau_burst.second_scale, 1.5F, 1.5F, 1.5F, 1.0F);
    effect->sumau_burst_words.scatter_end_age = 10;
    effect->sumau_burst_words.node_throw_end_age = 10;
    effect->sumau_burst_words.flash_steps = 10;
    effect->sumau_burst_words.rise_end_age = 12;
    vector_set(&effect->sumau_burst.flash_scale, 1.5F, 1.5F, 1.5F, 1.0F);
    rumble_request_set(player_pads[0], EFFECT_SUMAU_RUMBLE_KIND,
                       EFFECT_SUMAU_RUMBLE_PRIORITY, unit - units,
                       unit->position);
    effect_sound(EFFECT_SUMAU, EFFECT_SUMAU_BURST_SOUND, &effect->position,
                 effect->other - units, 0);
}

void effect_sumau_hit_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
        return;
    }
    effect->unit = carrier;
    effect->other = unit;
    effect->model = carrier->model;
    // @hack redundant: the item's move, which nothing reads
    effect->words[1] = unit->move;
    effect->life = 20;
}

#define EFFECT_SUMAU_WAVE_SOUND                                                \
    BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_SUMAU, 0x18)

void effect_sumau_wave_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
        return;
    }
    effect->unit = carrier;
    effect->other = unit;
    effect->model = carrier->model;
    effect->sumau_wave_words.unk_2 = unit->move;
    // @hack redundant: glowing cleared, as effect_reset left it
    effect->sumau_wave_words.glowing = 0;
    effect->life = -1;
    effect_sound(EFFECT_SUMAU, EFFECT_SUMAU_WAVE_SOUND, &carrier->positions[0],
                 carrier - units, 0);
}

void effect_sumau_pulse_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    short meshes[] = {0x61, 0x62};
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else if (!carrier->model) {
        effect_release(effect);
    } else {
        effect->other = unit;
        effect->unit = carrier;
        effect->model = carrier->model;
        effect->sumau_pulse_words.start_move = unit->move;
        // @hack redundant: words[2] cleared, as effect_reset left it
        effect->words[2] = 0;
        effect->life = 60;
        for (size_t i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            effect->nodes[i] = model_node_add(effect->model, meshes[i]);
        }
    }
}

void effect_unagi_ball_start(Effect *effect, Unit *unit,
                             const unsigned short *variant)
{
    unsigned short state = *variant;
    // @hack redundant: the test of unit, which effect_start never hands null
    if (!effect->unit) {
        effect_release(effect);
    } else if (effect->unit->family == UNIT_NO_FAMILY) {
        effect_release(effect);
    } else {
        effect->unagi_ball_words.state = state;
        effect->model = effect->unit->model;
        effect->bound = 1;
        effect->animates = 0;
        effect->life = -1;
        vector_set(&effect->color, 1.0F, 1.0F, 1.0F, 1.0F);
        switch (effect->unagi_ball_words.state) {
        case EFFECT_UNAGI_BALL_FLIGHT:
            effect_unagi_ball_flight_start(effect, unit);
            return;
        case EFFECT_UNAGI_BALL_HIT:
            effect_unagi_ball_hit_start(effect, unit);
            return;
        // @hack redundant: case 2, which the default's release covers
        case 2:
            effect_release(effect);
            return;
        default:
            effect_release(effect);
            return;
        }
    }
}

#define EFFECT_UNAGI_BALL_FLIGHT_SOUND                                         \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UNAGI, 0x12) |               \
     SOUND_CUT_BY_HIT)

void effect_unagi_ball_flight_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (carrier->family == UNIT_NO_FAMILY) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
        return;
    }
    effect->unit = carrier;
    effect->other = unit;
    effect->model = carrier->model;
    effect->unagi_ball_words.item_move = unit->move;
    // @hack redundant: life, as effect_unagi_ball_start stored it
    effect->life = -1;
    vector_set(&effect->unagi_ball.ball_scale, 0.5F, 0.5F, 0.5F, 1.0F);
    vector_set(&effect->unagi_ball.throw_scale, 0.5F, 0.5F, 0.5F, 1.0F);
    effect->unagi_ball.grown_ball_scale = effect->unagi_ball.ball_scale.x;
    effect->unagi_ball.grown_throw_scale = effect->unagi_ball.throw_scale.x;
    effect_sound(EFFECT_UNAGI_BALL, EFFECT_UNAGI_BALL_FLIGHT_SOUND,
                 &unit->positions[0], carrier - units, 0);
}

#define EFFECT_UNAGI_BALL_HIT_SOUND                                            \
    (BANK_SOUND_NUMBER(SOUND_BANK_CHARACTER, CHAR_UNAGI, 0x13) |               \
     SOUND_CUT_BY_HIT)

void effect_unagi_ball_hit_start(Effect *effect, Unit *unit)
{
    ContactStrike *slots = units[0].contacts[0].strikes;
    // @bug memory: the loop reads CONTACT_STRIKES_SEARCHED slots, where strikes
    // has CONTACT_STRIKES. slots[4] to [7] lie over pairs[0] to pairs[5], and a
    // byte of those reads as used. the burst then stands at a point read from a
    // pair's bytes
    for (int i = 0; i < CONTACT_STRIKES_SEARCHED; i++) {
        if (slots[i].used) {
            vector_copy3(&effect->position, &slots[i].point);
            effect_body_puffs_emit_burst(unit, &effect->position.x, 0.4F, 32);
            effect_sound(EFFECT_UNAGI_BALL, EFFECT_UNAGI_BALL_HIT_SOUND,
                         &effect->position, unit - units, 0);
            effect_release(effect);
            return;
        }
    }
    // @bug logic: with no active slot, the effect stays idle and occupies a
    // pool entry until the unit disappears or ends the effect
}
