// build stage pieces from MAP_SECTION_SPACE. SPACE_COMMAND_LINKED_PIECES also
// reads the other map frame

#include <stddef.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "event/actions.h"
#include "file/block.h"
#include "file/loaded.h"
#include "game/world.h"
#include "map/data.h"
#include "map/file.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/room.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "model/file.h"
#include "stage/dispatch.h"
#include "stage/piece.h"
#include "stage/stage.h"

int stage_build_linked(const unsigned int *commands, Stage *stage, int index,
                       unsigned char room, unsigned short map,
                       unsigned short id, unsigned char linked_room);

// @hack link: built_stage_start is a helper, though stage_dispatch_start(stage,
// stage->id) can be called directly. the helper holds the code of
// stage_dispatch_start and stage_build in place
static inline void built_stage_start(Stage *stage)
{
    stage_dispatch_start(stage, stage->id);
}

Stage stages[STAGES];

int stage_build(unsigned short map, unsigned short id,
                const unsigned int *commands)
{
    unsigned char i;
    for (i = 0; i < STAGES; i++) {
        if (stages[i].used && id == stages[i].id) {
            return STAGE_BUILD_ID_TAKEN;
        }
    }
    for (i = 0; i < STAGES; i++) {
        if (!stages[i].used) {
            break;
        }
    }
    Stage *stage = &stages[i];
    stage_clear(stage);
    stage->used = 1;
    stage->id = id;
    stage->map = map;
    stage->map_frame = map_frame_current;
    stage_files_bind(stage);
    if (!stages[i].model) {
        stage_clear(stage);
        return STAGE_BUILD_NO_MODEL;
    }
    // @hack link: the walk uses command, a copy of commands, not commands
    // itself. the copy holds in place the code of stage_build and its callers,
    // such as preload_stage_build
    const unsigned int *command = commands;
    int index;
    // the last piece a case below placed. stage_build_linked advances index but
    // not this. the initialization loop leaves it at the final slot
    StagePiece *piece;
    for (index = 0; index < STAGE_PIECES; index++) {
        piece = &stage->pieces[index];
        // @hack redundant: apart from group, room and kind, these stores
        // rewrite what stage_clear left. stores to those three alone are enough
        piece->shown = 0;
        piece->room_stand_in = 0;
        piece->mesh = 0;
        float *point = piece->point;
        point[0] = 0.0F;
        point[1] = 0.0F;
        point[2] = 0.0F;
        point[3] = 1.0F;
        matrix_push_base();
        matrix_current_get(&piece->matrix);
        matrix_pop(1);
        piece->other_room = ROOM_NONE;
        piece->room = ROOM_NONE;
        piece->kind = PIECE_STORE;
        piece->data_address = 0;
        stage_piece_use(stage, index, false);
    }
    stage->count = 0;
    // the index of the piece placed last, or 0 before the first
    index = 0;
    unsigned int room = ROOM_NONE;
    unsigned int next_room = 0;
    // stage ID of the most recent piece command. while it matches id,
    // subsequent commands modify piece
    //
    // @bug uninitialized: a modifier before the first piece command tests
    // an unset ID. a chance match changes pieces[STAGE_PIECES - 1]
    unsigned short piece_stage;
    while (*command != SPACE_COMMAND_END) {
        switch (*command++) {
        case SPACE_COMMAND_ROOM:
            room = next_room++;
            break;
        case SPACE_COMMAND_LINKED_PIECES: {
            unsigned short link = *command++;
            unsigned char linked_room = *command++;
            unsigned char list_chapter = chapter;
            unsigned short link_map = MAP_NONE;
            unsigned short link_stage = STAGE_ID_NONE;
            int other_frame = map_frame_current ^ 1;
            // LINK_NEXT_CHAPTER sends the search on to the next chapter's list
            //
            // @hack spelling: the for (;;) with its breaks and continue can
            // become a while over the chapters and a test after it
            for (;;) {
                if (!data_link_find(list_chapter, &link_map, &link_stage, NULL,
                                    link) ||
                    link_map != LINK_NEXT_CHAPTER) {
                    if (link_map == MAP_NONE) {
                        break;
                    }
                } else if (++list_chapter < CHAPTERS) {
                    continue;
                }
                if (link_stage == id) {
#ifdef NGB_ARM64
                    // stage_build_linked would find the same mismatch and leave
                    // the stage alone. an empty frame has no map to resolve
                    if (map_frame_maps[other_frame] != link_map) {
                        break;
                    }
#endif
                    unsigned int *sections[MAP_SECTIONS];
                    map_file_sections_resolve(
                        sections,
                        (MapFile *)loaded_files[LOADED_MAP_FILES + other_frame]
                            .data);
                    const unsigned int *other_commands =
                        sections[MAP_SECTION_SPACE];
                    index =
                        stage_build_linked(other_commands, stage, index, room,
                                           link_map, link_stage, linked_room);
                }
                break;
            }
            break;
        }
        case SPACE_COMMAND_PIECE:
            piece_stage = *command++;
            if (piece_stage != id) {
                break;
            }
            if (stage->pieces[index].used) {
                index++;
            }
            piece = &stage->pieces[index];
            piece->shown = 1;
            piece->room_stand_in = 0;
            piece->mesh = *command++;
            piece->room = room;
            piece->other_room = ROOM_NONE;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(piece->point);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_multiply(&piece->matrix);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            stage->count++;
            stage_piece_use(stage, index, true);
            break;
        case SPACE_COMMAND_ROOM_STAND_IN_PIECE:
            piece_stage = *command++;
            if (piece_stage != id) {
                break;
            }
            if (stage->pieces[index].used) {
                index++;
            }
            piece = &stage->pieces[index];
            piece->shown = 1;
            piece->room_stand_in = 1;
            piece->mesh = *command++;
            piece->room = room;
            piece->other_room = ROOM_NONE;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(piece->point);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_multiply(&piece->matrix);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            stage->count++;
            stage_piece_use(stage, index, true);
            break;
        case SPACE_COMMAND_KEPT_PIECE:
            piece_stage = *command++;
            if (piece_stage != id) {
                break;
            }
            if (stage->pieces[index].used) {
                index++;
            }
            piece = &stage->pieces[index];
            piece->shown = 1;
            piece->room_stand_in = 1;
            piece->mesh = *command++;
            piece->room = room;
            piece->other_room = ROOM_NONE;
            // @hack spelling: count and kept are set before the placement. both
            // can be set after it, as the other cases set count
            stage->count++;
            stage->kept = 1;
            matrix_push(&map_frames[map_frame_current].to_world);
            matrix_current_transform_point_in_place(piece->point);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[map_frame_current].to_world.m);
            matrix_multiply(&piece->matrix);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            stage_piece_use(stage, index, true);
            break;
        case SPACE_COMMAND_PIECE_MOVE: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            if (piece_stage != id) {
                break;
            }
            matrix_push_base();
            matrix_translate(piece->point);
            matrix_product(&matrix_current, &piece->matrix, &matrix_current);
            {
                Vector move;
                move.x = x;
                move.y = y;
                move.z = z;
                move.w = 1.0F;
                matrix_current_transform_point(piece->point, &move.x);
            }
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PIECE_TURN: {
            int x = *command++;
            int y = *command++;
            int z = *command++;
            if (piece_stage != id) {
                break;
            }
            matrix_push(&piece->matrix);
            matrix_rotate_y(y);
            matrix_rotate_x(x);
            matrix_rotate_z(z);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PIECE_TURN_ZYX: {
            int x = *command++;
            int y = *command++;
            int z = *command++;
            if (piece_stage != id) {
                break;
            }
            matrix_push(&piece->matrix);
            matrix_rotate_z(z);
            matrix_rotate_y(y);
            matrix_rotate_x(x);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PIECE_DIRECTION: {
            // use the last piece's matrix to turn the direction. this runs
            // for every stage because it skips the piece_stage check
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            unsigned char kind = *command++;
            Vector direction;
            direction.x = x;
            direction.y = y;
            direction.z = z;
            direction.w = 1.0F;
            matrix_push(&piece->matrix);
            matrix_current_transform_direction_in_place(&direction.x);
            matrix_pop(1);
            unread_direction.x = direction.x;
            unread_direction.y = direction.y;
            unread_direction.z = direction.z;
            unread_direction_kind = kind;
            unread_direction_value = 0;
            break;
        }
        case SPACE_COMMAND_PIECE_SHOWN: {
            unsigned char shown = *command++;
            if (piece_stage != id) {
                break;
            }
            piece->shown = shown;
            break;
        }
        case SPACE_COMMAND_PIECE_KIND: {
            unsigned char kind = *command++;
            if (piece_stage != id) {
                break;
            }
            piece->kind = kind;
            break;
        }
        case SPACE_COMMAND_PIECE_DATA: {
            int offset = *command++;
            if (piece_stage != id) {
                break;
            }
            // @hack redundant: a store of offset that the next overwrites
            //
            // @hack spelling: these lines expand map_file_base by hand. the
            // call form is map_file_base() + offset
            piece->data_address = offset;
#ifdef NGB_ARM64
            FileAddress base = map_file_base();
#else
            MapFile *file = map_file;
            int base = *(int *)((char *)file + file->offsets);
#endif
            piece->data_address = base + offset;
            break;
        }
        // @hack redundant: a case the switch never reaches, since the loop
        // ends at SPACE_COMMAND_END
        case SPACE_COMMAND_END:
            command--;
            break;
        }
    }
    built_stage_start(stage);
    return STAGE_BUILD_DONE;
}

// copy pieces of stage id from linked_room in the other frame to room in
// this stage. commands points to the other map's MAP_SECTION_SPACE. the stage
// uses that frame. a null list or a map mismatch leaves the stage unchanged.
//
// start at index if the slot is free. return the index of the last piece
// placed, or the original index if none were placed
int stage_build_linked(const unsigned int *commands, Stage *stage, int index,
                       unsigned char room, unsigned short map,
                       unsigned short id, unsigned char linked_room)
{
    // @hack link: the walk uses command, a copy of commands, rather than
    // commands itself. the copy holds in place the code of this function,
    // stage_build and its callers
    const unsigned int *command = commands;
    int other_frame = map_frame_current ^ 1;
    MapFile *saved = map_file;
    if (map_frame_maps[other_frame] != map || !command) {
        return index;
    }
    map_file = (MapFile *)loaded_files[LOADED_MAP_FILES + other_frame].data;
    unsigned int other_room = ROOM_NONE;
    unsigned int other_next_room = 0;
    // last piece placed
    //
    // @bug logic: modifiers only check the room. a modifier after another
    // stage's piece in linked_room alters the last piece placed here
    //
    // @bug uninitialized: a modifier before the first placement dereferences an
    // unset piece pointer
    StagePiece *piece;
    while (*command != SPACE_COMMAND_END) {
        switch (*command++) {
        case SPACE_COMMAND_ROOM:
            other_room = other_next_room++;
            break;
        case SPACE_COMMAND_PIECE: {
            unsigned short piece_stage = *command++;
            if (piece_stage != id || other_room != linked_room) {
                break;
            }
            if (stage->pieces[index].used) {
                index++;
            }
            piece = &stage->pieces[index];
            piece->shown = 1;
            piece->room_stand_in = 0;
            piece->mesh = *command++;
            piece->room = room;
            piece->other_room = linked_room;
            matrix_push(&map_frames[other_frame].to_world);
            matrix_current_transform_point_in_place(piece->point);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[other_frame].to_world.m);
            matrix_multiply(&piece->matrix);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            stage->count++;
            stage_piece_use(stage, index, true);
            break;
        }
        case SPACE_COMMAND_ROOM_STAND_IN_PIECE: {
            unsigned short piece_stage = *command++;
            if (piece_stage != id || other_room != linked_room) {
                break;
            }
            if (stage->pieces[index].used) {
                index++;
            }
            piece = &stage->pieces[index];
            piece->shown = 1;
            piece->room_stand_in = 1;
            piece->mesh = *command++;
            piece->room = room;
            piece->other_room = linked_room;
            matrix_push(&map_frames[other_frame].to_world);
            matrix_current_transform_point_in_place(piece->point);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[other_frame].to_world.m);
            matrix_multiply(&piece->matrix);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            stage->count++;
            stage_piece_use(stage, index, true);
            break;
        }
        case SPACE_COMMAND_KEPT_PIECE: {
            unsigned short piece_stage = *command++;
            if (piece_stage != id || other_room != linked_room) {
                break;
            }
            if (stage->pieces[index].used) {
                index++;
            }
            piece = &stage->pieces[index];
            piece->shown = 1;
            piece->room_stand_in = 1;
            piece->mesh = *command++;
            piece->room = room;
            piece->other_room = linked_room;
            matrix_push(&map_frames[other_frame].to_world);
            matrix_current_transform_point_in_place(piece->point);
            matrix_pop(1);
            matrix_push_base();
            matrix_copy_rotation(matrix_current.m,
                                 map_frames[other_frame].to_world.m);
            matrix_multiply(&piece->matrix);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            stage->kept = 1;
            stage->count++;
            stage_piece_use(stage, index, true);
            break;
        }
        case SPACE_COMMAND_PIECE_MOVE: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            if (other_room != linked_room) {
                break;
            }
            matrix_push_base();
            matrix_translate(piece->point);
            matrix_product(&matrix_current, &piece->matrix, &matrix_current);
            Vector move;
            move.x = x;
            move.y = y;
            move.z = z;
            move.w = 1.0F;
            matrix_current_transform_point(piece->point, &move.x);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PIECE_TURN: {
            int x = *command++;
            int y = *command++;
            int z = *command++;
            if (other_room != linked_room) {
                break;
            }
            matrix_push(&piece->matrix);
            matrix_rotate_y(y);
            matrix_rotate_x(x);
            matrix_rotate_z(z);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PIECE_TURN_ZYX: {
            int x = *command++;
            int y = *command++;
            int z = *command++;
            if (other_room != linked_room) {
                break;
            }
            matrix_push(&piece->matrix);
            matrix_rotate_z(z);
            matrix_rotate_y(y);
            matrix_rotate_x(x);
            matrix_current_get(&piece->matrix);
            matrix_pop(1);
            break;
        }
        case SPACE_COMMAND_PIECE_DIRECTION: {
            float x = *(const float *)command++;
            float y = *(const float *)command++;
            float z = *(const float *)command++;
            unsigned char kind = *command++;
            if (other_room != linked_room) {
                break;
            }
            Vector direction;
            direction.x = x;
            direction.y = y;
            direction.z = z;
            direction.w = 1.0F;
            matrix_push(&piece->matrix);
            matrix_current_transform_direction_in_place(&direction.x);
            matrix_pop(1);
            unread_direction.x = direction.x;
            unread_direction.y = direction.y;
            unread_direction.z = direction.z;
            unread_direction_kind = kind;
            unread_direction_value = 0;
            break;
        }
        case SPACE_COMMAND_PIECE_SHOWN: {
            unsigned char shown = *command++;
            if (other_room != linked_room) {
                break;
            }
            piece->shown = shown;
            break;
        }
        case SPACE_COMMAND_PIECE_KIND: {
            unsigned char kind = *command++;
            if (other_room != linked_room) {
                break;
            }
            piece->kind = kind;
            break;
        }
        case SPACE_COMMAND_PIECE_DATA: {
            int offset = *command++;
            if (other_room != linked_room) {
                break;
            }
            // @hack redundant: a store of offset that the next overwrites
            piece->data_address = offset;
            piece->data_address = map_file_base() + offset;
            break;
        }
        // @hack redundant: a case the switch never reaches, since the loop
        // ends at SPACE_COMMAND_END
        case SPACE_COMMAND_END:
            command--;
            break;
        }
    }
    map_file = saved;
    stage->map_frame = other_frame;
    return index;
}

void map_file_sections_resolve(unsigned int **sections, MapFile *file)
{
#ifdef NGB_ARM64
    ngb::resolve_sections((Pack *)file, sections);
#else
    int *words = *(int **)((char *)file + file->offsets);
    for (int i = 0; i < MAP_SECTIONS; i++) {
        // @hack link: writing sections[i] through an int pointer, rather
        // than assigning it as a pointer, holds the code of
        // preload_map_file_load in place
        int *section = (int *)&sections[i];
        *section = words[i];
        if (words[i] != 0 && i != MAP_SECTION_LIGHTING &&
            i != MAP_SECTION_FOG && i != MAP_SECTION_MARK_BOXES &&
            i != MAP_SECTION_STAGE) {
            *section += (int)words;
        }
    }
#endif
}
