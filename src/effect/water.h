// ripple grids simulate damped waves driven by units and random disturbances. a
// water surface is a stage piece whose mesh can follow a ripple grid
#ifndef EFFECT_WATER_H
#define EFFECT_WATER_H

#include "math/matrix.h"
#include "math/vector.h"

struct ModelFile;
struct Stage;
struct TurnedBox;

#define RIPPLE_GRIDS 8
#define RIPPLE_HEIGHTS 0x4000 // the most cells a grid can have
#define WATER_SURFACES 8
// the grid, mirror_id, reflector_id or ptwv of a surface that has none
#define WATER_NONE (-1)

// a grid's stir: the patches of cells it kicks each frame, at random places.
// any other value kicks two single cells
#define RIPPLE_STIR_STRIP 10 // one of 3 by 32 cells
#define RIPPLE_STIR_TWO_STRIPS 11 // two, each up to 3 by 31
#define RIPPLE_STIR_PATCH 20 // one up to 7 by 7
#define RIPPLE_STIR_WIDE_PATCH 30 // one up to 15 by 15 or none, at random

// columns must equal 1 << row_shift. rows must be a power of two. both
// dimensions must be at least 2 and their product at most RIPPLE_HEIGHTS. each
// mask is the corresponding count minus one
struct RippleGridSetup {
    // a point on the plane, and the plane's normal, in the map frame's space
    Vector origin;
    Vector normal;
    int key; // what the grid is found by
    int stir; // a RIPPLE_STIR_
    int columns;
    int column_mask;
    int row_shift;
    int rows;
    int row_mask;
    int rows_log2; // nothing reads it
    float cell_width; // along x
    float cell_depth; // along z
    float speed;
    float damping; // the share of its height a cell keeps in a step
    int unk_50; // nothing reads it
};

struct RippleGrid {
    // the fields down to damping are RippleGridSetup's, but for used
    Vector origin;
    Vector normal;
    int used;
    int key;
    int stir;
    int columns;
    int column_mask;
    int row_shift;
    int rows;
    int row_mask;
    int rows_log2;
    float cell_width;
    float cell_depth;
    float speed;
    float damping;
    // the wave's heights now, a step ago and two steps ago. the cell at row and
    // column is at (row << row_shift) + column
    float *heights;
    float *heights_before;
    float *heights_before_last;
    // position and cell of the first visible unit at the last wave update, in
    // map coordinates. never read
    float shown_x;
    float shown_z;
    int shown_cell;
    int stepped; // the same as step_frame. nothing reads it
    // the system_state.frame_count of the last push, stir and step
    int push_frame;
    int stir_frame;
    int step_frame;
    char pad_7c[4];
};

// a PTWV block ties the vertices of a surface's mesh to the cells of its ripple
// grid. it lies in the PTWV file of the stage's model. on the xbox the first
// water_surface_take with the block turns its offsets into addresses. on arm64
// ngb::water_block gives a copy that holds them. a PTWV_NONE becomes the
// address of an empty group or point
#define PTWV_NONE (-1)

// a point of the mesh, whose vertices ride on one cell
struct PtwvPoint {
    float height; // added to the cell's height
    char unk_4[4];
    unsigned int cell;
    char unk_c[4];
    int vertex_count;
    int vertex_offsets[1]; // in bytes, in the mesh's vertex buffer
};

struct PtwvGroup {
    char unk_0[0xc];
    unsigned int point_count;
    union {
        int point_offsets[1]; // from the group
        PtwvPoint *points[1];
    };
};

struct PtwvBlock {
    char unk_0[0x14];
    // sampling distances along x and z for the surface normal
    float normal_span_x;
    float normal_span_z;
    unsigned int group_count;
    union {
        int group_offsets[1]; // from the block
        PtwvGroup *groups[1];
    };
};

