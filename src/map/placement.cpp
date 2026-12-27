#include <stdlib.h>
#include "file/pointer_word.h"
#include "ai/group.h"
#include "character/info.h"
#include "character/move.h"
#include "event/template.h"
#include "file/block.h"
#include "file/directory.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/world.h"
#include "item/info.h"
#include "item/left.h"
#include "item/table.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/placement.h"
#include "map/room.h"
#include "math/box.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "object/info.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "unit/create.h"
#include "unit/lookup.h"
#include "unit/place.h"
#include "unit/saved.h"
#include "unit/unit.h"

bool template_place(void);

static inline char room_frame_inline(int index, AxisBox *bounds,
                                     Matrix **to_world, Matrix **from_world)
{
    if (index < 0 || index >= ROOMS) {
        return ROOM_FRAME_NO_ROOM;
    }
    Room *room = &rooms[index];
    if (!room->loaded) {
        return ROOM_FRAME_OUT_OF_REACH;
    }
    if (0 != bounds) {
        vector_copy3(&bounds->corner, &room->bounds.corner);
        vector_copy3(&bounds->size, &room->bounds.size);
    }
    if (room->state == ROOM_OUT_OF_REACH) {
        return ROOM_FRAME_OUT_OF_REACH;
    }
    MapFrame *frame = room->other_room != ROOM_NONE
                          ? &map_frames[map_frame_current ^ 1]
                          : &map_frames[map_frame_current];
    if (to_world) {
        *to_world = &frame->to_world;
    }
    if (from_world) {
        *from_world = &frame->from_world;
    }
    return ROOM_FRAME_IN_REACH;
}

// an unloaded room leaves bounds uninitialized
static inline bool room_meets_box(int index, float x, float y, float z,
                                  float size_x, float size_y, float size_z)
{
    AxisBox bounds;
    if (room_frame_inline(index, &bounds, 0, 0) == ROOM_FRAME_NO_ROOM) {
        return false;
    }
    if (bounds.corner.x > size_x + x || x > bounds.size.x + bounds.corner.x ||
        bounds.corner.y > size_y + y || y > bounds.size.y + bounds.corner.y ||
        bounds.corner.z > size_z + z || z > bounds.size.z + bounds.corner.z) {
        return false;
    }
    return true;
}

// offered counts random candidates for the current unit, including the first
//
// @hack link: plain inline changes room_placements_run
static __forceinline void placement_place_one_of(unsigned int *&commands,
                                                 int *offered)
{
    Vector place;
    int take = 0;
    int mode = *commands++;
    float x = *(float *)commands++;
    float y = *(float *)commands++;
    float z = *(float *)commands++;
    int about_x = *commands++;
    int about_y = *commands++;
    int about_z = *commands++;
    point_set(&place, x, y, z);
    if (!*offered) {
        *offered = 1;
        take = 1;
    } else {
        switch (mode) {
        // @bug logic: candidates use map coordinates, the player uses world
        // coordinates. rotating or translating the map distorts both tests
        case PLACEMENT_ONE_OF_FARTHEST: {
            float held = vector_distance_squared(&units[0].positions[0],
                                                 &template_unit.positions[0]);
            float offer =
                vector_distance_squared(&units[0].positions[0], &place);
            if (offer > held) {
                take = 1;
            }
            break;
        }
        case PLACEMENT_ONE_OF_NEAREST: {
            float held = vector_distance_squared(&units[0].positions[0],
                                                 &template_unit.positions[0]);
            float offer =
                vector_distance_squared(&units[0].positions[0], &place);
            if (held > offer) {
                take = 1;
            }
            break;
        }
        case PLACEMENT_ONE_OF_AT_RANDOM:
            // @bug logic: candidate k replaces the current choice with
            // probability (k - 1) / k. a uniform draw needs 1 / k
            if (1.0F / (float)(*offered + 1) <=
                (float)rand() * (1.0F / (RAND_MAX + 1.0F))) {
                take = 1;
            }
            (*offered)++;
            break;
        }
    }
    if (take) {
        vector_copy(&template_unit.positions[0], &place);
        matrix_push_base();
        matrix_rotate_y(about_y);
        matrix_rotate_x(about_x);
        matrix_rotate_z(about_z);
        matrix_current_get(&template_unit.matrices[0]);
        matrix_pop(1);
    }
}

