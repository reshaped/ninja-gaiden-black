#include "character/info.h"
#include "character/move.h"
#include "character/vitals.h"
#include "file/rows.h"
#include "game/frame.h"
#include "game/requests.h"
#include "item/file.h"
#include "item/inventory.h"
#include "item/table.h"
#include "item/use.h"
#include "save/saved_game.h"
#include "sound/play.h"
#include "sound/table.h"
#include "unit/unit.h"

// underwater, the player loses one unit of air every AIR_STEPS + 1 steps.
// floating restores AIR_FILL per step. the warning sounds when air drops to
// AIR_WARNING. at zero air it repeats every AIR_OUT_WARNING_STEPS and drowning
// drains a full health bar over AIR_OUT_SECONDS
#define AIR_STEPS 24.0F
#define AIR_FILL 2
#define AIR_WARNING 20
#define AIR_WARNING_SOUND 0x6b
#define AIR_OUT_WARNING_STEPS 60.0F
#define AIR_OUT_SECONDS 10

#define KIND_WORDS_END 0xffff // the kind that ends the ItemKindWords

struct ItemKindWord {
    unsigned short kind;
    unsigned short word;
};

// indices into player_item_timers
enum PlayerItemTimer {
    TIMER_HEALTH_GAIN,
    TIMER_POINTS_GAIN,
    TIMER_HEALTH_LOSS,
    TIMER_AIR
};

int inventory_spend_pending(void)
{
    int emptied = 0;
    InventoryEntry *entry = saved_game.inventory;
    for (int i = 0; i < INVENTORY_ENTRIES; entry++, i++) {
        if (inventory_pending.item == entry->item) {
            if (inventory_add(inventory_pending.item,
                              -inventory_pending.amount) == 0) {
                emptied = 1;
            }
            break;
        }
    }
    inventory_pending.item = ITEM_NONE;
    inventory_pending.amount = 0;
    return emptied;
}

unsigned short item_word_for_unit(unsigned char unit, unsigned short id)
{
    unsigned short word = ITEM_WORD_NONE;
    int *offsets;
    int item = id;
    if (item_count > item) {
        ModelFile *head = (ModelFile *)kind_file_address(
            FILE_KEY_NONE, UNIT_ITEM, item, 0, UNIT_ROW_FILE);
#ifdef NGB_ARM64
        offsets =
            head ? (int *)pack_entry(&head->pack, ITEM_FILE_MODEL_SECTION) : 0;
#else
        offsets = head ? ((int **)((char *)head +
                                   head->pack.offsets))[ITEM_FILE_MODEL_SECTION]
                       : 0;
#endif
    } else {
        offsets = 0;
    }
    if (offsets) {
        offsets = item_file_offsets(id);
        // @hack redundant: the code clears found again when there are no
        // offsets, then copies it into pair. pair alone can hold the result
        ItemKindWord *found = 0;
        if (!offsets) {
            found = 0;
        } else if (offsets[ITEM_FILE_KIND_WORDS]) {
            found = (ItemKindWord *)((char *)offsets +
                                     offsets[ITEM_FILE_KIND_WORDS]);
        }
        ItemKindWord *pair = found;
        if (pair) {
            for (; pair->kind != KIND_WORDS_END; pair++) {
                if (pair->kind == units[unit].kind) {
                    word = pair->word;
                    break;
                }
            }
        }
    }
    return word;
}

// what player_items_timing writes: a use's period, then its amount
#define TIMING_PERIOD 0
#define TIMING_AMOUNT 1

void player_item_timers_step(void)
{
    Unit *player = &units[0];
    if (character_infos[player->record].health_total <= 0) {
        return;
    }
    unsigned short timing[2];
    if (player_items_timing(timing, ITEM_USE_HEALTH_GAIN)) {
        if (player_item_timers[TIMER_HEALTH_GAIN] < timing[TIMING_PERIOD]) {
            player_item_timers[TIMER_HEALTH_GAIN] += frame_step;
        } else {
            player_item_timers[TIMER_HEALTH_GAIN] = 0.0F;
            if (unit_health_add(player, 0, timing[TIMING_AMOUNT])) {
                unit_down_unless_revived(player);
            }
        }
    }
    if (player_items_timing(timing, ITEM_USE_POINTS_GAIN)) {
        if (player_item_timers[TIMER_POINTS_GAIN] < timing[TIMING_PERIOD]) {
            player_item_timers[TIMER_POINTS_GAIN] += frame_step;
        } else {
            player_item_timers[TIMER_POINTS_GAIN] = 0.0F;
            unit_points_add(player, timing[TIMING_AMOUNT]);
        }
    }
    if (player_items_timing(timing, ITEM_USE_HEALTH_LOSS)) {
        if (player_item_timers[TIMER_HEALTH_LOSS] < timing[TIMING_PERIOD]) {
            player_item_timers[TIMER_HEALTH_LOSS] += frame_step;
        } else {
            player_item_timers[TIMER_HEALTH_LOSS] = 0.0F;
            unsigned short health =
                character_infos[player->record].health_total;
            if (health > 1) {
                int loss = timing[TIMING_AMOUNT] >= health
                               ? 1 - health
                               : -timing[TIMING_AMOUNT];
                if (unit_health_add(player, 0, loss)) {
                    unit_down_unless_revived(player);
                }
            }
        }
    }
    if (inventory_has_use(ITEM_USE_AIR)) {
        saved_game.air = AIR_FULL;
        return;
    }
    if (player->move_class == MOVE_CLASS_UNDERWATER) {
        if (!saved_game.air) {
            float loss = 1.0F;
            if (steps_per_second) {
                loss = (float)character_infos[player->record].health_max_total /
                       (steps_per_second * AIR_OUT_SECONDS);
            }
            player_drain_fraction += loss;
            int whole = (int)player_drain_fraction;
            player_drain_fraction -= whole;
            unit_health_add(player, 0, -whole);
            if (player_item_timers[TIMER_AIR] >= AIR_OUT_WARNING_STEPS) {
                sound_start(sound_pick_variant(AIR_WARNING_SOUND), 0, 0,
                            &player->positions[0]);
                player_item_timers[TIMER_AIR] = 0.0F;
            }
            player_item_timers[TIMER_AIR] += frame_step;
        } else {
            if (player_item_timers[TIMER_AIR] >= AIR_STEPS) {
                player_item_timers[TIMER_AIR] = 0.0F;
                // @hack redundant: the lowered air is clamped at 0, but an air
                // above 0 cannot drop below 0 by losing 1, so saved_game.air--
                // gives the same result
                int air = saved_game.air - 1;
                saved_game.air = air < 0 ? 0 : air;
                // @hack type: compare the air with AIR_WARNING as a float. the
                // int test is saved_game.air == AIR_WARNING
                if (AIR_WARNING == (float)saved_game.air) {
                    sound_start(sound_pick_variant(AIR_WARNING_SOUND), 0, 0,
                                &player->positions[0]);
                }
            } else {
                player_item_timers[TIMER_AIR] += frame_step;
            }
            player_drain_fraction = 0.0F;
        }
    } else if (player->move_class == MOVE_CLASS_AFLOAT) {
        int air = saved_game.air + AIR_FILL;
        saved_game.air = air < AIR_FULL ? air : AIR_FULL;
        player_item_timers[TIMER_AIR] = 0.0F;
        player_drain_fraction = 0.0F;
        channels_stop(AIR_WARNING_SOUND);
    } else {
        player_item_timers[TIMER_AIR] = 0.0F;
        player_drain_fraction = 0.0F;
        saved_game.air = AIR_FULL;
    }
}
