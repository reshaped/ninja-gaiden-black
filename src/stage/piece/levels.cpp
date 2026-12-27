// pieces moved by a level that follows the player's distance

#include <math.h>
#include "game/play.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "math/angle.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/scalar.h"
#include "math/vector.h"
#include "model/mesh.h"
#include "model/morph.h"
#include "model/node.h"
#include "stage/piece.h"
#include "stage/piece/levels.h"
#include "system/main.h"
#include "unit/unit.h"

#define LEVEL_POINTS 74

// the data of a piece_level_by_player_distance piece
struct DistanceLevel {
    int relocated;
    // first and second are the levels that hold this one down: offsets in the
    // map file's data until relocated is set, and addresses after
    union {
#ifdef NGB_ARM64
        FileAddress offset;
#else
        int offset;
#endif
        DistanceLevel *level;
    } first;
    union {
#ifdef NGB_ARM64
        FileAddress offset;
#else
        int offset;
#endif
        DistanceLevel *level;
    } second;
    // the level falls once the player is within near of the mesh's centre, seen
    // from above, and rises once it is past far. between them it goes on as it
    // was
    float near;
    float far;
    float level; // 0 to 1
    int phase; // the wave's, an angle
    float value; // what others follow: the level with a wave added, 0 to 1
    float previous; // value before the last step
    float step; // added to level each step
    int changed; // set where the last step changed value
    int frame; // system_state.frame_count at the last step
};

// the data of a piece_points_level piece. from, to and heights are offsets in
// the map file's data until relocated is set, and addresses after
struct LevelPoints {
#ifdef NGB_ARM64
    // still in the map file, where heights can run on into another piece's
    Vector *points;
#else
    Vector points[LEVEL_POINTS]; // the node's morph draws them
#endif
    union {
#ifdef NGB_ARM64
        FileAddress offset;
#else
        int offset;
#endif
        DistanceLevel *level;
    } from;
    union {
#ifdef NGB_ARM64
        FileAddress offset;
#else
        int offset;
#endif
        DistanceLevel *level;
    } to;
    int relocated;
    // plot height on y. x runs from -POINTS_REACH to POINTS_REACH
    union {
#ifdef NGB_ARM64
        FileAddress offset;
#else
        int offset;
#endif
        Vector *points;
    } heights;
};

#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<DistanceLevel, 2> distance_level_record = {
    48,
    {{4, offsetof(DistanceLevel, first), 48},
     {8, offsetof(DistanceLevel, second), 48}}};
extern constexpr ngb::PackedRecord<LevelPoints, 4> level_points_record = {
    1200,
    {{0, offsetof(LevelPoints, points), sizeof(Vector) * LEVEL_POINTS, 0, true},
     {1184, offsetof(LevelPoints, from), 48},
     {1188, offsetof(LevelPoints, to), 48},
     {1196, offsetof(LevelPoints, heights), sizeof(Vector) * LEVEL_POINTS}}};
#endif

#define LEVEL_RISE_STEPS 96.0F // steps to rise from 0 to 1
#define LEVEL_FALL 0.125F // the share of itself it falls by a step
// maximum level above the lower neighbor
#define LEVEL_ABOVE_NEIGHBOURS 0.5F
#define LEVEL_WAVE_STEP (ANGLE_TURN / 180) // the wave's turn a step
#define LEVEL_WAVE_HEIGHT 0.125F
#define LEVEL_VALUE_SPAN 0.75F // level's [0, 1] becomes this span about 0.5

void piece_level_by_player_distance(StagePiece *pieces, int stage_index,
                                    int index)
{
    ModelNode *node = pieces[index].node;
    StagePiece *piece = &pieces[index];
    if (!node) {
        return;
    }
    if (piece->used) {
        matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                    &piece->matrix);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        node->matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    }
    DistanceLevel *level = piece->level;
    if (!level) {
        return;
    }
#ifdef NGB_ARM64
    level = piece->level =
        ngb::bind_record<distance_level_record>((Pack *)map_file, level);
