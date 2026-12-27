// the table of eleven reflector level adjusters has no readers

#include "stage/piece/flakes.h"
#include "render/level_adjusters/values.inc"

// this and AdjustedLevels end at the last field an adjuster reads
struct LevelCursor {
    int unk_0;
    int count; // of choices
    char unk_8[0x20];
    int index; // the choice, from 0 to count - 1
};

struct AdjustedLevels {
    char unk_0[0xc0];
    float color_red;
    float color_green;
    float color_blue;
    float color_alpha;
    float second_color_red;
    float second_color_green;
    float second_color_blue;
    float second_color_alpha;
    float distortion;
    float fresnel_base;
    float fresnel_scale;
};

struct LevelAdjuster {
    int unk_0;
    // move the cursor or a level by moves, which may be negative
    void (*adjust)(LevelCursor *cursor, AdjustedLevels *levels, int moves);
    void (*unk_8)(void); // nothing calls it
};

void level_cursor_move(LevelCursor *cursor, AdjustedLevels *levels, int moves);
void reflector_distortion_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                 int moves);
void reflector_color_red_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                int moves);
void reflector_color_green_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                  int moves);
void reflector_color_blue_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                 int moves);
void reflector_color_alpha_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                  int moves);
void reflector_fresnel_base_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                   int moves);
void reflector_fresnel_scale_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                    int moves);
void reflector_second_color_red_adjust(LevelCursor *cursor,
                                       AdjustedLevels *levels, int moves);
void reflector_second_color_green_adjust(LevelCursor *cursor,
                                         AdjustedLevels *levels, int moves);
void reflector_second_color_blue_adjust(LevelCursor *cursor,
                                        AdjustedLevels *levels, int moves);
void reflector_second_color_alpha_adjust(LevelCursor *cursor,
                                         AdjustedLevels *levels, int moves);

#define LEVEL_MOVE 0.01F

// move a level, and hold it from 0 to top
static inline void level_adjust(float *level, int moves, float top)
{
    *level += moves * LEVEL_MOVE;
    if (*level > top) {
        *level = top;
    }
    if (0.0F > *level) {
        *level = 0.0F;
    }
}

LevelAdjuster level_adjusters[12] = {
    {LEVEL_ADJUSTER_0_UNK_0, level_cursor_move, nothing},
    {LEVEL_ADJUSTER_1_UNK_0, reflector_distortion_adjust, nothing},
    {LEVEL_ADJUSTER_2_UNK_0, reflector_fresnel_base_adjust, nothing},
    {LEVEL_ADJUSTER_3_UNK_0, reflector_fresnel_scale_adjust, nothing},
    {LEVEL_ADJUSTER_4_UNK_0, reflector_color_alpha_adjust, nothing},
    {LEVEL_ADJUSTER_5_UNK_0, reflector_color_red_adjust, nothing},
    {LEVEL_ADJUSTER_6_UNK_0, reflector_color_green_adjust, nothing},
    {LEVEL_ADJUSTER_7_UNK_0, reflector_color_blue_adjust, nothing},
    {LEVEL_ADJUSTER_8_UNK_0, reflector_second_color_alpha_adjust, nothing},
    {LEVEL_ADJUSTER_9_UNK_0, reflector_second_color_red_adjust, nothing},
    {LEVEL_ADJUSTER_10_UNK_0, reflector_second_color_green_adjust, nothing},
    {LEVEL_ADJUSTER_11_UNK_0, reflector_second_color_blue_adjust, nothing},
};

// index wraps past either end. moves below -count would leave it negative
void level_cursor_move(LevelCursor *cursor, AdjustedLevels *levels, int moves)
{
    cursor->index = (cursor->index + cursor->count + moves) % cursor->count;
}

void reflector_distortion_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                 int moves)
{
    level_adjust(&levels->distortion, moves, 4.0F);
}

void reflector_color_red_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                int moves)
{
    level_adjust(&levels->color_red, moves, 1.0F);
}

void reflector_color_green_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                  int moves)
{
    level_adjust(&levels->color_green, moves, 1.0F);
}

void reflector_color_blue_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                 int moves)
{
    level_adjust(&levels->color_blue, moves, 1.0F);
}

void reflector_color_alpha_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                  int moves)
{
    level_adjust(&levels->color_alpha, moves, 1.0F);
}

void reflector_fresnel_base_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                   int moves)
{
    level_adjust(&levels->fresnel_base, moves, 1.0F);
}

void reflector_fresnel_scale_adjust(LevelCursor *cursor, AdjustedLevels *levels,
                                    int moves)
{
    level_adjust(&levels->fresnel_scale, moves, 4.0F);
}

void reflector_second_color_red_adjust(LevelCursor *cursor,
                                       AdjustedLevels *levels, int moves)
{
    level_adjust(&levels->second_color_red, moves, 1.0F);
}

void reflector_second_color_green_adjust(LevelCursor *cursor,
                                         AdjustedLevels *levels, int moves)
{
    level_adjust(&levels->second_color_green, moves, 1.0F);
}

void reflector_second_color_blue_adjust(LevelCursor *cursor,
                                        AdjustedLevels *levels, int moves)
{
    level_adjust(&levels->second_color_blue, moves, 1.0F);
}

void reflector_second_color_alpha_adjust(LevelCursor *cursor,
                                         AdjustedLevels *levels, int moves)
{
    level_adjust(&levels->second_color_alpha, moves, 1.0F);
}
