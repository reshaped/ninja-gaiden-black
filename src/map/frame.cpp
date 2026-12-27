// rebasing a map moves the world with it, including units from the other frame

#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/data_file.h"
#include "map/frame.h"
#include "map/map.h"
#include "map/stream.h"
#include "map/volume.h"
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "stage/collision.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/task.h"
#include "unit/unit.h"

// destination placement relative to the source map. MAP_NONE in the source
// field ends the list
struct MapJoin {
    unsigned short from;
    unsigned short to;
    char unk_4[0xc];
    float position[4]; // in from's space
    float angles[4]; // in degrees, turned about y, then x, then z
};

void map_frame_place(unsigned char frame, float x, float y, float z,
                     float angle_x, float angle_y, float angle_z);
void map_frame_build(unsigned char frame, const Matrix *place);
void stages_rebase(void);
void units_rebase(void);

MapFrame map_frames[MAP_FRAMES];

MapFile *map_frame_flip_load(void)
{
    file_list_clear(&load_list);
    file_heap_release_all();
    map_frame_current ^= 1;
    int frame = map_frame_current;
    char *buffer = (char *)loaded_files[LOADED_MAP_FILES + frame].data;
    load_queue_map_row(map_current, (FileAddress)buffer,
                       (FileAddress)(buffer + LOADED_MAP_FILE_SIZE));
    map_frame_maps[frame] = MAP_NONE;
    while (load_queue_busy()) {
        task_yield(1);
    }
    map_frame_maps[map_frame_current] = map_current;
    return (MapFile *)loaded_files[LOADED_MAP_FILES + map_frame_current].data;
}

void map_frame_place_between(unsigned short from, unsigned short to,
                             unsigned char frame)
{
    if (from == to) {
        map_frame_clear(frame);
        return;
    }
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float angle_x = 0.0F;
    float angle_y = 0.0F;
    float angle_z = 0.0F;
    for (MapJoin *join = (MapJoin *)((char *)DATA_FILE + data_header()->joins);
         join->from != MAP_NONE; join++) {
        if (from == join->from && to == join->to) {
            x = join->position[0];
            y = join->position[1];
            z = join->position[2];
            angle_x = join->angles[0];
            angle_y = join->angles[1];
            angle_z = join->angles[2];
            break;
        }
    }
    map_frame_place(frame, x, y, z, angle_x, angle_y, angle_z);
}

void map_frame_place(unsigned char frame, float x, float y, float z,
                     float angle_x, float angle_y, float angle_z)
{
    __declspec(align(16)) Matrix place;
    matrix_push_base();
    matrix_translate_xyz(x, y, z);
    matrix_rotate_y(angle_from_degrees_by_reciprocal(angle_y));
    matrix_rotate_x(angle_from_degrees_by_reciprocal(angle_x));
    matrix_rotate_z(angle_from_degrees_by_reciprocal(angle_z));
    matrix_current_get(&place);
    matrix_pop(1);
    map_frame_build(frame, &place);
}

// apply place relative to the other frame's placement before rebasing
void map_frame_build(unsigned char frame, const Matrix *place)
{
    matrix_copy(&map_frames[frame].place, place);
    matrix_push(&map_frames[frame ^ 1].to_world_kept);
    matrix_product(&matrix_current, place, &matrix_current);
    matrix_current_get(&map_frames[frame].to_world);
    matrix_invert_rigid();
    matrix_current_get(&map_frames[frame].from_world);
    matrix_pop(1);
    matrix_orthonormalize(&map_frames[frame].to_world);
    matrix_orthonormalize(&map_frames[frame].from_world);
    matrix_copy(&map_frames[frame].to_world_kept, &map_frames[frame].to_world);
    matrix_copy(&map_frames[frame].from_world_kept,
                &map_frames[frame].from_world);
}

void map_frame_rebase(const Matrix *place)
{
    unsigned char frame = map_frame_current;
    matrix_copy(&map_frames[frame].place, place);
    volumes_rebase();
    stream_areas_rebase();
    stages_rebase();
    units_rebase();
    matrix_push(&map_frames[frame].to_world);
    matrix_product(&matrix_current, place, &matrix_current);
    matrix_current_get(&map_frames[frame].to_world);
    matrix_invert_rigid();
    matrix_current_get(&map_frames[frame].from_world);
    matrix_pop(1);
    matrix_orthonormalize(&map_frames[frame].to_world);
    matrix_orthonormalize(&map_frames[frame].from_world);
}

