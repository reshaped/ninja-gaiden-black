// the ripple grids: their stir, push and wave, and the meshes they move

#include <d3d8.h>
#include <math.h>
#include <stdlib.h>
#include <xbox.h>
#include "effect/water.h"
#include "game/play.h"
#include "item/table.h"
#include "map/frame.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/model.h"
#include "model/node.h"
#include "render/vertex_buffer_pool.h"
#include "scene/scene.h"
#include "stage/piece.h"
#include "stage/stage.h"
#include "system/main.h"
#include "unit/unit.h"
#include "effect/ripple/values.inc"

// the head of a vertex of a water surface's mesh
struct WaterVertex {
    float position[3];
    float normal[3];
};

// how far a push may move a height from heights_before, in cell widths
float ripple_push_limit = RIPPLE_PUSH_LIMIT_INITIAL;

// only displacement beyond this threshold contributes to the push
float ripple_push_least = RIPPLE_PUSH_LEAST_INITIAL;

float ripple_heights_a[RIPPLE_HEIGHTS];

float ripple_heights_b[RIPPLE_HEIGHTS];

float ripple_heights_c[RIPPLE_HEIGHTS];

RippleGrid ripple_grids[RIPPLE_GRIDS];

// next height of a cell. sum is the total of its six neighbours' heights.
// before is the cell's height one step ago
//
// @hack spelling: pass the current height by address instead of by value
static inline float ripple_height_next(float sum, const float *height,
                                       float before, float speed, float damping)
{
    return ((sum - *height * 6.0F) * speed + *height * 2.0F - before) * damping;
}

// @hack redundant: file, which nothing reads
RippleGrid *ripple_grid_add(ModelFile *file, const RippleGridSetup *setup)
{
    if (ripple_grid_find(setup->key)) {
        return 0;
    }
    RippleGrid *grid = ripple_grids;
    unsigned int i;
    for (i = 0; i < RIPPLE_GRIDS; i++, grid++) {
        if (grid->used == 0) {
            break;
        }
    }
    if (i == RIPPLE_GRIDS) {
        return 0;
    }
    grid->used = 1;
    grid->key = setup->key;
    grid->stir = setup->stir;
    grid->columns = setup->columns;
    grid->column_mask = setup->column_mask;
    grid->row_shift = setup->row_shift;
    grid->rows = setup->rows;
    grid->row_mask = setup->row_mask;
    grid->rows_log2 = setup->rows_log2;
    grid->cell_width = setup->cell_width;
    grid->cell_depth = setup->cell_depth;
    grid->speed = setup->speed;
    grid->damping = setup->damping;
    vector_copy(&grid->origin, &setup->origin);
    vector_copy(&grid->normal, &setup->normal);
    grid->shown_cell = 0;
    grid->stepped = 0;
    grid->push_frame = 0;
    grid->stir_frame = 0;
    grid->step_frame = 0;
    // @bug logic: every grid shares these three height buffers. both grids in
    // suiro_21_start disturb the same wave and write the next step to the same
    // buffer. the last grid wins, so the wave advances only once per frame at
    // that grid's speed and damping
    grid->heights = ripple_heights_a;
    grid->heights_before = ripple_heights_b;
    grid->heights_before_last = ripple_heights_c;
    grid->shown_x = 0.0F;
    grid->shown_z = 0.0F;
    return grid;
}

// @bug logic: odd rows are centred half a cell toward negative x here, but the
// wave and normals stagger them toward positive x. on odd rows this returns the
// column after the one at x. only shown_cell takes it, which nothing reads
int ripple_grid_cell_at(RippleGrid *grid, float x, float z)
{
    int column_mask = grid->column_mask;
    int shift = grid->row_shift;
    int row_mask = grid->row_mask;
    float width = grid->cell_width;
    float depth = grid->cell_depth;
    int row = (int)floor((z + depth * 0.5F) / depth) & row_mask;
    int column =
        (int)floor((x + ((row & 1) + 1) * width * 0.5F) / width) & column_mask;
    return column + (row << shift);
}

