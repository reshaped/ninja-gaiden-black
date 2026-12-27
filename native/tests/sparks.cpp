#include "game/frame.h"
#include <cassert>
#include <cstdio>
#include <vector>

// Match object/bursts.cpp, which keeps the record to itself.
struct Spark {
    float position[3];
    float velocity[3];
    char pad_18[4];
    unsigned life;
    float size;
    int color;
    float alpha, spin, angle;
    int kind, splits;
    char pad_3c[4];
};
static_assert(sizeof(Spark) == 64);
extern Spark *sparks;
void sparks_step();

// Synthetic. Both ends of the pool must be stepped where they are, and a free
// spark between them must stay as it was.
void check_sparks()
{
    constexpr size_t count = 0x800; // SPARKS in object/bursts.cpp
    auto *kept = sparks;
    const float kept_step = frame_step;
    std::vector<Spark> pool(count);
    sparks = pool.data();
    frame_step = 1;
    for (auto *spark : {&pool.front(), &pool.back()}) {
        spark->position[1] = 4;
        spark->velocity[0] = 1;
        spark->velocity[1] = 2;
        spark->velocity[2] = 3;
        spark->life = 60;
        spark->spin = .5F;
    }
    pool[1].velocity[0] = 1;
    sparks_step();
    for (auto *spark : {&pool.front(), &pool.back()}) {
        assert(spark->position[0] == 1 && spark->position[1] == 6 &&
               spark->position[2] == 3);
        assert(spark->velocity[1] == 2 - .005F && spark->life == 59 &&
               spark->angle == .5F && spark->color == 0xffffff);
    }
    assert(!pool[1].position[0] && !pool[1].life && !pool[1].color);
    sparks = kept;
    frame_step = kept_step;
    std::puts("Synthetic sparks stepped at both ends of the pool");
}