#define STAND_IN_NONE 0xffff

bool room_placements_run(unsigned char index)
{
    MapFile *kept_file = map_file;
    int offered = 0;
    bool waiting;
    unsigned short stage = room_stage(index);
    unsigned char stage_at = stage_find(stage);
    unsigned char i;
    if (stage_at >= STAGE_NONE) {
        waiting = true;
        unsigned short stand_in_at = STAND_IN_NONE;
        for (i = 0; i < STAGES; i++) {
            if (!stages[i].used) {
                continue;
            }
            for (int j = 0; j < stages[i].count; j++) {
                if (stages[i].pieces[j].room_stand_in &&
                    index == stages[i].pieces[j].room) {
                    stage_piece_use(&stages[i], j, true);
                    stand_in_at = i;
                }
            }
            if (stand_in_at < STAND_IN_NONE) {
                break;
            }
        }
        if (stand_in_at != STAND_IN_NONE) {
            stage = stages[stand_in_at].id;
        } else {
            stage = STAGE_ID_NONE;
        }
        for (i = 0; i < STAGES; i++) {
            if (stages[i].used && i != stand_in_at) {
                for (int j = 0; j < stages[i].count; j++) {
                    if (index == stages[i].pieces[j].room) {
                        stage_piece_use(&stages[i], j, false);
                    }
                }
            }
        }
        if (rooms[index].state == ROOM_WAITING) {
            return true;
        }
    } else {
        waiting = false;
        for (int j = 0; j < stages[stage_at].count; j++) {
            if (index == stages[stage_at].pieces[j].room) {
                stage_piece_use(&stages[stage_at], j, true);
            }
        }
        for (i = 0; i < STAGES; i++) {
            if (stages[i].used && i != stage_at) {
                for (int j = 0; j < stages[i].count; j++) {
                    if (index == stages[i].pieces[j].room) {
                        stage_piece_use(&stages[i], j, false);
                    }
                }
            }
        }
        if (rooms[index].state == ROOM_PLACED) {
            return false;
        }
    }
    unsigned int *words;
    unsigned char frame;
    if (rooms[index].other_room == ROOM_NONE) {
        frame = map_frame_current;
        words = map_sections[MAP_SECTION_PLACEMENTS];
    } else {
        // the room is of the other frame's map. map_file points at that map's
        // file until the end, for map_file_base
        unsigned int *sections[MAP_SECTIONS];
        int other = map_frame_current ^ 1;
        map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + other].data;
        map_file_sections_resolve(sections, map_file);
        words = sections[MAP_SECTION_PLACEMENTS];
        frame = other;
    }
    // the start belongs to player_start_place
    //
    // @hack type: start_test is compared as an int, not an unsigned int
    int start_test = *words;
    words += PLACEMENT_HEAD_WORDS;
    if (start_test >= (int)PLACEMENT_IN_CHAPTER &&
        start_test <= (int)PLACEMENT_TO_CHAPTER) {
        words++;
    }
    words += PLACEMENT_TAIL_WORDS;
    template_unit.family = UNIT_NO_FAMILY;
    template_info.in_use = 0;
    template_object_info.used = 0;
    template_item_info.in_use = 0;
    while (*words != (unsigned int)PLACEMENT_TEST_END) {
        int test = *words++;
        unsigned short placement_stage = (unsigned short)*words++;
        int wanted = 1;
        switch (test) {
        case PLACEMENT_IN_CHAPTER:
            test = *words++;
            if (test != chapter) {
                wanted = 0;
            }
            break;
        case PLACEMENT_FROM_CHAPTER:
            test = *words++;
            if (test > chapter) {
                wanted = 0;
            }
            break;
        case PLACEMENT_TO_CHAPTER:
            test = *words++;
            if (test < chapter) {
                wanted = 0;
            }
            break;
        }
        float x = *(float *)words++;
        float y = *(float *)words++;
        float z = *(float *)words++;
        float size_x = *(float *)words++;
        float size_y = *(float *)words++;
        float size_z = *(float *)words++;
        // @hack type: commands holds an offset in a pointer, not an int
        unsigned int *commands = WORD_AS_POINTER(unsigned int *, *words++);
        if (!wanted) {
            continue;
        }
        unsigned char at = stage_find_inline(placement_stage);
        if (at >= STAGE_NONE) {
            continue;
        }
        bool takes =
            stages[at].used && (stages[at].kept || placement_stage == stage);
        if (!takes) {
            continue;
        }
        if (!commands) {
            continue;
        }
        if (!room_meets_box(index, x, y, z, size_x, size_y, size_z)) {
            continue;
        }
        row_choices_clear_unpinned();
        commands = (unsigned int *)((char *)commands + map_file_base());
        while (*commands != PLACEMENT_END) {
            switch (*commands++) {
            case PLACEMENT_GROUP_DATA: {
                unsigned short group = (unsigned short)*commands++;
                unsigned char data_index = (unsigned char)*commands++;
                group_setup_take_from_frame(frame, group, data_index);
                break;
            }
            case PLACEMENT_UNIT: {
                unsigned char family = (unsigned char)*commands++;
                unsigned short kind = (unsigned short)*commands++;
                unit_reset(&template_unit);
                switch (family) {
                case UNIT_CHARACTER:
                    character_info_reset(&template_info);
                    break;
                case UNIT_OBJECT:
                    template_object_info.used = 0;
                    template_object_info.info_byte = 0;
                    template_object_info.part_count = 0;
                    break;
                case UNIT_ITEM:
                    template_item_info.in_use = 0;
                    template_item_info.side = 0;
                    template_item_info.info_byte = 0;
                    template_item_info.damage = 0;
                    template_item_info.damage_scale = 1.0F;
                    template_item_info.part_count = 0;
                    break;
                }
                template_unit.family = family;
                template_unit.kind = kind;
                template_unit.number = unit_free_number(family, kind);
                template_unit.stage = stage;
                template_unit.room = index;
                offered = 0;
                break;
            }
            case PLACEMENT_KIND_ROW: {
                unsigned char family = (unsigned char)*commands++;
                unsigned short kind = (unsigned short)*commands++;
                unsigned char row = (unsigned char)*commands++;
                kind_row_choice_set(family, kind, row, false);
                break;
            }
            case PLACEMENT_HEALTH_WORD: {
                unsigned char word = (unsigned char)*commands++;
                unsigned short health = (unsigned short)*commands++;
                if (template_unit.family == UNIT_CHARACTER) {
                    template_info.health_max[word] = health;
                    template_info.health[word] = health;
                }
                break;
            }
            case PLACEMENT_POINTS: {
                unsigned short points = (unsigned short)*commands++;
                if (template_unit.family == UNIT_CHARACTER) {
                    template_info.points_max = points;
                    template_info.points = points;
                }
                break;
            }
            case PLACEMENT_HANG: {
                unsigned char family = (unsigned char)*commands++;
                unsigned short kind = (unsigned short)*commands++;
                unsigned char number = (unsigned char)*commands++;
                unsigned char carrier = unit_find(family, kind, number);
                unsigned char part = (unsigned char)*commands++;
                if (carrier < UNITS) {
                    template_unit.carrier = carrier;
                    template_unit.carrier_part = part;
                }
                break;
            }
            case PLACEMENT_COLORING:
                template_unit.coloring = (unsigned char)*commands++;
                break;
            case PLACEMENT_NUMBER:
                template_unit.number = (unsigned char)*commands++;
                break;
            case PLACEMENT_TAG:
                template_unit.tag = (unsigned char)*commands++;
                break;
            case PLACEMENT_SIDE:
                if (template_unit.family == UNIT_CHARACTER) {
                    template_info.side = (unsigned char)*commands++;
                } else if (template_unit.family == UNIT_ITEM) {
                    template_item_info.side = (unsigned char)*commands++;
                } else {
                    commands++;
                }
                break;
            case PLACEMENT_POSITION: {
                float x = *(float *)commands++;
                float y = *(float *)commands++;
                float z = *(float *)commands++;
                point_set(&template_unit.positions[0], x, y, z);
                break;
            }
            case PLACEMENT_POSITION_LISTED: {
                int count = 0;
                int fixed = *commands++;
                // @bug memory: the list's offset is taken for its address,
                // without map_file_base, so the list is read from outside the
                // map file
                MapPlacementPoint *points =
                    WORD_AS_POINTER(MapPlacementPoint *, *commands++);
                while (points[count].w != PLACEMENT_POINTS_END) {
                    count++;
                }
                int chosen = placement_choose(fixed, count);
                point_set(&template_unit.positions[0], points[chosen].x,
                          points[chosen].y, points[chosen].z);
                break;
            }
            case PLACEMENT_TURN: {
                int about_x = *commands++;
                int about_y = *commands++;
                int about_z = *commands++;
                matrix_push_base();
                matrix_rotate_y(about_y);
                matrix_rotate_x(about_x);
                matrix_rotate_z(about_z);
                matrix_current_get(&template_unit.matrices[0]);
                matrix_pop(1);
                break;
            }
            case PLACEMENT_TURN_LISTED: {
                int count = 0;
                int fixed = *commands++;
                // @bug memory: the same as PLACEMENT_POSITION_LISTED's
                MapPlacementAngles *angles =
                    WORD_AS_POINTER(MapPlacementAngles *, *commands++);
                while (angles[count].end != PLACEMENT_ANGLES_END) {
                    count++;
                }
                int chosen = placement_choose(fixed, count);
                matrix_push_base();
                matrix_rotate_y(angles[chosen].y);
                matrix_rotate_x(angles[chosen].x);
                matrix_rotate_z(angles[chosen].z);
                matrix_current_get(&template_unit.matrices[0]);
                matrix_pop(1);
                break;
            }
            case PLACEMENT_PLACE_ONE_OF:
                placement_place_one_of(commands, &offered);
                break;
            case PLACEMENT_START_MOVE: {
                unsigned short move = (unsigned short)*commands++;
                if (template_unit.family == UNIT_CHARACTER) {
                    move |= UNIT_START_SLOT;
                }
                template_unit.start_move = move;
                break;
            }
            case PLACEMENT_START_MOVE_LISTED: {
                int count = 0;
                int fixed = *commands++;
                unsigned short *moves =
                    WORD_AS_POINTER(unsigned short *, *commands++);
#ifdef NGB_ARM64
                moves =
                    (unsigned short *)(map_file_base() + (FileAddress)moves);
#else
                moves = (unsigned short *)((char *)moves +
                                           *(int *)((char *)map_file +
                                                    map_file->offsets));
#endif
                while (moves[count] != MOVE_NONE) {
                    count++;
                }
                int chosen = placement_choose(fixed, count);
                unsigned short move = moves[chosen];
                if (template_unit.family == UNIT_CHARACTER) {
                    move |= UNIT_START_SLOT;
                }
                template_unit.start_move = move;
                break;
            }
            case PLACEMENT_INFO_BYTE:
                if (template_unit.family == UNIT_ITEM) {
                    template_item_info.info_byte = (unsigned char)*commands++;
                } else if (template_unit.family == UNIT_OBJECT) {
                    template_object_info.info_byte = (unsigned char)*commands++;
                } else {
                    commands++;
                }
                break;
            case PLACEMENT_LEFT_ITEM: {
                int item = *commands++;
                left_item_keep(&template_unit, item);
                break;
            }
            case PLACEMENT_SLOT_ITEM: {
                int slot = *commands++;
                unsigned int item = *commands++;
                int kind = unit_kind_remap(UNIT_ITEM, item);
                if (template_unit.family == UNIT_CHARACTER &&
                    kind < ITEM_NONE) {
                    template_info.slot_items[slot] = kind;
                }
                break;
            }
            case PLACEMENT_DECISION_BYTE: {
                int value = *commands++;
                if (template_unit.family == UNIT_CHARACTER) {
                    template_info.decision_byte = value;
                }
                break;
            }
            case PLACEMENT_GROUP: {
                unsigned short group = (unsigned short)*commands++;
                if (template_unit.family == UNIT_CHARACTER) {
                    template_info.group = group;
                }
                break;
            }
            case PLACEMENT_PLACE:
                // @hack redundant: template_place checks the family on entry
                if (template_unit.family != UNIT_NO_FAMILY) {
                    template_place();
                }
                row_choices_clear_unpinned();
                commands++;
                break;
            // @hack redundant: the loop stops before PLACEMENT_END
            case PLACEMENT_END:
                commands--;
                break;
            }
        }
    }
    row_choices_clear_unpinned();
    if (rooms[index].loaded) {
        Room *room = &rooms[index];
        unsigned char *objects = rooms[index].objects;
        for (int j = 0; j < UNITS; j++) {
            if (units[j].family == UNIT_OBJECT &&
                room_contains_unit(&units[j], room)) {
                *objects++ = j;
            }
        }
        *objects = UNIT_NONE;
    }
    map_file = kept_file;
    return waiting;
}

