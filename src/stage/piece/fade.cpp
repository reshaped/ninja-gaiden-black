// pieces shown or faded by the chapter, a line or the camera's height

#include "camera/view.h"
#include "game/play.h"
#include "map/link.h"
#include "math/geometry.h"
#include "math/vector.h"
#include "model/node.h"
#include "scene/scene.h"
#include "stage/piece.h"
#include "stage/piece/fade.h"
#include "stage/piece/store.h"
#include "unit/unit.h"

// a PIECE_CHAPTER_RANGE piece's data: the chapters that show it
struct ChapterRange {
    unsigned int first;
    unsigned int end; // first chapter that hides the piece
};

// a PIECE_LINE_FADE piece's data
struct LineFade {
    Vector start; // two points of the line, which runs on past both
    Vector end;
    float distance; // the line is near the camera within this
    char unk_24[4];
    // maximum angle in radians between the camera's bearings to the player
    // and the nearest point on the line
    float angle;
    char unk_2c[4];
    int near; // set while the line is near or stands before the player
    unsigned int steps; // since near changed, up to LINE_FADE_STEPS
    float from; // the node's fade_level as near changed
};

// camera height limits for PIECE_HEIGHT_FADE
struct HeightFade {
    float top;
    float bottom;
};

void piece_chapter_range_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        piece_store(pieces, stage_index, index);
        piece->kind = PIECE_CHAPTER_RANGE;
        piece_chapter_range_step(pieces, stage_index, index);
    }
}

void piece_chapter_range_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used || world_paused) {
        return;
    }
    ChapterRange *range = piece->chapters;
    if (range->first <= chapter && chapter < range->end) {
        piece->shown = 1;
    } else {
        piece->shown = 0;
    }
}

void piece_line_fade_start(StagePiece *pieces, int stage_index, int index)
{
    if (pieces[index].used) {
        StagePiece *piece = &pieces[index];
        piece_store(pieces, stage_index, index);
        LineFade *fade = piece->line_fade;
        piece->kind = PIECE_LINE_FADE;
        fade->near = 0;
        fade->steps = 0;
        fade->from = 1.0F;
        piece_line_fade_step(pieces, stage_index, index);
    }
}

// the two scenes a line goes on fading through
#define LINE_FADE_SCENE_7A 0x7a
#define LINE_FADE_SCENE_85 0x85
#define LINE_FADE_STEPS 30
// compare squared horizontal distances from the camera. the line has to be
// closer than this fraction of the player's squared distance
#define LINE_FADE_NEARER_SHARE 0.8F

void piece_line_fade_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    LineFade *fade = piece->line_fade;
    if (!piece->used || world_paused) {
        return;
    }
    if (scene_is_playing() && scene_current != LINE_FADE_SCENE_7A &&
        scene_current != LINE_FADE_SCENE_85) {
        piece->node->fade_level = 1.0F;
        return;
    }
    int near = 0;
    Vector nearest;
    if (vector_distance_to_line(&nearest, &fade->start, &fade->end,
                                &camera.position) < fade->distance) {
        near = 1;
    } else {
        Vector to_player;
        Vector to_nearest;
        to_player.x = units[0].points[0].x - camera.position.x;
        to_player.z = units[0].points[0].z - camera.position.z;
        to_nearest.x = nearest.x - camera.position.x;
        to_nearest.z = nearest.z - camera.position.z;
        to_player.y = 0.0F;
        to_nearest.y = 0.0F;
        if (vector_dot_inline(&to_nearest, &to_nearest) <
                vector_dot_inline(&to_player, &to_player) *
                    LINE_FADE_NEARER_SHARE &&
            vector_angle_radians(&to_player, &to_nearest) < fade->angle) {
            near = 1;
        }
    }
    if (near != fade->near) {
        fade->steps = 0;
        fade->near = near;
        fade->from = piece->node->fade_level;
    }
    if (fade->steps < LINE_FADE_STEPS) {
        fade->steps++;
    }
    float from = fade->from;
    float to = fade->near ? 0.0F : 1.0F;
    float level;
    // @hack redundant: the case of 0, which the count above rules out
    if (fade->steps == 0) {
        level = from;
    } else if (fade->steps == LINE_FADE_STEPS) {
        level = to;
    } else {
        level = (to - from) * (fade->steps * (1.0F / LINE_FADE_STEPS)) + from;
    }
    piece->node->fade_level = level;
    piece->node->alpha = level;
}

void piece_height_fade_start(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        piece_store(pieces, stage_index, index);
        piece->kind = PIECE_HEIGHT_FADE;
    }
}

void piece_height_fade_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (piece->used) {
        HeightFade *heights = piece->heights;
        float top = heights->top;
        float level = (top - camera.position.y) / (top - heights->bottom);
        if (level > 1.0F) {
            level = 1.0F;
        } else if (level < 0.0F) {
            level = 0.0F;
        }
        piece_alphas[stage_index * STAGE_PIECES + index] = level;
        piece->node->alpha = level;
    }
}