// kick the grid at random, once a frame. a kick takes amount off a patch of
// cells in heights_before, so the wave's next step lifts them. an amount below
// 0, as only RIPPLE_STIR_STRIP has, sinks them
void ripple_grid_stir(RippleGrid *grid)
{
    if (system_state.frame_count == grid->stir_frame) {
        return;
    }
    grid->stir_frame = system_state.frame_count;
    float *before = grid->heights_before;
    int column_mask = grid->column_mask;
    int shift = grid->row_shift;
    int row_mask = grid->row_mask;
    unsigned int count;
    switch (grid->stir) {
    case RIPPLE_STIR_STRIP:
    case RIPPLE_STIR_PATCH:
        count = 1;
        break;
    case RIPPLE_STIR_TWO_STRIPS:
        count = 2;
        break;
    case RIPPLE_STIR_WIDE_PATCH:
        count = rand() % 2;
        break;
    default:
        count = 2;
        break;
    }
    for (unsigned int n = 0; n < count; n++) {
        int column, row;
        unsigned int width, height;
        float amount;
        switch (grid->stir) {
        case RIPPLE_STIR_STRIP:
            column = rand();
            row = rand();
            width = 3;
            height = 32;
            amount = 0.0015F - random_fraction() * 0.003F;
            break;
        case RIPPLE_STIR_TWO_STRIPS:
            column = rand();
            row = rand();
            width = rand() % 2 + 2;
            height = rand() % 16 + 16;
            amount = random_fraction() * 0.0035F + 0.0015F;
            break;
        case RIPPLE_STIR_PATCH:
            column = rand();
            row = rand();
            width = rand() % 4 + 4;
            height = rand() % 4 + 4;
            amount = random_fraction() * 0.016F + 0.004F;
            break;
        case RIPPLE_STIR_WIDE_PATCH:
            column = rand();
            row = rand();
            width = rand() % 8 + 8;
            height = rand() % 8 + 8;
            amount = random_fraction() * 0.004F + 0.002F;
            break;
        default:
            column = rand();
            row = rand();
            width = 1;
            height = 1;
            amount = 0.001F;
            break;
        }
        for (unsigned int j = 0; j < height; j++) {
            int patch_row = (j + row) & row_mask;
            for (unsigned int i = 0; i < width; i++) {
                before[((column + i) & column_mask) + (patch_row << shift)] -=
                    amount;
            }
        }
    }
}

// the radius of a part's sphere, as a share of half its box's diagonal
#define RIPPLE_PUSH_RADIUS_SCALE 0.7F

