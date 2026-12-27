// settings for scenes and EFFECT_SYURI_TRAIL, and the EFFECT_WARP variant

#include "effect/kinds.h"
#include "effect/decal.h"
#include "effect/effect.h"
#include "effect/request.h"
#include "game/play.h"

void effect_sound_setting_set(unsigned char kind, unsigned char value);
void decals_age_set(unsigned char kind, unsigned char value);
void effect_settings_reset(unsigned char kind, unsigned char value);

void effect_settings_set(unsigned char kind, unsigned char group,
                         unsigned char value)
{
    switch (group) {
    case EFFECT_SETTINGS_SOUND:
        effect_sound_setting_set(kind, value);
        break;
    case EFFECT_SETTINGS_DECALS_AGE:
        decals_age_set(kind, value);
        break;
    case EFFECT_SETTINGS_RESET:
        effect_settings_reset(kind, value);
        break;
    case EFFECT_SETTINGS_SYURI_COPIES_ON:
        if (kind == 0x1e) {
            effect_syuri_copies_on = value;
        }
        break;
    }
}

void effect_sound_setting_set(unsigned char kind, unsigned char value)
{
    switch (kind) {
    case EFFECT_SHELL_CASING:
        effect_shell_casing_sound_on = value;
        break;
    case EFFECT_BLADE_SPARKS:
        effect_blade_sparks_sound_on = value;
        break;
    case EFFECT_UNIT_IN_WATER:
        water_sounds_on = value;
        break;
    case EFFECT_BULLET_HIT:
        effect_bullet_hit_sound_on = value;
        break;
    }
}

void decals_age_set(unsigned char kind, unsigned char value)
{
    switch (kind) {
    case 0:
    case EFFECT_BLOOD:
    case EFFECT_BLOOD_2C:
    case EFFECT_DECAL_2D:
    case EFFECT_BLOOD_36:
    case EFFECT_DECAL_37:
    case EFFECT_BLOOD_CC:
    case EFFECT_DECAL_CD:
        decals_age = value;
        break;
    }
}

void effect_settings_reset(unsigned char kind, unsigned char value)
{
    if (value == 1) {
        effect_shell_casing_sound_on = 1;
        effect_blade_sparks_sound_on = 1;
        water_sounds_on = 1;
        effect_bullet_hit_sound_on = 1;
        decals_age = 1;
        effect_syuri_copies_on = 0;
    }
}

bool effect_warp_variant_set(unsigned char kind, unsigned char variant)
{
    if (world_paused) {
        return false;
    }
    if (effects_held) {
        return false;
    }
    // @hack link: effect steps alongside i, though &effects[i] gives the same
    // element. the extra pointer keeps this function out of line in
    // object_drive_warp_effect
    Effect *effect = effects;
    for (int i = 0; i < EFFECTS; i++, effect++) {
        // @hack redundant: kind, which never changes, tested at every effect
        if (effect->used && kind == effect->kind && kind == EFFECT_WARP) {
            effect->variant = variant;
        }
    }
    return true;
}