void placements_group_data_load(void)
{
    // @hack type: each test goes through a signed int comparison rather than an
    // unsigned one
    unsigned int *placement = map_sections[MAP_SECTION_PLACEMENTS];
    int test = *placement;
    placement += PLACEMENT_HEAD_WORDS;
    if (test >= (int)PLACEMENT_IN_CHAPTER &&
        test <= (int)PLACEMENT_TO_CHAPTER) {
        placement++;
    }
    placement += PLACEMENT_TAIL_WORDS;
    test = *placement;
    while (test != PLACEMENT_TEST_END) {
        placement += PLACEMENT_HEAD_WORDS;
        if (test >= (int)PLACEMENT_IN_CHAPTER &&
            test <= (int)PLACEMENT_TO_CHAPTER) {
            placement++;
        }
        placement += PLACEMENT_BOX_WORDS;
        // @hack type: the offset in a pointer, as in room_placements_run
        unsigned int *commands = WORD_AS_POINTER(unsigned int *, *placement);
        placement++;
        if (commands) {
            commands = (unsigned int *)((char *)commands + map_file_base());
            unsigned int command = *commands;
            while (command != PLACEMENT_END) {
                commands++;
                switch (command) {
                case PLACEMENT_GROUP_DATA: {
                    // @hack type: each operand is read through a narrow pointer
                    // and widened into a second local among the reads of low
                    // and high, not read as (unsigned short)*commands++ and
                    // (unsigned char)*commands++
                    unsigned short group_word = *(unsigned short *)commands++;
                    unsigned char index_byte = *(unsigned char *)commands++;
                    int group = group_word;
                    FileAddress low =
                        (FileAddress)
                            loaded_files[map_frame_current + LOADED_MAP_FILES]
                                .data;
                    int data_index = index_byte;
                    FileAddress high =
                        (FileAddress)loaded_files[map_frame_current +
                                                  LOADED_MAP_FILES + 1]
                            .data;
                    GroupSetup **file_setups =
                        (GroupSetup **)file_of_kind_address(FILE_GROUPS, low,
                                                            high);
                    if (file_setups) {
                        group_setup_take_from_file(file_setups, group,
                                                   data_index);
                    } else {
                        group_setup_take_builtin(data_index, group);
                    }
                    break;
                }
                // @hack redundant: the loop stops before PLACEMENT_END
                case PLACEMENT_END:
                    commands--;
                    break;
                }
                command = *commands;
            }
        }
        test = *placement;
    }
}