// once per frame, push the grid down under moving parts of visible units.
// approximate each part by a sphere centred on its mesh box. the footprint is
// the circle where the sphere crosses the grid plane. once the centre goes
// under, use the full sphere radius
void ripple_grid_push(RippleGrid *grid)
{
    __declspec(align(16)) Matrix base;
    Vector centre;
    Vector extent;
    if (system_state.frame_count == grid->push_frame) {
        return;
    }
    grid->push_frame = system_state.frame_count;
    int column_mask = grid->column_mask;
    int shift = grid->row_shift;
    int row_mask = grid->row_mask;
    float cell_width = grid->cell_width;
    float cell_depth = grid->cell_depth;
    __declspec(align(16)) Matrix saved;
    matrix_current_get(&saved);
    for (int i = 0; i < UNITS; i++) {
        Unit *unit = &units[i];
        if (unit->family == UNIT_NO_FAMILY || unit->shown != 1 ||
            !unit->model) {
            continue;
        }
        if (unit->family == UNIT_ITEM &&
            (item_category(unit->kind) == ITEM_CATEGORY_ARW ||
             item_category(unit->kind) == ITEM_CATEGORY_BOW)) {
            continue;
        }
        // the unit's space to the map frame's, which the grid is in
        matrix_load_at(&unit->matrices[0], unit->position);
        matrix_product(&matrix_current, &matrix_current,
                       &map_frames[map_frame_current].from_world);
        matrix_current_get(&base);
        for (int part = 0; part < unit->part_count; part++) {
            // @hack redundant: the part's matrix made before model_mesh too
            matrix_load(&base);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
            Mesh *mesh = model_mesh(unit->model, part);
            matrix_load(&base);
            matrix_product(&matrix_current,
                           &unit->matrices[UNIT_OWN_MATRICES + part],
                           &matrix_current);
            point_transform_inline(&centre.x, &mesh->box.corner.x,
                                   &matrix_current);
            matrix_transform_direction(&matrix_current, &extent.x,
                                       &mesh->box.size.x);
            vector_scale(&extent, &extent, 0.5F);
            vector_add(&centre, &centre, &extent);
            float radius = sqrtf(vector_dot_inline(&extent, &extent)) *
                           RIPPLE_PUSH_RADIUS_SCALE;
            // the centre's height above the plane
            //
            // @hack spelling: above and along have parentheses that only repeat
            // C's default grouping
            float above = ((centre.x - grid->origin.x) * grid->normal.x +
                           (centre.z - grid->origin.z) * grid->normal.z) +
                          (centre.y - grid->origin.y) * grid->normal.y;
            if (above >= radius) {
                continue;
            }
            float amount = vector_distance(&unit->points[part],
                                           &unit->point_history[part].before) -
                           ripple_push_least;
            if (amount <= 0.0F) {
                continue;
            }
            float along = ((((grid->origin.x - centre.x) * grid->normal.x) +
                            (grid->origin.y - centre.y) * grid->normal.y) +
                           (grid->origin.z - centre.z) * grid->normal.z) /
                          ((grid->normal.y * grid->normal.y +
                            grid->normal.z * grid->normal.z) +
                           grid->normal.x * grid->normal.x);
            Vector foot;
            foot.x = grid->normal.x * along + centre.x;
            foot.z = grid->normal.z * along + centre.z;
            float reach;
            if (above > 0.0F) {
                reach = sqrtf(radius * radius - above * above);
            } else {
                reach = radius;
            }
            int row_first = (int)floorf((foot.z - reach + cell_depth * 0.5F) *
                                        (1.0F / cell_depth));
            int row_last = (int)floorf(((reach + foot.z) + cell_depth * 0.5F) *
                                       (1.0F / cell_depth));
            for (int row = row_first; row <= row_last; row++) {
                int column_first = (int)floorf(
                    (foot.x - reach + ((row & 1) + 1) * cell_width * 0.5F) *
                    (1.0F / cell_width));
                int column_last = (int)floorf(
                    ((reach + foot.x) + ((row & 1) + 1) * cell_width * 0.5F) *
                    (1.0F / cell_width));
                for (int column = column_first; column <= column_last;
                     column++) {
                    // @bug logic: on odd rows the wave and normals shift cell
                    // centres half a cell toward +x. the column bounds shift
                    // them toward -x. this distance test uses no offset, so the
                    // push is half a cell off and column_last falls outside the
                    // radius
                    Vector at;
                    at.x = column * cell_width - foot.x;
                    at.y = 0.0F;
                    const float &row_z = row * cell_depth;
                    at.z = row_z - foot.z;
                    if (vector_dot_inline(&at, &at) > reach * reach) {
                        continue;
                    }
                    // @bug logic: above and amount carry over. later cells get
                    // a weaker push even when closer to the foot
                    above = above - radius - 1.0F;
                    amount = amount / (above * above);
                    int index =
                        ((row & row_mask) << shift) + (column & column_mask);
                    grid->heights[index] -= amount;
                    float before = grid->heights_before[index];
                    float most = ripple_push_limit * cell_width;
                    if (grid->heights[index] > before + most) {
                        grid->heights[index] = before + most;
                    } else if (grid->heights[index] < before - most) {
                        grid->heights[index] = before - most;
                    }
                }
            }
        }
    }
    matrix_load(&saved);
}

