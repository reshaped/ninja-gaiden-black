#include "character/info.h"
#include "collision/probe.h"
#include "contact/contact.h"
#include "event/template.h"
#include "game/play.h"
#include "game/world.h"
#include "item/info.h"
#include "item/inventory.h"
#include "item/left.h"
#include "map/map.h"
#include "map/room.h"
#include "math/matrix.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "save/watched_totals.h"
#include "system/compiler.h"
#include "unit/create.h"
#include "unit/kinds.h"
#include "unit/remove.h"
#include "unit/unit.h"

#define PICKUP_NOTICE_TIME 300

// vertical probe distances in world units
#define LEFT_ITEM_PROBE_ABOVE 1.0F
#define LEFT_ITEM_PROBE_BELOW 10.0F

void pickup_award(Unit *unit, ItemInfo *info);

// set alongside pickup_notice_shown but never read
unsigned short pickup_notice_kind;
int pickup_notice_timer;

void player_pickups_award(void)
{
    for (int i = 0; i < CONTACT_PAIRS; i++) {
        ContactPair *pair = &units[0].contacts[0].pairs[i];
        if (!pair->used) {
            continue;
        }
        Unit *unit = &units[pair->other];
        if (unit->family != UNIT_ITEM ||
            unit->move_subclass != ITEM_SUBCLASS_NO_STRIKE) {
            continue;
        }
        ItemInfo *info = &item_infos[unit->record];
        if (info->side != SIDE_NEUTRAL) {
            continue;
        }
        pickup_notice_kind = unit->kind;
        pickup_notice_shown = 1;
        pickup_notice_timer = PICKUP_NOTICE_TIME;
        pickup_award(unit, info);
        unit_remove_item(pair->other, unit);
    }
}

void pickup_award(Unit *unit, ItemInfo *info)
{
    switch (unit->kind) {
    case ITEM_RECOVER: {
        CharacterInfo *player = &character_infos[0];
        unsigned short amount = info->damage;
        for (int i = 0; i < HEALTH_WORDS; i++) {
            if (player->health[i] != HEALTH_UNUSED) {
                player->health[i] += amount;
                if (player->health[i] <= player->health_max[i]) {
                    break;
                }
                // @bug arithmetic: health_max - health makes excess healing
                // negative. the next active health word loses the excess. if
                // that word underflows, the cap can refill it
                amount = player->health_max[i] - player->health[i];
                player->health[i] = player->health_max[i];
            }
        }
        player->health_total = 0;
        // @bug arithmetic: each unused word adds HEALTH_UNUSED (0xffff),
        // subtracting 1 from the 16-bit total
        for (int i = 0; i < HEALTH_WORDS; i++) {
            player->health_total += player->health[i];
        }
        if (player->health_total > player->health_max_total) {
            player->health_total = player->health_max_total;
        }
        player->points += info->damage;
        if (player->points > player->points_max) {
            player->points = player->points_max;
        }
        watched_changed[WATCHED_PLAYER_HEALTH_TOTAL] = 1;
        watched_changed[WATCHED_PLAYER_HEALTH] = 1;
        watched_changed[WATCHED_PLAYER_POINTS] = 1;
        break;
    }
    case ITEM_KEY:
    case ITEM_SYURI3:
    case ITEM_S_BOX1:
    case ITEM_S_BOX2:
        inventory_add(unit->kind, 1);
        break;
    }
}

void left_item_make(Unit *unit)
{
    unsigned short kind = unit->kind;
    if (map_updating || !room_is_ready(unit->room) ||
        (template_family_mask & (1 << UNIT_ITEM)) ||
        (unit->family == UNIT_CHARACTER &&
         character_infos[unit->record].health_total)) {
        return;
    }
    // @hack redundant: unnecessary memory barrier
    _ReadWriteBarrier();
    for (int i = 0; i < LEFT_ITEMS; i++) {
        LeftItem *left = &left_items[i];
        if (left->used != 1) {
            continue;
        }
        // @hack spelling: bind promoted copies to references and split the
        // comparison instead of testing family, kind and number together
        const unsigned char &family = +unit->family;
        if (family != left->family || kind != left->kind) {
            continue;
        }
        const unsigned char &number = +unit->number;
        if (number != left->number) {
            continue;
        }
        unit_reset(&template_unit);
        item_info_clear(&template_item_info);
        template_unit.family = UNIT_ITEM;
        template_unit.kind = left->item;
        template_unit.number = unit_free_number(UNIT_ITEM, left->item);
        vector_copy(&template_unit.positions[0], &unit->positions[0]);
        matrix_copy(&template_unit.matrices[0], &unit->matrices[0]);
        Vector *at = &template_unit.positions[0];
        Vector from;
        Vector to;
        Vector point;
        Vector normal;
        point_set(&from, at->x, at->y + LEFT_ITEM_PROBE_ABOVE, at->z);
        point_set(&to, at->x, at->y - LEFT_ITEM_PROBE_BELOW, at->z);
        if (probe_segment(0, &from.x, &to.x, &point, &normal, 0, 0)) {
            vector_copy(&template_unit.positions[0], &point);
            // use the surface normal as up. find its largest component by
            // magnitude and choose the next axis in cyclic x, y, z order to
            // avoid a zero cross product
            int most = AXIS_X;
            float along_x = ABS(normal.x);
            float along_y = ABS(normal.y);
            float along_z = ABS(normal.z);
            if (along_y > along_x) {
                most = along_y > along_z ? AXIS_Y : AXIS_Z;
            } else if (along_z > along_x) {
                most = along_z > along_y ? AXIS_Z : AXIS_Y;
            }
            Vector axis;
            switch (most) {
            case AXIS_X:
                vector_set(&axis, 0.0F, 1.0F, 0.0F, 1.0F);
                break;
            case AXIS_Y:
                vector_set(&axis, 0.0F, 0.0F, 1.0F, 1.0F);
                break;
            default:
                vector_set(&axis, 1.0F, 0.0F, 0.0F, 1.0F);
                break;
            }
            Vector forward;
            Vector side;
            vector_normalize(&normal, &normal);
            vector_cross(&forward, &axis, &normal);
            vector_cross(&side, &normal, &forward);
            vector_copy((Vector *)&template_unit.matrices[0].m[0], &side);
            vector_copy((Vector *)&template_unit.matrices[0].m[4], &normal);
            vector_copy((Vector *)&template_unit.matrices[0].m[8], &forward);
            template_unit.matrices[0].m[12] = 0.0F;
            template_unit.matrices[0].m[13] = 0.0F;
            template_unit.matrices[0].m[14] = 0.0F;
            template_unit.matrices[0].m[15] = 1.0F;
        }
        // @bug logic: without a stage, item_unit_make ignores
        // template_unit.room and uses the room at the item's position if any
        template_unit.room = unit->room;
        template_item_info.side = SIDE_NEUTRAL;
        unit_create_item(&template_unit, &template_item_info);
        left->used = 0;
        return;
    }
}
