#include "file/pack.h"
#include "game/frame.h"
#include "game/play.h"
#include "game/world.h"
#include "math/matrix_stack.h"
#include "model/file.h"
#include "model/model.h"
#include "object/feature.h"
#include "object/state.h"
#include "object/swarm.h"
#include "pack_bindings.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <stdexcept>

namespace
{
constexpr unsigned pool = 8; // Particles of each swarm.
constexpr unsigned record_words = 15; // Of a Swarm in the file.

// Two swarms as an object file packs them. The second one's meshes follow the
// first record directly, and a feature list follows the second.
struct Section {
    unsigned words[4];
    SwarmKind kind;
    SwarmEmitter emitter;
    unsigned first[record_words];
    int meshes[3];
    unsigned second[record_words];
    int features[8];
};
struct File {
    Pack pack;
    unsigned entries[6];
    Section section;
    SwarmParticle particles[2][pool];
    unsigned shown[2][pool];
};

File swarm_file()
{
    File file{};
    file.pack.count = std::size(file.entries);
    file.pack.offsets = file.pack.second_table = offsetof(File, entries);
    file.entries[1] = offsetof(File, section);
    for (unsigned i = 0; i < 2; ++i) {
        file.entries[2 + 2 * i] =
            offsetof(File, particles) + i * sizeof(file.particles[0]);
        file.entries[3 + 2 * i] =
            offsetof(File, shown) + i * sizeof(file.shown[0]);
        const unsigned record[] = {offsetof(Section, kind),
                                   1,
                                   offsetof(Section, emitter),
                                   3,
                                   offsetof(Section, meshes),
                                   pool,
                                   2 + 2 * i,
                                   3 + 2 * i};
        std::copy(std::begin(record), std::end(record),
                  i ? file.section.second : file.section.first);
    }
    file.section.kind.life = 4;
    file.section.kind.pick_period = 1;
    file.section.emitter.count_base = pool;
    std::fill(std::begin(file.section.meshes), std::end(file.section.meshes),
              -1);
    std::fill(std::begin(file.section.features),
              std::end(file.section.features), 50);
    return file;
}

void rejected(void (*change)(File &))
{
    auto file = swarm_file();
    change(file);
    ngb::bind_object(&file.pack, sizeof(file));
    bool stopped = false;
    try {
        ngb::object_swarm(&file.pack, offsetof(Section, first));
        ngb::object_swarm(&file.pack, offsetof(Section, second));
    } catch (const std::runtime_error &) {
        stopped = true;
    }
    assert(stopped);
    ngb::release_object(&file.pack);
}
} // namespace

// Synthetic. The game's features run both swarms, and the file around their
// particles must stay as it was loaded.
void check_swarm()
{
    auto file = swarm_file();
    ngb::bind_object(&file.pack, sizeof(file));
    pack_relocate(&file.pack);
    const auto loaded = file;
    Model model{};
    auto &unit = units[0];
    unit_reset(&unit);
    unit.record = 0;
    unit.file = reinterpret_cast<ModelFile *>(&file);
    unit.model = &model;
    object_states[0] = {};
    const auto paused = world_paused;
    world_paused = 0;
    matrix_push(0);
    int swarms[2][FEATURE_WORDS] = {{51, offsetof(Section, first)},
                                    {51, offsetof(Section, second)}};
    for (auto &feature : swarms) {
        assert(swarm_feature_take(0, feature) == feature + FEATURE_WORDS);
    }
    assert(!std::memcmp(&file, &loaded, sizeof(file)));
    for (auto &feature : swarms) {
        swarm_feature_emit(0, feature);
        swarm_feature_step(0, feature);
    }
    for (unsigned i = 0; i < 2; ++i) {
        const auto &swarm = *ngb::object_swarm(&file.pack, swarms[i][1]);
        assert(swarm.running == 1 && swarm.shown_count == pool);
        assert(swarm.meshes == file.section.meshes);
        for (unsigned j = 0; j < pool; ++j) {
            assert(swarm.shown[j] == &file.particles[i][j] &&
                   file.particles[i][j].start_life);
        }
    }
    assert(!std::memcmp(&file, &loaded, offsetof(File, particles)));
    assert(!std::memcmp(file.shown, loaded.shown, sizeof(file.shown)));
    // The first step of a move that resets the swarm frees its particles.
    swarm_feature_reset(0, swarms[1]);
    assert(!ngb::object_swarm(&file.pack, swarms[1][1])->running);
    for (const auto &particle : file.particles[1]) {
        assert(!particle.life);
    }
    for (const auto &particle : file.particles[0]) {
        assert(particle.life);
    }
    ngb::release_object(&file.pack);
    matrix_pop(1);
    world_paused = paused;
    unit.model = nullptr;
    unit.file = nullptr;
    unit_reset(&unit);

    rejected([](File &f) { f.section.first[0] = sizeof(Section); });
    rejected([](File &f) { f.section.first[1] = 1000; });
    rejected([](File &f) { f.section.first[5] = pool + 1; });
    rejected([](File &f) { f.section.first[6] = 0; });
    rejected([](File &f) { f.section.first[9] = 1; });
    rejected([](File &f) { f.section.second[7] = f.section.first[7]; });
    std::puts("Synthetic swarms ran beside each other in one object file");
}