// advance the wave once per frame on a wrapping grid. each cell has two
// neighbours on its row and two on each adjacent row. even rows use the same
// and previous columns. odd rows use the same and next columns
void ripple_grid_wave_step(RippleGrid *grid)
{
    if (system_state.frame_count == grid->step_frame) {
        return;
    }
    grid->step_frame = system_state.frame_count;
    float *now;
    if (ripple_flatten_frame == system_state.frame_count) {
        grid->stepped = system_state.frame_count;
        float *before = grid->heights_before;
        now = grid->heights;
        for (int i = grid->rows * grid->columns; i != 0; i--) {
            *before++ *= 0.0F;
            *now++ *= 0.0F;
        }
        return;
    }
    float speed = grid->speed;
    float damping = grid->damping;
    now = grid->heights;
    float *before = grid->heights_before;
    float *to = grid->heights_before_last;
    grid->heights_before_last = before;
    grid->heights = to;
    grid->heights_before = now;
    grid->stepped = system_state.frame_count;
    int first_shown = 0;
    for (unsigned int i = 0; i < UNITS; i++) {
        if (units[i].shown == 1) {
            first_shown = i;
            break;
        }
    }
    Vector at;
    point_transform(&at.x, units[first_shown].position,
                    &map_frames[map_frame_current].from_world);
    float z = at.z;
    float x = at.x;
    grid->shown_cell = ripple_grid_cell_at(grid, x, z);
    grid->shown_x = x;
    grid->shown_z = z;
    int columns = grid->columns;
    int rows = grid->rows;
    int last = columns - 1;
    // row 0, whose row above is the last
    float *row = now;
    float *above = now + (rows - 1) * columns;
    float *below = now + columns;
    int cells = rows * columns;
    float *above_left = now + cells - 1;
    float *above_right = above;
    float *left = row + last;
    float *right = row + 1;
    float *below_left = now + columns * 2 - 1;
    float *below_right = below;
    float *cell_before = before;
    float *cell = row;
    float *into = to;
    *into = ripple_height_next(*above_left + *below_left + *left +
                                   *below_right + *right + *above_right,
                               cell, *cell_before, speed, damping);
    above_left = above_right;
    above_right++;
    left = cell;
    right++;
    below_left = below_right;
    below_right++;
    cell_before++;
    cell++;
    into++;
    unsigned int middle;
    for (middle = 0; middle < (unsigned int)(columns - 2); middle++) {
        *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                       *above_right + *above_left,
                                   cell, *cell_before, speed, damping);
        above_left++;
        above_right++;
        left++;
        right++;
        below_left++;
        below_right++;
        cell_before++;
        cell++;
        into++;
    }
    right -= columns;
    *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                   *above_right + *above_left,
                               cell, *cell_before, speed, damping);
    above_left = right;
    above_right = right + 1;
    left = below_right;
    right = cell + 2;
    below_left += 2;
    below_right += 2;
    cell_before++;
    cell++;
    into++;
    // the rows between, in pairs of an odd row and an even one
    for (unsigned int pair = 0; pair < (unsigned int)(rows - 2) / 2; pair++) {
        *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                       *above_right + *above_left,
                                   cell, *cell_before, speed, damping);
        above_left++;
        above_right++;
        left -= last;
        right++;
        below_left++;
        below_right++;
        cell_before++;
        cell++;
        into++;
        for (middle = 0; middle < (unsigned int)(columns - 2); middle++) {
            *into = ripple_height_next(*below_right + *below_left + *right +
                                           *left + *above_right + *above_left,
                                       cell, *cell_before, speed, damping);
            above_left++;
            above_right++;
            left++;
            right++;
            below_left++;
            below_right++;
            cell_before++;
            cell++;
            into++;
        }
        above_right -= columns;
        right -= columns;
        below_right -= columns;
        *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                       *above_right + *above_left,
                                   cell, *cell_before, speed, damping);
        above_left = cell;
        above_right = right;
        left = below_left;
        right = cell + 2;
        below_left += columns;
        below_right += columns;
        cell_before++;
        cell++;
        into++;
        *into = ripple_height_next(*above_left + *below_left + *left +
                                       *below_right + *right + *above_right,
                                   cell, *cell_before, speed, damping);
        above_left = above_right;
        above_right++;
        left = cell;
        right++;
        below_left = below_right;
        below_right++;
        cell_before++;
        cell++;
        into++;
        for (middle = 0; middle < (unsigned int)(columns - 2); middle++) {
            *into = ripple_height_next(*below_right + *below_left + *right +
                                           *left + *above_right + *above_left,
                                       cell, *cell_before, speed, damping);
            above_left++;
            above_right++;
            left++;
            right++;
            below_left++;
            below_right++;
            cell_before++;
            cell++;
            into++;
        }
        right -= columns;
        *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                       *above_right + *above_left,
                                   cell, *cell_before, speed, damping);
        above_left = right;
        above_right = right + 1;
        left = below_right;
        right = cell + 2;
        below_left += 2;
        below_right += 2;
        cell_before++;
        cell++;
        into++;
    }
    // the last row, an odd one, whose row below is row 0
    below_right = now + 1;
    below_left = now;
    *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                   *above_right + *above_left,
                               cell, *cell_before, speed, damping);
    above_left++;
    above_right++;
    left = cell;
    right++;
    below_left++;
    below_right++;
    cell_before++;
    cell++;
    into++;
    for (middle = 0; middle < (unsigned int)(columns - 2); middle++) {
        *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                       *above_right + *above_left,
                                   cell, *cell_before, speed, damping);
        above_left++;
        above_right++;
        left++;
        right++;
        below_left++;
        below_right++;
        cell_before++;
        cell++;
        into++;
    }
    above_right -= columns;
    right -= columns;
    below_right -= columns;
    *into = ripple_height_next(*below_right + *below_left + *right + *left +
                                   *above_right + *above_left,
                               cell, *cell_before, speed, damping);
}

