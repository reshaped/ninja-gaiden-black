#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>
#include "character/actions.h"
#include "character/move.h"
#include "character/state.h"
#include "collision/query.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "model/model.h"
#include "model_bindings.h"
#include "motion/motion.h"
#include "scene/scene.h"

// Match unit/file.cpp. The game ships only the sentinel, which the synthetic
// build's placeholder leaves out.
struct UnitFileOverride {
    unsigned short kind;
    void **sections;
};
extern UnitFileOverride unit_file_overrides[1];

extern Vector step_moved;
extern float step_shift[4];
extern Vector step_part_motion;
extern unsigned char units_placed[UNITS];
extern float step_point_after_rules[4];
extern float step_surface_pull[4];
extern unsigned short edge_push_faces[2 * QUERY_HITS];

// motion_place_limbs keeps a limb pointer past its array when the unit cannot
// act. The expected values come from the Xbox byte offsets alone, so they do
// not repeat the fields that the source names for arm64.
namespace
{
constexpr size_t motion_size = 9808;
constexpr size_t limbs_at = 9040;
constexpr size_t turns_at = 9552;
constexpr size_t tracks_at = 24;
constexpr size_t track_size = 28; // a 32-bit cursor at 8 and floats from 12
constexpr size_t end_y_at = 36;
constexpr size_t rise_at = 112;
static_assert(sizeof(MotionLimb) == 128 && sizeof(MotionTurn) == 48);
static_assert(offsetof(MotionLimb, end) + 4 == end_y_at &&
              offsetof(MotionLimb, rise) == rise_at);
static_assert(offsetof(Track, cursor) == 8 && sizeof(Track::cursor) == 8);

// Bytes from the start of the unit's record on the Xbox, and their owner here.
struct Span {
    void *live;
    size_t at;
    size_t size;
};
using Image = std::array<std::byte, 2 * motion_size>;

std::vector<Span> spans(int index)
{
    auto &turns = motions[index].turns;
    std::vector<Span> all{{turns, turns_at, sizeof(turns)}};
    if (index == MOTIONS - 1) {
        // config/symbols.txt places these from 0x8a2d80, the end of motions.
        const Span globals[] = {
            {&step_moved, 0x00, 16},
            {step_shift, 0x10, 16},
            {&step_part_motion, 0x20, 16},
            {units_placed, 0x30, sizeof(units_placed)},
            {step_point_after_rules, 0x70, 16},
            {step_surface_pull, 0x80, 16},
            {edge_push_faces, 0x90, sizeof(edge_push_faces)}};
        for (auto span : globals) {
            span.at += motion_size;
            all.push_back(span);
        }
        return all;
    }
    size_t at = motion_size + tracks_at;
    for (auto &axes : motions[index + 1].positions) {
        for (auto &track : axes) {
            all.push_back({&track.state, at, 8});
            all.push_back({&track.value, at + 12, 16});
            at += track_size;
        }
    }
    return all;
}

float get(const Image &image, size_t at)
{
    float value;
    std::memcpy(&value, image.data() + at, sizeof(value));
    return value;
}

void set(Image &image, size_t at, float value)
{
    std::memcpy(image.data() + at, &value, sizeof(value));
}

// Follow motion_limbs_ground with both aims at zero. Each product and sum is
// exact in double, so one conversion gives the single-precision result.
float overrun(Image &image)
{
    constexpr size_t limb = limbs_at + MOTION_LIMBS * sizeof(MotionLimb);
    constexpr size_t two = limb + 2 * sizeof(MotionLimb);
    constexpr size_t three = limb + 3 * sizeof(MotionLimb);
    const double kept = 0.9F;
    const float rise_2 = float(get(image, two + rise_at) * kept);
    const float rise_3 = float(get(image, three + rise_at) * kept);
    const float lift = std::fmin(std::fmin(rise_2, rise_3), 0.0F);
    auto add = [&](size_t at, float amount) {
        set(image, at, float(double(get(image, at)) + amount));
    };
    add(two + end_y_at, rise_2);
    add(three + end_y_at, rise_3);
    add(limb + end_y_at, lift);
    add(limb + sizeof(MotionLimb) + end_y_at, lift);
    set(image, two + rise_at, rise_2);
    set(image, three + rise_at, rise_3);
    return lift;
}

// Every part shares one mesh without geometry, a unit forward of its parent.
struct ModelImage {
    static constexpr unsigned meshes = MOTION_LIMB_0_UPPER + 1;
    Pack pack{};
    unsigned sections[2]{offsetof(ModelImage, directory),
                         offsetof(ModelImage, xpr)};
    unsigned info = meshes << 16;
    Pack directory{};
    unsigned offsets[meshes];
    unsigned mesh[36]{};
    unsigned xpr[3 + 9 + 4 * meshes + 1]{0x30525058, sizeof(xpr), sizeof(xpr)};