#endif
    float before = level->value;
    int frame = system_state.frame_count;
    if (!level->relocated) {
        level->first.offset += map_file_base();
        level->second.offset += map_file_base();
#ifdef NGB_ARM64
        level->first.level = ngb::bind_record<distance_level_record>(
            (Pack *)map_file, level->first.level);
        level->second.level = ngb::bind_record<distance_level_record>(
            (Pack *)map_file, level->second.level);
#endif
        level->relocated = 1;
    }
    matrix_push(0);
    matrix_load(&piece->matrix);
    Vector centre = node->mesh->sphere;
    matrix_current_transform_point_in_place(&centre.x);
    matrix_pop(1);
    Vector player = units[0].positions[0];
    centre.y = 0.0F;
    player.y = 0.0F;
    float distance = vector_distance(&player, &centre);
    if (distance > level->far) {
        level->step = 1.0F / LEVEL_RISE_STEPS;
    }
    if (distance < level->near) {
        level->step = level->level * -LEVEL_FALL;
    }
    if (!world_paused) {
        level->level += level->step;
        // @bug logic: a neighbour that has stepped this frame gives its value
        // before the step, wave and all, in place of its level. so the limit
        // depends on the order the pieces run in
        DistanceLevel *first = level->first.level;
        float first_level =
            frame == first->frame ? first->previous : first->level;
        DistanceLevel *second = level->second.level;
        float second_level =
            frame == second->frame ? second->previous : second->level;
        float limit = second_level > first_level ? first_level : second_level;
        limit += LEVEL_ABOVE_NEIGHBOURS;
        if (level->level > limit) {
            level->level = limit;
        }
    }
    level->level = level->level > 1.0F ? 1.0F : level->level;
    level->level = level->level < 0.0F ? 0.0F : level->level;
    if (!world_paused) {
        level->value = sin(angle_radians(level->phase)) * LEVEL_WAVE_HEIGHT +
                       (level->level - 0.5F) * LEVEL_VALUE_SPAN + 0.5F;
        level->phase += LEVEL_WAVE_STEP;
    }
    level->changed = before != level->value;
    if (level->changed) {
        node_morph_select(node, 0, 0, level->value, 1);
    }
    node->states = node_morphs_queue(node, node->states);
    level->previous = before;
    level->frame = frame;
}

#define POINTS_REACH 2.8F
// the most a point's height above -1 is scaled by
#define POINTS_RAISE 1.1F

void piece_points_level(StagePiece *pieces, int stage_index, int index)
{
    ModelNode *node = pieces[index].node;
    StagePiece *piece = &pieces[index];
    if (!node) {
        return;
    }
    if (piece->used) {
        matrix_copy(&piece_matrices[stage_index * STAGE_PIECES + index],
                    &piece->matrix);
        piece_alphas[stage_index * STAGE_PIECES + index] = 1.0F;
        node->matrix = &piece_matrices[stage_index * STAGE_PIECES + index];
    }
    LevelPoints *points = piece->points;
    if (!points) {
        return;
    }
#ifdef NGB_ARM64
    points = piece->points =
        ngb::bind_record<level_points_record>((Pack *)map_file, points);
#endif
    if (!points->relocated) {
        points->from.offset += map_file_base();
        points->to.offset += map_file_base();
        points->heights.offset += map_file_base();
#ifdef NGB_ARM64
        points->from.level = ngb::bind_record<distance_level_record>(
            (Pack *)map_file, points->from.level);
        points->to.level = ngb::bind_record<distance_level_record>(
            (Pack *)map_file, points->to.level);
#endif
        points->relocated = 1;
    }
    if (points->from.level->changed || points->to.level->changed) {
        float from = points->from.level->value;
        float to = points->to.level->value;
        Vector *point = points->points;
        Vector *height = points->heights.points;
        for (int i = 0; i < LEVEL_POINTS; i++, point++, height++) {
            float t = level_clamp((height->x + POINTS_REACH) *
                                  (1.0F / (2.0F * POINTS_REACH)));
            float raise = level_clamp(1.0F - lerp(from, to, t));
            point->y = (height->y + 1.0F) * (raise * POINTS_RAISE) - 1.0F;
        }
        Morph *morph = node->morphs;
        if (morph) {
            morph->points = points->points;
            morph->point_count = LEVEL_POINTS;
            morph->changed[1] = 1;
            morph->changed[0] = 1;
        }
    }
    node->states = node_morphs_queue(node, node->states);
}
