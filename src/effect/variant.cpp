// the variants a unit's kind picks for EFFECT_DEFEAT, 0x80 and EFFECT_BLOOD

#include "effect/start.h"

UnitKindVariant effect_defeat_variants[59] = {
#include "effect/variant/effect_defeat_variants.inc"
};

UnitKindVariantScale effect_80_variants[29] = {
#include "effect/variant/effect_80_variants.inc"
};

UnitKindVariant effect_blood_variants[69] = {
#include "effect/variant/effect_blood_variants.inc"
};

UnitKindVariant *effect_defeat_variant_find(unsigned short unit_kind)
{
    UnitKindVariant *entry = effect_defeat_variants;
    if (unit_kind >= UNIT_KIND_END) {
        return 0;
    }
    for (; entry->unit_kind != UNIT_KIND_END; entry++) {
        if (unit_kind == entry->unit_kind) {
            return entry;
        }
    }
    return entry;
}

UnitKindVariantScale *effect_80_variant_find(unsigned short unit_kind)
{
    UnitKindVariantScale *entry = effect_80_variants;
    if (unit_kind >= UNIT_KIND_END) {
        return 0;
    }
    for (; entry->unit_kind != UNIT_KIND_END; entry++) {
        if (unit_kind == entry->unit_kind) {
            return entry;
        }
    }
    return entry;
}

UnitKindVariant *effect_blood_variant_find(unsigned short unit_kind)
{
    UnitKindVariant *entry = effect_blood_variants;
    if (unit_kind >= UNIT_KIND_END) {
        return 0;
    }
    for (; entry->unit_kind != UNIT_KIND_END; entry++) {
        if (unit_kind == entry->unit_kind) {
            return entry;
        }
    }
    return entry;
}