    ModelImage()
    {
        pack.count = 2;
        pack.offsets = offsetof(ModelImage, sections);
        pack.second_table = offsetof(ModelImage, info);
        directory.count = meshes;
        directory.offsets = directory.second_table = sizeof(directory);
        std::fill(std::begin(offsets), std::end(offsets),
                  sizeof(directory) + sizeof(offsets));
        auto *word = xpr + 3;
        *word++ = 0x80000000;
        *word++ = 28;
        word += 7;
        for (unsigned i = 0; i < meshes; ++i, word += 4) {
            word[0] = 0x80000000;
            word[1] = 8;
        }
        *word = ~0U;
    }
};

struct Fixture {
    ModelImage image;
    ModelFile *file = reinterpret_cast<ModelFile *>(&image);
    Model model{};
    unsigned short keys[4]{};

    Fixture()
    {
        ngb::bind_model(file, sizeof(image));
        ngb::model_mesh(file, 0)->offset[2] = 1;
        model.file = file;
    }
    ~Fixture()
    {
        ngb::release_model(file);
    }

    void prepare(int index, unsigned char move_class)
    {
        auto &unit = units[index];
        std::memset(static_cast<void *>(&unit), 0, sizeof(unit));
        unit.family = UNIT_CHARACTER;
        unit.record = 2;
        unit.carrier = UNIT_NONE;
        unit.model = &model;
        unit.move_class = move_class;
        for (auto &matrix : unit.matrices) {
            matrix_identity(&matrix);
        }
        std::memset(static_cast<void *>(&character_states[unit.record]), 0,
                    sizeof(CharacterState));
        character_states[unit.record].action = ACTION_IDLE;

        auto &motion = motions[index];
        std::memset(static_cast<void *>(&motion), 0, sizeof(motion));
        motion.current = motion.poses;
        motion.ground_limbs = 1;
        for (int i = 0; i < MOTION_LIMBS; ++i) {
            motion.poses[0].ends[i].y = 0.25F * i;
            auto &limb = motion.limbs[i];
            // Bones this long keep every end within reach and unclamped.
            limb.upper = limb.lower = 8;
            limb.length = 16;
            limb.upper_squared = limb.lower_squared = 64;
            limb.length_squared = 256;
            limb.rise = 0.5F * i;
        }
        // Part 1 has the turn that this layout reads back after grounding.
        motion.turns[0].part = 1;
        motion.turns[0].state = MOTION_TURN_TOWARD;
        motion.turns[0].limit = 3;
        motion.turns[3].turn = 1200;
        motion.turns[4].turn = -1200;

        // Leave no byte of the next owner at zero by default. Its cursors
        // would show a store that lands on either half of a pointer.
        if (index + 1 < MOTIONS) {
            auto &next = motions[index + 1];
            std::memset(static_cast<void *>(&next), 0x5a, sizeof(next));
            int n = 0;
            for (auto &axes : next.positions) {
                for (auto &track : axes) {
                    track = {TRACK_KEYED, short(n),     short(n + 40),
                             40,          keys + n % 4, 0.5F * n,
                             0.25F * n,   0.0625F * n,  0.125F * n};
                    ++n;
                }
            }
        } else {
            for (const auto &span : spans(index)) {
                if (span.at >= motion_size) {
                    std::memset(span.live, 0x3c, span.size);
                }
            }
        }

        motion_current = &motion;
        motion_current_index = index;
        motion_current_unit = &unit;
        motion_current_info = &character_infos[unit.record];
        matrix_stack_reset();
    }
};

// Run the source for a unit off the ground, then match every shared byte.
float check_overrun(int index)
{
    Image image{};
    const auto shared = spans(index);
    for (const auto &span : shared) {
        std::memcpy(image.data() + span.at, span.live, span.size);
    }
    const auto old = image;
    const bool last = index == MOTIONS - 1;
    std::vector<std::byte> next(last ? 0 : sizeof(Motion));
    std::memcpy(next.data(), &motions[index] + 1, next.size());
    const float lift = overrun(image);

    motion_place_limbs();

    for (const auto &span : shared) {
        assert(!std::memcmp(image.data() + span.at, span.live, span.size));
    }
    const auto &motion = motions[index];
    assert(motion.rise == lift);
    for (int i = 0; i < MOTION_LIMBS; ++i) {
        assert(motion.limbs[i].end.y == motion.poses[0].ends[i].y);
        assert(motion.limbs[i].rise == 0.5F * i);
    }
    // Put the shared bytes back. The cursors and the rest must match already.
    for (const auto &span : shared) {
        std::memcpy(span.live, old.data() + span.at, span.size);
    }
    assert(!std::memcmp(next.data(), &motions[index] + 1, next.size()));
    for (const auto &span : shared) {
        std::memcpy(span.live, image.data() + span.at, span.size);
    }
    return lift;
}
} // namespace