// water surface settings from the stage file
struct WaterSurfaceDesc {
    int key; // what the surface is found by, with its stage's model file
    int grid; // the key of the ripple grid that moves its mesh
    int mirror_id; // the mirror it queues
    int reflector_id; // the reflector it queues
    // 1 to keep the piece ahead of the camera, and to show it only in the
    // boxes. the fields from cell_width to boxes are used only then
    int follows_camera;
    // the size of the cells the piece snaps to, and the centre of one, along
    // the map frame's axes
    float cell_width;
    float cell_depth;
    float origin_x;
    float origin_z;
    // the furthest the piece goes ahead of the camera, and how far outside a
    // box it still shows
    float reach;
    int box_count; // 0 to show it everywhere
    union {
        // water_surface_take keeps this. the boxes must outlast the surface
        TurnedBox *boxes;
        // offset from the surface description in the stage file. convert to a
        // boxes pointer before water_surface_take
        int box_offset;
    };
    int ptwv; // the index of the PTWV block that ties its mesh to the grid
};

struct WaterSurface {
    // placement of the smaller copy drawn near the camera on surfaces that
    // follow it
    Matrix matrix;
    int used;
    // the fields down to boxes are WaterSurfaceDesc's, but for file
    int key;
    ModelFile *file; // the stage's model file
    int grid;
    int mirror_id;
    int reflector_id;
    int follows_camera;
    float cell_width;
    float cell_depth;
    float origin_x;
    float origin_z;
    float reach;
    unsigned int box_count;
    TurnedBox *boxes;
    int near_shown; // 1 while the near copy draws
    PtwvBlock *block; // or null
};

extern RippleGrid ripple_grids[RIPPLE_GRIDS];
extern WaterSurface water_surfaces[WATER_SURFACES];

// start a ripple grid from setup. it returns null when a grid in use has
// setup's key, or when none is free. file isn't read.
//
// all grids share one set of heights, so two in use disturb each other. a new
// grid takes the heights as they stand
RippleGrid *ripple_grid_add(ModelFile *file, const RippleGridSetup *setup);
// once per unpaused frame, disturb the grid at random and under units, then
// advance the wave. on ripple_flatten_frame, flatten it instead.
//
// even when paused, use block to update the mesh of the stage piece at index.
// skip mesh updates for a null block. an unknown grid key skips all work.
// stage_index is unused
void ripple_grid_step(int key, PtwvBlock *block, Stage *stage, int stage_index,
                      int index);
// start a water surface of stage from desc. it returns null when a surface of
// the same model file has desc's key, or when none is free. desc's ptwv must be
// WATER_NONE or an index in the model's PTWV file, unchecked. stage_index isn't
// read
WaterSurface *water_surface_take(Stage *stage, WaterSurfaceDesc *desc,
                                 int stage_index);

// the two below act on the surface of stage that has key, and on the piece at
// index in stage, which shows it. they do nothing when there is no such
// surface

// prepare the mesh for an active reflector. mirrors disable the material
// stencil. bump reflectors also set pass, order, blend and depth writes on each
// mesh part
void water_surface_materials_set(Stage *stage, int index, int key);
// step the surface's ripple grid. on the frame's last step, also place the
// piece if the surface follows the camera, and queue the surface's near copy,
// mirror and reflector. stage_index is stage's index in stages
void water_surface_step(Stage *stage, int stage_index, int index, int key);

// return the grid of key, or null
inline RippleGrid *ripple_grid_find(int key)
{
    RippleGrid *grid = ripple_grids;
    for (unsigned int i = 0; i < RIPPLE_GRIDS; i++, grid++) {
        if (grid->used == 1 && grid->key == key) {
            return grid;
        }
    }
    return 0;
}

// free the grid of key, if there is one
inline void ripple_grid_drop(int key)
{
    RippleGrid *grid = ripple_grid_find(key);
    if (grid) {
        grid->used = 0;
    }
}

// return the surface of file, a stage's model file, and key, or null
inline WaterSurface *water_surface_find(ModelFile *file, int key)
{
    WaterSurface *surface = water_surfaces;
    for (unsigned int i = 0; i < WATER_SURFACES; i++, surface++) {
        if (surface->used == 1 && surface->file == file &&
            surface->key == key) {
            return surface;
        }
    }
    return 0;
}

// free the surface of file and key, if there is one
inline void water_surface_drop(ModelFile *file, int key)
{
    WaterSurface *surface = water_surface_find(file, key);
    if (surface) {
        surface->used = 0;
    }
}

#endif
