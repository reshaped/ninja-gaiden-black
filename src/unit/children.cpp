#include "character/info.h"
#include "game/world.h"
#include "item/info.h"
#include "item/placement.h"
#include "item/unit.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "object/info.h"
#include "object/object.h"
#include "unit/create.h"
#include "unit/place.h"
#include "unit/unit.h"

// leave *side unchanged for objects
static inline void side_take(unsigned char *side, unsigned char index)
{
    if (units[index].family == UNIT_CHARACTER) {
        *side = character_infos[units[index].record].side;
    } else if (units[index].family == UNIT_ITEM) {
        *side = item_infos[units[index].record].side;
    }
}

static inline void child_turn(int x, int y, int z)
{
    matrix_rotate_z(z);
    matrix_rotate_y(y);
    matrix_rotate_x(x);
}

Unit child_template;

CharacterInfo child_character_info;

ItemInfo child_item_info;

ObjectInfo child_object_info;

void unit_children_make(unsigned char index, Unit *parent, int *children)
{
    int *entry = children;
    if (!entry) {
        return;
    }
    // offsets and rotations are relative to the parent part. angles use
    // 65536ths of a turn. unk_c and w are stored but never read. skip the last
    // word of each entry
    // @hack spelling: read the first entry separately instead of using a for
    // loop
    unsigned char family;
    unsigned short kind;
    unsigned char part;
    unsigned char unk_c;
    float x;
    float y;
    float z;
    float w;
    int turn_x;
    int turn_y;
    int turn_z;
    family = (unsigned char)*entry++;
    kind = (unsigned short)*entry++;
    part = (unsigned char)*entry++;
    unk_c = (unsigned char)*entry++;
    x = *(float *)entry++;
    y = *(float *)entry++;
    z = *(float *)entry++;
    w = *(float *)entry++;
    turn_x = *entry++;
    turn_y = *entry++;
    turn_z = *entry++;
    entry++;
    while (family != UNIT_NO_FAMILY) {
        unit_reset(&child_template);
        child_template.family = family;
        child_template.kind = kind;
        child_template.number = unit_free_number(family, kind);
        // @hack redundant: room is set again after stage
        child_template.room = parent->room;
        vector_copy(&child_template.positions[0], &parent->positions[0]);
        child_template.stage = parent->stage;
        child_template.room = parent->room;
        unsigned char created;
        if (family == UNIT_CHARACTER) {
            unsigned char record;
            if (!unit_place_find(child_template.family, child_template.kind,
                                 child_template.number, &created, &record)) {
                return;
            }
            character_info_reset(&child_character_info);
            child_template.record = record;
            child_character_info.side = SIDE_FOE;
            side_take(&child_character_info.side, index);
            unit_create_character(created, &child_template,
                                  &child_character_info);
            unit_character_items_equip(created);
            matrix_push_base();
            matrix_translate_xyz_inline(x, y, z);
            child_turn(turn_x, turn_y, turn_z);
            __declspec(align(16)) Matrix placed;
            matrix_current_get(&placed);
            matrix_stack_pop();
            unit_hang_from(created, index, part, &placed);
            units[created].unk_27a6 = unk_c;
            units[created].hung_on = index;
        } else if (family == UNIT_OBJECT) {
            child_object_info.used = 0;
            child_object_info.info_byte = 0;
            child_object_info.part_count = 0;
            created = unit_create_object(&child_template, &child_object_info);
            ObjectPlacement placement;
            floats4_set(placement.position_floats, x, y, z, w);
            placement.kind = unk_c;
            placement.unit = created;
            placement.carrier = index;
            placement.part = part;
            matrix_push_base();
            child_turn(turn_x, turn_y, turn_z);
            matrix_current_get(&placement.matrix);
            matrix_pop(1);
            // @bug memory: failed creation returns UNITS. object_attach and the
            // store to hung_on then write past the array
            object_attach(&placement);
            units[created].hung_on = index;
        } else if (family == UNIT_ITEM) {
            child_item_info.in_use = 0;
            child_item_info.side = SIDE_NEUTRAL;
            child_item_info.info_byte = 0;
            child_item_info.damage = 0;
            child_item_info.damage_scale = 1.0F;
            child_item_info.part_count = 0;
            side_take(&child_item_info.side, index);
            created = unit_create_item(&child_template, &child_item_info);
            ItemPlacement placement;
            floats4_set(placement.position_floats, x, y, z, w);
            placement.item = unk_c;
            placement.unit = created;
            placement.hang_carrier = index;
            placement.hang_part = part;
            matrix_push_base();
            child_turn(turn_x, turn_y, turn_z);
            matrix_current_get(&placement.matrix);
            matrix_pop(1);
            // @bug memory: failed creation returns UNITS. item_unit_hang_placed
            // and the store to hung_on then write past the array
            item_unit_hang_placed(&placement);
            units[created].hung_on = index;
        }
        family = (unsigned char)*entry++;
        kind = (unsigned short)*entry++;
        part = (unsigned char)*entry++;
        unk_c = (unsigned char)*entry++;
        x = *(float *)entry++;
        y = *(float *)entry++;
        z = *(float *)entry++;
        w = *(float *)entry++;
        turn_x = *entry++;
        turn_y = *entry++;
        turn_z = *entry++;
        entry++;
    }
}