void check_limb_overrun()
{
    assert(!scene_is_playing());
    const auto placeholder = unit_file_overrides[0];
    unit_file_overrides[0] = {0xffff, nullptr};
    constexpr int index = 5;
    static_assert(index + 1 < MOTIONS);
    auto fixture = std::make_unique<Fixture>();
    auto &motion = motions[index];
    auto &tracks = motions[index + 1].positions;

    // Ordinary frame counts are denormal floats. 0x000c0028 times 0.9F is
    // 0x000accf1. The other pair takes the bits of 0.45F.
    fixture->prepare(index, MOVE_CLASS_ALOFT);
    tracks[0][0].value = 0;
    tracks[1][0].end = 40;
    tracks[1][0].duration = 12;
    tracks[1][2].state = TRACK_KEYED;
    tracks[1][2].start = 30;
    tracks[2][1].quadratic = 0.5F;
    assert(check_overrun(index) == 0);
    assert(std::bit_cast<unsigned>(tracks[0][0].value) == 0x000accf1);
    assert(tracks[1][0].end == short(0xccf1) && tracks[1][0].duration == 10);
    assert(tracks[1][2].state == 0x6666 && tracks[1][2].start == 0x3ee6);
    assert(tracks[2][1].quadratic == 0.45F);
    assert(motion.turns[0].part == 1 && motion.turns[3].turn == 1200);

    // A falling track lowers the root and puts the same float in two turns.
    fixture->prepare(index, MOVE_CLASS_ALOFT);
    tracks[0][0].value = 4.25F;
    tracks[1][0].end = 0;
    tracks[1][0].duration = 0x3fc0; // 1.5F
    tracks[1][2].state = 0;
    tracks[1][2].start = 0x4100; // 8.0F
    tracks[2][1].quadratic = -2;
    assert(check_overrun(index) == -2 * 0.9F);
    assert(tracks[0][0].value == 4.25F + 1.5F * 0.9F);
    assert(tracks[2][1].quadratic == -2 * 0.9F);
    assert(motion.turns[3].turn == std::bit_cast<int>(-2 * 0.9F));
    assert(motion.turns[0].part != 1 && motion.turns[4].turn == -1200);

    // The last record reaches globals. Two of the four supply the rises.
    fixture->prepare(MOTIONS - 1, MOVE_CLASS_ALOFT);
    step_part_motion.y = 3;
    step_point_after_rules[0] = -4;
    edge_push_faces[48] = 0;
    edge_push_faces[49] = 0x3f80; // 1.0F
    assert(check_overrun(MOTIONS - 1) == -4 * 0.9F);
    assert(step_part_motion.y == 3 + -4 * 0.9F);

    // On the ground the same call smooths its own limbs and stops there.
    fixture->prepare(index, MOVE_CLASS_GROUND);
    std::vector<std::byte> next(sizeof(Motion)), turns(sizeof(motion.turns));
    std::memcpy(next.data(), &motions[index + 1], next.size());
    std::memcpy(turns.data(), motion.turns, turns.size());
    motion.limbs[3].rise = -2;
    motion_place_limbs();
    assert(!std::memcmp(next.data(), &motions[index + 1], next.size()));
    assert(!std::memcmp(turns.data(), motion.turns, turns.size()));
    assert(motion.limbs[2].rise == 1.0F * 0.9F &&
           motion.limbs[3].rise == -2 * 0.9F);
    assert(motion.rise == -2 * 0.9F);

    for (int i : {index, index + 1, MOTIONS - 1}) {
        std::memset(static_cast<void *>(&motions[i]), 0, sizeof(Motion));
        units[i].family = UNIT_NO_FAMILY;
        units[i].model = nullptr;
    }
    motion_current = nullptr;
    motion_current_unit = nullptr;
    unit_file_overrides[0] = placeholder;
    std::puts("A limb pointer left past its array changed four fields of the "
              "next motion and no cursor");
}