// for each stage piece, undo the old world transform with from_world,
// then apply the new to_world from place
void stages_rebase(void)
{
    __declspec(align(16)) Matrix to_world_moved; // the new to_world
    __declspec(align(16)) Matrix in_map;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_product(&matrix_current, &map_frames[map_frame_current].place,
                   &matrix_current);
    matrix_copy_inline(&to_world_moved, &matrix_current);
    matrix_pop(1);
    for (int i = 0; i < STAGES; i++) {
        Stage *stage = &stages[i];
        if (!stage->used) {
            continue;
        }
        for (int j = 0; j < stage->count; j++) {
            StagePiece *piece = &stage->pieces[j];
            // @hack redundant: here and in units_rebase, the base is made
            // current and then overwritten by the copy, instead of using
            // matrix_stack_push
            matrix_push_base_inline();
            matrix_copy_inline(&matrix_current,
                               &map_frames[map_frame_current].from_world);
            matrix_translate_xyz_z_first(piece->position.x, piece->position.y,
                                         piece->position.z);
            matrix_product(&matrix_current, &piece->matrix, &matrix_current);
            matrix_copy_inline(&in_map, &matrix_current);
            matrix_copy_inline(&matrix_current, &to_world_moved);
            matrix_product(&matrix_current, &in_map, &matrix_current);
            piece->position.x = matrix_current._41;
            piece->position.y = matrix_current._42;
            piece->position.z = matrix_current._43;
            matrix_copy_rotation(piece->matrix.m, matrix_current.m);
            matrix_stack_pop();
        }
        // PIECE_STILL draws with a cached matrix. switch it to PIECE_STORE to
        // rebuild that matrix after the move.
        //
        // @bug logic: PIECE_SCALED_STILL keeps its old matrix, so the piece
        // still draws at its previous position
        for (int k = 0; k < STAGES; k++) {
            if (stages[k].used == 1) {
                for (int n = 0; n < STAGE_PIECES; n++) {
                    StagePiece *piece = &stages[k].pieces[n];
                    if (piece->kind == PIECE_STILL) {
                        piece->kind = PIECE_STORE;
                    }
                }
            }
        }
        stage_collision_rebuild(stage->id);
    }
}

// move every unit, as stages_rebase moves the pieces
void units_rebase(void)
{
    __declspec(align(16)) Matrix to_world_moved;
    __declspec(align(16)) Matrix in_map;
    matrix_push(&map_frames[map_frame_current].to_world);
    matrix_product(&matrix_current, &map_frames[map_frame_current].place,
                   &matrix_current);
    matrix_copy_inline(&to_world_moved, &matrix_current);
    matrix_pop(1);
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY) {
            continue;
        }
        matrix_push_base_inline();
        matrix_copy_inline(&matrix_current,
                           &map_frames[map_frame_current].from_world);
        matrix_translate_xyz_z_first(unit->position[0], unit->position[1],
                                     unit->position[2]);
        matrix_product(&matrix_current, &unit->matrices[0], &matrix_current);
        matrix_copy_inline(&in_map, &matrix_current);
        matrix_copy_inline(&matrix_current, &to_world_moved);
        matrix_product(&matrix_current, &in_map, &matrix_current);
        unit->position[0] = matrix_current._41;
        unit->position[1] = matrix_current._42;
        unit->position[2] = matrix_current._43;
        matrix_copy_rotation(unit->matrices[0].m, matrix_current.m);
        matrix_stack_pop();
    }
}

void map_frame_clear(unsigned char frame)
{
    if (frame > MAP_FRAMES - 1) {
        return;
    }
    matrix_push_base();
    matrix_current_get(&map_frames[frame].place);
    matrix_current_get(&map_frames[frame].to_world);
    matrix_current_get(&map_frames[frame].from_world);
    matrix_current_get(&map_frames[frame].to_world_kept);
    matrix_current_get(&map_frames[frame].from_world_kept);
    matrix_pop(1);
}