unsigned char unit_hang_in_place(unsigned char family, unsigned short kind,
                                 unsigned char number, unsigned char part,
                                 unsigned char index)
{
    if (index >= UNITS) {
        return UNITS;
    }
    unsigned char unit_family = units[index].family;
    if (unit_family == UNIT_NO_FAMILY) {
        return UNITS;
    }
    // @bug logic: rejecting characters before the character branch prevents
    // maps from attaching characters to carriers
    if (unit_family == UNIT_CHARACTER) {
        return UNITS;
    }
    if (unit_family == UNIT_ITEM && family == UNIT_ITEM) {
        return UNITS;
    }
    unsigned char carrier;
    for (carrier = 0; carrier < UNITS; carrier++) {
        Unit *other = &units[carrier];
        if (family == other->family && kind == other->kind &&
            number == other->number) {
            break;
        }
    }
    if (carrier >= UNITS) {
        return carrier;
    }
    Unit *unit = &units[index];
    Unit *carrying = &units[carrier];
    // world transform of the attachment point and its inverse
    matrix_push_base();
    matrix_translate(carrying->position);
    matrix_product(&matrix_current, &carrying->matrices[0], &matrix_current);
    if (part != UNIT_WHOLE && carrying->part_used[part] == 1) {
        matrix_product(&matrix_current,
                       &carrying->matrices[UNIT_OWN_MATRICES + part],
                       &matrix_current);
    }
    // @hack redundant: unused matrix copy in part_space
    __declspec(align(16)) Matrix part_space;
    matrix_current_get(&part_space);
    matrix_invert_rigid();
    __declspec(align(16)) Matrix inverse;
    matrix_current_get(&inverse);
    matrix_pop(1);
    // position and rotation relative to the attachment point
    matrix_push(&inverse);
    Vector position;
    matrix_current_transform_point(&position.x, unit->position);
    matrix_pop(1);
    matrix_push_base();
    __declspec(align(16)) Matrix turn;
    matrix_current_get(&turn);
    matrix_copy_rotation(matrix_current.m, unit->matrices[0].m);
    // @bug logic: placement applies this rotation before the part's rotation.
    // it needs unit rotation times inverse part rotation. the reversed product
    // changes orientation unless the rotations commute
    matrix_multiply_rotation(matrix_current.m, matrix_current.m, inverse.m);
    matrix_copy_rotation(turn.m, matrix_current.m);
    matrix_pop(1);
    if (unit->family == UNIT_CHARACTER) {
        matrix_push_base();
        matrix_translate(&position.x);
        matrix_product(&matrix_current, &turn, &matrix_current);
        __declspec(align(16)) Matrix placed;
        matrix_current_get(&placed);
        matrix_pop(1);
        unit_hang_from(index, carrier, part, &placed);
        unit->unk_27a6 = 0;
        unit->hung_on = carrier;
        return carrier;
    }
    if (unit->family == UNIT_OBJECT) {
        ObjectPlacement placement;
        vector_copy(&placement.position, &position);
        placement.kind = 0;
        placement.unit = index;
        placement.carrier = carrier;
        placement.part = part;
        matrix_copy(&placement.matrix, &turn);
        object_attach(&placement);
        unit->hung_on = carrier;
        return carrier;
    }
    if (unit->family == UNIT_ITEM) {
        ItemInfo *info = &item_infos[unit->record];
        ItemPlacement placement;
        vector_copy(&placement.position, &position);
        placement.item = 0;
        placement.unit = index;
        placement.hang_carrier = carrier;
        placement.hang_part = part;
        matrix_copy(&placement.matrix, &turn);
        item_unit_hang_placed(&placement);
        // @hack spelling: expand side_take here
        info->side = SIDE_NEUTRAL;
        if (carrying->family == UNIT_CHARACTER) {
            info->side = character_infos[carrying->record].side;
        } else if (carrying->family == UNIT_ITEM) {
            info->side = item_infos[carrying->record].side;
        }
    }
    return carrier;
}
