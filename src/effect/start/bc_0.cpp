// the start of EFFECT_KOTEI_SPIN

#include <stddef.h>
#include "effect/effect.h"
#include "effect/start.h"
#include "item/unit.h"
#include "math/vector.h"
#include "model/model.h"
#include "model/node.h"
#include "unit/kinds.h"
#include "unit/unit.h"

void effect_kotei_spin_start(Effect *effect, Unit *unit)
{
    Unit *carrier = item_unit_carrier_or_owner(unit);
    if (!carrier) {
        effect_release(effect);
        return;
    }
    if (!carrier->model) {
        effect_release(effect);
    } else {
        effect->unit = carrier;
        effect->other = unit;
        // @hack redundant: life, as effect_kotei_start stored it
        effect->life = -1;
        effect->model = carrier->model;
        // @hack redundant: late_shown cleared, as effect_reset left it
        effect->kotei_words.late_shown = 0;
        effect->kotei_words.phase = EFFECT_KOTEI_GROWING;
        effect->kotei_words.early_shown = 1;
        vector_set(&effect->kotei.early_scale, 1.0F, 1.0F, 1.0F, 1.0F);
        vector_set(&effect->kotei.late_scale, 2.0F, 2.0F, 2.0F, 1.0F);
        effect->kotei.turn = 0.0F;
        effect->kotei.counter_turn = 0.0F;
        effect->kotei.first_alpha = 1.0F;
        effect->kotei.second_alpha = 1.0F;
        short meshes[] = {0x31, 0x32, 0x3a, 0x3b, 0x36,
                          0x37, 0x38, 0x39, 0x33, 0x34};
        for (size_t i = 0; i < sizeof meshes / sizeof meshes[0]; i++) {
            effect->nodes[i] = model_node_add(effect->model, meshes[i]);
        }
        for (int i = 0; i < UNITS; i++) {
            Unit *another = &units[i];
            if (another->family == UNIT_ITEM &&
                (another->kind == ITEM_KO_LASER ||
                 another->kind == ITEM_KO_RING ||
                 another->kind == ITEM_KO_WATER) &&
                another != unit) {
                // @bug logic: finding another ITEM_KO_LASER, ITEM_KO_RING or
                // ITEM_KO_WATER changes nothing. late_shown holds 0 already,
                // and the update sets it whether or not one is found
                effect->kotei_words.late_shown = 0;
                return;
            }
        }
    }
}