void room_pieces_hide(unsigned char index)
{
    for (unsigned char i = 0; i < STAGES; i++) {
        if (stages[i].used) {
            for (int j = 0; j < stages[i].count; j++) {
                if (stages[i].pieces[j].used &&
                    index == stages[i].pieces[j].room) {
                    stage_piece_use(&stages[i], j, false);
                }
            }
        }
    }
    rooms[index].objects[0] = UNIT_NONE;
}

// transform the template from map to world space and apply its saved move and
// position. return false for a missing family, a unit marked gone in the save
// or a position outside the room. otherwise return true even if the family is
// masked or no unit slot is free
bool template_place(void)
{
    if (template_unit.family == UNIT_NO_FAMILY) {
        return false;
    }
    Matrix *to_world;
    if (rooms[template_unit.room].other_room != ROOM_NONE) {
        to_world = &map_frames[map_frame_current ^ 1].to_world;
    } else {
        to_world = &map_frames[map_frame_current].to_world;
    }
    matrix_push(to_world);
    matrix_current_transform_point_in_place(template_unit.position);
    matrix_pop(1);
    matrix_push_base();
    matrix_copy_rotation(matrix_current.m, to_world->m);
    matrix_product(&matrix_current, &template_unit.matrices[0],
                   &matrix_current);
    matrix_current_get(&template_unit.matrices[0]);
    matrix_pop(1);
    // both are taken, whether or not the first fails
    if (!(unit_saved_move_take(&template_unit) &
          unit_saved_place_take(&template_unit))) {
        return false;
    }
    Room *room = &rooms[template_unit.room];
    if (!room_contains_unit(&template_unit, room)) {
        return false;
    }
    // @hack redundant: UNIT_NO_FAMILY already returned above
    if (!(template_family_mask & (1 << template_unit.family)) &&
        template_unit.family != UNIT_NO_FAMILY) {
        unsigned char index;
        unsigned char record;
        if (unit_place_find(template_unit.family, template_unit.kind,
                            template_unit.number, &index, &record)) {
            Unit *unit = &units[index];
            template_unit.record = record;
            if (unit->family == UNIT_NO_FAMILY) {
                unit_reset(unit);
                if ((template_unit.stage != STAGE_ID_NONE &&
                     template_unit.room != ROOM_NONE) ||
                    unit_room_find(&template_unit)) {
                    if (template_unit.family == UNIT_CHARACTER) {
                        unit_create_character(index, &template_unit,
                                              &template_info);
                        unit_character_items_equip(index);
                    } else if (template_unit.family == UNIT_OBJECT) {
                        unit_create_object(&template_unit,
                                           &template_object_info);
                    } else if (template_unit.family == UNIT_ITEM) {
                        unit_create_item(&template_unit, &template_item_info);
                    }
                }
            } else {
                template_unit.positions[0] = unit->positions[0];
                template_unit.matrices[0] = unit->matrices[0];
                template_unit.start_move = unit->move;
                unit_rebuild(index, unit);
            }
            if (template_unit.carrier != UNIT_NONE) {
                unit_hang_in_place(units[template_unit.carrier].family,
                                   units[template_unit.carrier].kind,
                                   units[template_unit.carrier].number,
                                   template_unit.carrier_part, index);
            }
        }
    }
    return true;
}