// write heights and normals to this frame's vertex copy. the cross product uses
// heights sampled normal_span_x and normal_span_z away, but assumes offsets of
// one cell on x and (0.5, 1) cells on x and z. the resulting normal is not
// normalized
//
// @hack redundant: stage_index goes unused
void ripple_grid_mesh_write(PtwvBlock *block, RippleGrid *grid,
                            StagePiece *pieces, int stage_index, int index)
{
    int column_mask = grid->column_mask;
    int shift = grid->row_shift;
    int row_mask = grid->row_mask;
    int dx = (int)floor(block->normal_span_x / grid->cell_width);
    int dz = (int)floor(block->normal_span_z / grid->cell_depth);
    VertexCopies *copy = pieces[index].node->vertex_copies;
    if (!copy) {
        return;
    }
    D3DResource *buffer = &copy->copies[system_state.frame_count & 1];
    XPhysicalProtect(vertex_buffer_data(buffer), copy->size, PAGE_READWRITE);
    unsigned char *vertices = vertex_buffer_data(buffer);
    if (!vertices) {
        return;
    }
    float width = grid->cell_width;
    float half_width = grid->cell_width * 0.5F;
    float depth = grid->cell_depth;
    float area = depth * width;
    float negative_depth = depth * -1.0F;
    PtwvGroup **groups = block->groups;
    for (int i = block->group_count; i != 0; i--, groups++) {
        PtwvGroup *group = *groups;
        PtwvPoint **points = group->points;
        for (int j = group->point_count; j != 0; j--, points++) {
            PtwvPoint *point = *points;
            unsigned int cell = point->cell;
            float *heights = grid->heights;
            float y = point->height + heights[cell];
            float here = heights[cell];
            int column = cell & column_mask;
            int row = cell >> shift;
            float rise_x =
                heights[((column + dx) & column_mask) + (row << shift)] - here;
            float rise_z = heights[(((row + dz) & row_mask) << shift) +
                                   (((row & 1) + column) & column_mask)] -
                           here;
            Vector normal;
            normal.x = rise_x * negative_depth;
            normal.y = area;
            normal.z = rise_x * half_width - rise_z * width;
            int *offsets = point->vertex_offsets;
            for (int k = point->vertex_count; k != 0; k--, offsets++) {
                WaterVertex *vertex = (WaterVertex *)(vertices + *offsets);
                vertex->position[1] = y;
                vertex->normal[0] = normal.x;
                vertex->normal[1] = normal.y;
                vertex->normal[2] = normal.z;
            }
        }
    }
}

// @hack redundant: stage_index, which this only hands on
void ripple_grid_step(int key, PtwvBlock *block, Stage *stage, int stage_index,
                      int index)
{
    RippleGrid *grid = ripple_grid_find(key);
    if (!grid) {
        return;
    }
    if (!world_paused) {
        ripple_grid_stir(grid);
        ripple_grid_push(grid);
        ripple_grid_wave_step(grid);
    }
    if (block) {
        ripple_grid_mesh_write(block, grid, stage->pieces, stage_index, index);
    }
}
