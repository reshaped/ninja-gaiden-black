// Values that the recovered code reads without setting them. The Xbox takes
// them off its stack. The Mac build has to give each a value of its own, and
// the same one in every build. Everything here is synthetic.
#include "camera/view.h"
#include "character/info.h"
#include "effect/decal.h"
#include "effect/draw.h"
#include "effect/effect.h"
#include "effect/kind_records.h"
#include "effect/kinds.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "effect/update.h"
#include "empty_mesh.h"
#include "event/actions.h"
#include "game/play.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/state.h"
#include "item/unit.h"
#include "lighting/lighting.h"
#include "lighting/node_light.h"
#include "map/file.h"
#include "math/angle.h"
#include "math/matrix_stack.h"
#include "math/rotate.h"
#include "math/vector.h"
#include "motion/motion.h"
#include "motion/turn.h"
#include "model/model.h"
#include "model/node.h"
#include "object/drift.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/step.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "save/system_save.h"
#include "scene/commands.h"
#include "scene/scene.h"
#include "sound/stream.h"
#include "stage/piece.h"
#include "stage/piece/flock.h"
#include "stage/stage.h"
#include "system/task.h"
#include "ui/text_box.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <stdexcept>
#include <vector>

// Match scene/commands_screen.cpp, which keeps the record to itself.
struct SceneTextBoxOpenCommand {
    unsigned short code;
    char pad_2[2];
    int text;
    float alpha, scale;
    int font;
    unsigned short x, y, box;
    unsigned char anchor;
};
// Match input/rumble.cpp, which keeps the record to itself. The first row is
// that of the requests in the foreground.
struct RumbleBeat;
struct RumbleRequest {
    const RumbleBeat *next;
    const float *position;
    int pattern;
    int owner;
    unsigned short steps_left, right, left, kind;
    unsigned char playing;
    unsigned char pad_19;
    unsigned short kind_pattern;
    unsigned char priority;
    unsigned char unk_1d;
    char pad_1e[2];
};
extern RumbleRequest rumble_requests[2][PAD_PORTS];
struct DecalPool;
extern DecalPool decals; // the first decal begins it, and a matrix begins that
extern UnitKindVariant effect_blood_variants[];
extern int message_strip_state;
extern int message_window_state;
extern int track_in_target;
extern int track_in_percent;
extern Drift *drifts;
void effect_ground_impact_water_start(Effect *effect,
                                      const EffectGroundImpactStart *place);
void motion_turn_aim(int index, int part, Angles *angles);
void hit_effect_start(unsigned char kind, Unit *unit, Unit *other,
                      unsigned char clash);
extern "C" int game_rand() __asm("_ngb_game_rand");
extern "C" void game_srand(unsigned seed) __asm("_ngb_game_srand");

namespace
{
constexpr int UNIT = 1, ITEM = 2, RECORD = 1;

// Leave value in every word of the stack below the caller.
template <class Word> [[gnu::noinline]] void stain(Word value)
{
    volatile Word words[0x8000 / sizeof(Word)];
    for (volatile Word &word : words) {
        word = value;
    }
}

// Leave value in the registers that a call has to keep, where an optimized
// build looks for a local that nothing has set. It has to be part of its
// caller.
[[gnu::always_inline]] inline void stain_registers(float value)
{
    asm volatile("dup v8.4s, %w0\n dup v9.4s, %w0\n dup v10.4s, %w0\n"
                 "dup v11.4s, %w0\n dup v12.4s, %w0\n dup v13.4s, %w0\n"
                 "dup v14.4s, %w0\n dup v15.4s, %w0\n"
                 :
                 : "r"(std::bit_cast<std::uint32_t>(value))
                 : "v8", "v9", "v10", "v11", "v12", "v13", "v14", "v15");
}

template <class T> struct Kept {
    explicit Kept(T &live) : place(&live), old(sizeof(T))
    {
        std::memcpy(old.data(), place, sizeof(T));
    }
    ~Kept()
    {
        std::memcpy(static_cast<void *>(place), old.data(), sizeof(T));
    }
    Kept(const Kept &) = delete;
    Kept &operator=(const Kept &) = delete;
    T *place;
    std::vector<unsigned char> old;
};

// Put an empty list of its own where the emitters look for one.
struct List {
    explicit List(ParticleList *&live) : place(&live), old(live)
    {
        live =
            particle_list_take(nullptr, PARTICLE_DRAW_MESHES, nullptr, nullptr);
        assert(live && !live->first);
        live->meshes = &meshes;
    }
    ~List()
    {
        particle_list_release(*place);
        *place = old;
    }
    List(const List &) = delete;
    List &operator=(const List &) = delete;
    ParticleList **place;
    ParticleList *old;
    EffectMeshes meshes{};
};

struct Axes {
    Axes()
    {
        axis_x = {1, 0, 0, 0};
        axis_y = {0, 1, 0, 0};
        axis_z = {0, 0, 1, 0};
        matrix_identity(&matrix_base);
        matrix_stack_reset();
    }
    Kept<Vector> x{axis_x}, y{axis_y}, z{axis_z};
    Kept<Matrix> base{matrix_base};
};

void place_unit(Unit &unit, float x, float y, float z)
{
    for (Matrix &matrix : unit.matrices) {
        matrix_identity(&matrix);
    }
    unit.position[0] = x;
    unit.position[1] = y;
    unit.position[2] = z;
}

// EFFECT_S_DOK's trail scales a velocity that nothing set. It stays in place.
void check_dok_trail()
{
    List list(distortion_particles);
    Kept old_unit{units[UNIT]};
    place_unit(units[UNIT], 1, 2, 3);
    Particle particle;
    particle_reset(&particle);
    stain(100.0F);
    effect_s_dok_emit(&particle, &units[UNIT]);
    const Particle *made = distortion_particles->first;
    assert(made && made->position.x == 1 && made->position.z == 3);
    assert(!made->velocity.x && !made->velocity.y && !made->velocity.z);
}

// A decal of a kind the switch lacks is as large as its turn, by the slot the
// two share on the Xbox.
void check_spurt_decal()
{
    const Vector normal{0, 1, 0, 0};
    for (const float side : {1.0F, -2.0F}) {
        const Vector toward{side, -1, 1, 0};
        Vector position{}, at = toward;
        float tilt, turn;
        vector_turn_and_tilt(&normal, &at, &tilt, &turn);
        decals_reset();
        stain(100.0F);
        assert(decal_add(&normal, &toward, nullptr, EFFECT_PART_SPURT, nullptr,
                         nullptr, &position));
        const float *row = reinterpret_cast<const Matrix *>(&decals)->m;
        const float size = std::hypot(row[0], row[1], row[2]);
        assert(turn && std::fabs(size - std::fabs(turn)) < 1e-4F);
    }
    decals_reset();
}

// A weapon that has no place of its own for the hit puffs at itself.
void check_placeless_hit()
{
    List list(fade_drag_particles);
    Kept old_units{units};
    Kept old_variant{effect_blood_variants[0]};
    Kept old_info{character_infos[RECORD]};
    effect_blood_variants[0] = {CHAR_WHIPW, 0};
    Unit &unit = units[UNIT];
    unit.family = UNIT_CHARACTER;
    unit.kind = CHAR_WHIPW;
    unit.record = RECORD;
    Unit &item = units[ITEM];
    item.family = UNIT_ITEM;
    item.kind = ITEM_AR_MARIO;
    item.carrier = UNIT_NONE;
    item.positions[0] = {40, 50, 60, 1};
    stain(1000.0F);
    hit_effect_start(EFFECT_PUFF_HIT, &unit, &item, 0);
    int made = 0;
    for (const Particle *at = fade_drag_particles->first; at; at = at->next) {
        assert(std::fabs(at->position.x - 40) <= .1F &&
               std::fabs(at->position.y - 50) <= .1F &&
               std::fabs(at->position.z - 60) <= .1F);
        ++made;
    }
    assert(made == 2);
}

// A splash that no volume holds rises where it was asked for.
void check_dry_splash()
{
    List splash(meshes_splash_particles), drops(default_points);
    Effect effect{};
    EffectGroundImpactStart place{};
    place.position = {7, 8, 9, 1};
    place.normal = {0, 1, 0, 0};
    stain(100.0F);
    effect_ground_impact_water_start(&effect, &place);
    const Particle *made = meshes_splash_particles->first;
    assert(made && made->position.x == 7 && made->position.z == 9);
    assert(made->position.y == 8 - .05F - .4F);
}

// The glow of a wooden sword that nobody carries follows record 0, as on the
// Xbox until a sixteenth trail runs.
void check_uncarried_sword()
{
    Kept old_infos{character_infos};
    // Where the Xbox carrier would be. Other data lies there on the Mac.
    Unit *none = reinterpret_cast<Unit *>(reinterpret_cast<uintptr_t>(units) +
                                          UNIT_NONE * sizeof(Unit));
    Kept old_stray{none->record};
    none->record = 7;
    character_infos[7].health_total = 1;
    character_infos[7].health_max_total = 100;
    character_infos[0].health_max_total = 100;
    Effect effect{};
    effect.unit = &units[ITEM];
    effect.other = none;
    effect.boku_words.state = EFFECT_BOKU_LOW_HEALTH;
    for (const int health : {100, 10, 100}) {
        character_infos[0].health_total = health;
        effect_boku_update(&effect);
        assert(effect.boku_words.low_health == (health < 25));
    }
}

// The second run of the staggered flash keeps its turn at ages 15 and 16, when
// the first run no longer sets it. The model lacks its mesh, so the draw stops
// once the mesh has its place.
void check_late_run()
{
    EmptyMesh storage;
    Model model{};
    model.file = storage.file();
    Effect effect{};
    effect.model = &model;
    effect.life = 30;
    effect.variant = EFFECT_IMPACT_STAGGERED_RUNS;
    effect.angles[0] = .1F;
    effect.angles[1] = .2F;
    effect.angles[2] = .3F;
    for (const unsigned short age : {15, 16}) {
        matrix_load_base();
        matrix_rotate_z_radians(.3F);
        matrix_rotate_y_radians(.2F);
        matrix_rotate_x_radians(.1F);
        const Matrix turn = matrix_current;
        effect.age = age;
        stain(100.0F);
        bool placed = false;
        try {
            effect_impact_draw(&effect);
        } catch (const std::out_of_range &) {
            placed = true;
        }
        assert(placed);
        for (int i = 0; i < 8; ++i) {
            assert(std::fabs(matrix_current.m[i] -
                             turn.m[i] * float(age - 2) * .45F) < 1e-4F);
        }
    }
}

// Of four units that give light, the one in range lights the mesh alone. No
// distance is kept for the others.
void check_nearest_lights()
{
    Kept old_units{units};
    Kept old_ids{light_units};
    Kept old_count{light_unit_count};
    Kept old_lighting{map_sections[MAP_SECTION_LIGHTING]};
    Kept old_steps{tasks_steps};
    Kept old_made{tasks_steps_made};
    tasks_steps = tasks_steps_made = 1;
    LightingFile file{};
    map_sections[MAP_SECTION_LIGHTING] = reinterpret_cast<unsigned *>(&file);
    EmptyMesh storage;
    Model model{};
    model.file = storage.file();
    ModelNode node{};
    Matrix place;
    matrix_identity(&place);
    node.matrix = &place;
    MeshRuns runs{};
    model_file_mesh(model.file, 0)->runs = &runs;
    light_unit_count = 4;
    for (int i = 0; i < 4; ++i) {
        units[i].family = UNIT_ITEM;
        units[i].positions[0] = {0, 0, 0, 1};
        units[i].light.range = i ? 0 : 5;
        light_units[i] = short(i);
    }
    light_units[4] = -1;
    for (const auto light : {model_node_light, model_node_light_at_mesh}) {
        stain(1.0F);
        light(&model, &node);
        for (int i = 0; i < NODE_LIGHT_POINTS; ++i) {
            assert(node_lights_used[NODE_LIGHT_FIRST_POINT + i] == !i);
        }
    }
}

// A head whose look ends keeps the point it aimed at. One that starts with no
// look aims ahead.
void check_ended_look()
{
    Kept old_unit{units[UNIT]};
    Kept old_unit_at{motion_current_unit};
    Kept old_motion_at{motion_current};
    Kept old_info_at{motion_current_info};
    struct {
        Pack pack{};
        unsigned entries[2]{};
        TurnLimit limit{};
    } file;
    file.pack.count = 2;
    file.pack.offsets = offsetof(decltype(file), entries);
    file.entries[UNIT_OWN_FILE_TURN_LIMITS] = offsetof(decltype(file), limit);
    file.limit.target = TURN_TARGET_LOOK;
    file.limit.way = TURN_WAY_PART_SPACE;
    file.limit.turn_min = file.limit.tilt_min = -100;
    file.limit.turn_max = file.limit.tilt_max = 100;
    file.limit.rate_max = file.limit.rate_step = 10;
    Unit &unit = units[UNIT];
    unit.family = UNIT_CHARACTER;
    unit.file = reinterpret_cast<ModelFile *>(&file);
    place_unit(unit, 0, 0, 0);
    static Motion motion;
    CharacterInfo info{};
    info.look.kind = LOOK_NOTHING;
    motion_current_unit = &unit;
    motion_current = &motion;
    motion_current_info = &info;
    for (const bool starts : {false, true}) {
        MotionTurn &turn = motion.turns[0];
        turn = {};
        turn.held = {3, 0, 4, 0};
        turn.state = starts ? MOTION_TURN_START : MOTION_TURN_TOWARD;
        matrix_identity(&matrix_current);
        stain(100.0F);
        motion_turn_aim(0, 0, nullptr);
        assert(turn.held.x == (starts ? 0 : 3) && !turn.held.y &&
               turn.held.z == (starts ? 1 : 4));
    }
}

// A streak on an arrow that the update lacks takes the mesh most arrows have.
void check_plain_arrow()
{
    Kept old_unit{units[ITEM]};
    units[ITEM].family = UNIT_ITEM;
    units[ITEM].kind = ITEM_ARW00;
    units[ITEM].move = units[ITEM].move_before = 0;
    place_unit(units[ITEM], 0, 0, 0);
    Effect effect{};
    effect.unit = &units[ITEM];
    effect.light = -1;
    effect.life = 60;
    for (const short frame : {0, 2}) {
        effect.frame = frame;
        for (int age = 1; age < 40; ++age) {
            effect.age = age;
            stain<unsigned char>(77);
            effect_arrow_streak_update(&effect);
            assert(effect.frame >= 0 && effect.frame <= 2);
        }
        assert(effect.frame == 2);
    }
}

// A tank whose chains have not been drawn yet throws nothing from them.
void check_still_tank()
{
    List list(slow_banded_particles);
    Kept old_unit{units[UNIT]};
    units[UNIT].family = UNIT_NO_FAMILY;
    place_unit(units[UNIT], 0, 0, 0);
    Effect effect{};
    effect.unit = &units[UNIT];
    effect.tank_words.state = EFFECT_TANK_CHAIN_JETS;
    stain(100.0F);
    effect_tank_update(&effect);
    assert(!slow_banded_particles->first);
}

// A puff without a part is left out, and the random numbers go on as before.
void check_partless_puffs()
{
    List list(shape_particles);
    Kept old_unit{units[UNIT]};
    units[UNIT].family = UNIT_CHARACTER;
    place_unit(units[UNIT], 1, 2, 3);
    Effect effect{};
    effect.unit = &units[UNIT];
    effect.life = 60;
    effect.age = 3;
    for (auto &part : effect.body_puffs_words.parts) {
        part = EFFECT_BODY_PUFFS_NO_PART;
    }
    effect.body_puffs_words.parts[1] = 0;
    game_srand(1);
    effect_body_puffs_update(&effect);
    const int next = game_rand();
    assert(shape_particles->first &&
           shape_particles->first == shape_particles->last);
    for (auto &part : effect.body_puffs_words.parts) {
        part = 0;
    }
    game_srand(1);
    effect_body_puffs_update(&effect);
    assert(next == game_rand());
    assert(shape_particles->last_index == EFFECT_BODY_PUFFS_PARTS);
}

// A part that follows a unit no longer there keeps its angles.
void check_followed_part()
{
    Kept old_camera{camera};
    Particle particle{};
    particle_reset(&particle);
    particle.part = -1;
    particle.mesh = 0x9a;
    particle.life = 60;
    particle.age = 5;
    particle.angles = {1, 2, 3, 0};
    stain(100.0F);
    particle_follow_part_fading(&particle);
    assert(particle.angles.x == 1 && particle.angles.y == 2 &&
           particle.angles.z == 3);
}

// A text opens its box at the usual order. The stack holds one that a request
// may choose.
void check_box_order()
{
    Kept old_boxes{text_boxes};
    Kept old_strip{message_strip_state};
    Kept old_window{message_window_state};
    Kept old_subtitles{system_save.subtitles};
    unsigned short *const old_commands = scene_commands;
    struct {
        SceneTextBoxOpenCommand command{};
        char text[8]{"text"};
    } script;
    scene_commands = reinterpret_cast<unsigned short *>(&script);
    script.command.text = int(script.text - reinterpret_cast<char *>(&script));
    system_save.subtitles = 1;
    for (int from = 0; from < 4; ++from) {
        text_boxes_reset();
        message_strip_state = message_window_state = 0;
        text_boxes[MAIN_BOX].label.place.order = 0;
        SceneTextBoxOpenCommand *command = &script.command;
        stain<unsigned short>(0x191);
        switch (from) {
        case 0:
            action_text_box_open(ACTION_NOW, script.text);
            break;
        case 1:
            action_text_box_open_not_holding(ACTION_NOW, script.text);
            break;
        case 2:
            action_text_box_open_faded(ACTION_NOW, script.text);
            break;
        default:
            scene_command_text_box_open(&command);
            break;
        }
        assert(text_boxes[MAIN_BOX].open);
        assert(text_boxes[MAIN_BOX].label.place.order == 480);
    }
    scene_commands = old_commands;
}

// A track that fades in alone rises to what the Xbox reads as its volume, 1.
void check_lone_fade()
{
    Kept old_stream{streams[0]};
    Kept old_target{track_in_target}, old_percent{track_in_percent};
    ADX_TALK *const old_player = streams[1].player;
    streams[1].player = nullptr;
    streams[0].player = reinterpret_cast<ADX_TALK *>(&old_stream);
    streams[0].kind = STREAM_KIND_TRACK_FADING_IN;
    track_in_percent = 100;
    stain(50);
    tracks_refresh_volumes(50);
    assert(track_in_target == 1);
    streams[1].player = old_player;
}

float fraction(int number)
{
    return float(number) * (1.0F / 0x8000);
}

// The Xbox takes the arguments of a call from right to left, so the speed has
// the first random number of a sprayed streak and the distance the second.
void check_random_order()
{
    Axes axes;
    List list(trail_particles), debris(meshes_08_particles);
    Kept old_unit{units[UNIT]};
    place_unit(units[UNIT], 0, 0, 0);
    const Vector point{}, color{255, 0, 0, 0};
    game_srand(5);
    stain(50.0F);
    effect_streaks_emit(&units[UNIT], EFFECT_STREAKS_COLOUR_SPRAY, 0, &point,
                        &color);
    const Particle *made = trail_particles->first;
    assert(made && made->color >> 24 == 255);
    const float distance =
        std::hypot(made->position.x, made->position.y, made->position.z);
    const float speed =
        std::hypot(made->velocity.x, made->velocity.y, made->velocity.z);
    game_srand(5);
    game_rand(); // the reach
    const float first = fraction(game_rand()), second = fraction(game_rand());
    assert(std::fabs(speed - (first * .14F + .05F)) < 1e-4F);
    assert(std::fabs(distance - second * .15F) < 1e-4F);

    EffectHitDebrisStart at{};
    at.direction = {0, 0, 1, 0};
    Effect effect{};
    game_srand(9);
    effect_hit_debris_start(&effect, &units[UNIT], &at);
    made = meshes_08_particles->first;
    assert(made);
    game_srand(9);
    float turns[3];
    for (float &turn : turns) {
        turn = (fraction(game_rand()) - .5F) * TURN_RADIANS;
    }
    assert(made->angles.y == turns[0] && made->angles.x == turns[1] &&
           made->angles.z == turns[2]);
}
// A blade's ribbon shows the screen behind it, moved toward the ribbon's older
// end. Its first points have no older one on the curve and take the sample.
void check_ribbon_start()
{
    Axes axes;
    Kept old_units{units};
    Kept old_view{camera_matrices.view};
    Kept old_lens{camera_matrices.plain_projection};
    matrix_identity(&camera_matrices.view);
    matrix_identity(&camera_matrices.plain_projection);
    place_unit(units[0], 0, 0, 0);
    place_unit(units[UNIT], 0, 0, 0);
    units[UNIT].kind = ITEM_NINJATOU;
    static Trail trail;
    for (const int count : {4, 3}) {
        trail = {};
        trail.unit = &units[UNIT];
        trail.points_each = 2;
        trail.span_points = 2;
        trail.count = char(count);
        trail.first = &trail.samples[0];
        for (int i = 0; i < count; ++i) {
            TrailSample &sample = trail.samples[i];
            sample.points = &trail.points[i * 2];
            sample.points[0] = {.1F * float(i), 0, 0, 0};
            sample.points[1] = {.1F * float(i), .5F, 0, 0};
            sample.age = short(count + 1 - i);
            sample.next = i + 1 < count ? &trail.samples[i + 1] : nullptr;
            sample.previous = i ? &trail.samples[i - 1] : nullptr;
        }
        for (const float value : {100.0F, -7.0F}) {
            stain(value);
            assert(trail_blade_ribbon_queue(&trail) == 1);
            draw_queue_reset();
            // The samples lie along x, so the image moves along u alone. The
            // last span shows it a little lower.
            const EffectVertex *start = trail.vertices;
            const float lower = count == 3 ? .02F : 0;
            const float moved = (1 + .1F - .099F) / 2;
            assert(std::fabs(start[0].u - moved) < 1e-5F);
            assert(std::fabs(start[0].v - .5F - lower) < 1e-5F);
            assert(std::fabs(start[1].u - moved) < 1e-5F);
            assert(std::fabs(start[1].v - .25F) < 1e-5F);
        }
    }
}

// The first of a flock turns about the ring with a height that nothing has set.
// A height that is no number would leave it without a place on the ring.
void check_first_of_flock()
{
    Axes axes;
    Kept old_paused{world_paused};
    Kept old_steps{tasks_steps};
    Kept old_made{tasks_steps_made};
    Kept old_draws{mesh_draw_count};
    Kept old_pool{matrix_pool_count};
    world_paused = 1; // so that the flock is drawn where it stands
    tasks_steps = tasks_steps_made = 1;
    EmptyMesh storage;
    Model model{};
    model.file = storage.file();
    model_file_mesh(model.file, 0)->sphere.w = -1; // always in view
    Flock flock{};
    flock.sphere = {3, 50, 7, -1};
    flock.count = 1;
    flock.squash = .5F;
    flock.near = flock.far = 4;
    flock.low = flock.high = 9;
    int mesh = 0;
    FlockState state{};
    state.flock = &flock;
    state.frames = 1;
    state.meshes = &mesh;
    const auto stage = std::make_unique<Stage>();
    stage->model = &model;
    stage->pieces[0].used = 1;
    stage->pieces[0].flock = &state;
    for (const float value : {std::numeric_limits<float>::quiet_NaN(),
                              std::numeric_limits<float>::infinity(), 100.0F}) {
        const unsigned placed = matrix_pool_count;
        stain(value);
        stain_registers(value);
        piece_flock_step(stage.get(), 0, 0);
        draw_queue_reset();
        assert(matrix_pool_count == placed + 1);
        const float *at = &matrix_pool[placed].m[12];
        assert(at[0] == 3 && at[1] == 9 && at[2] == 7 + 4 * .5F);
    }
}

// Each ember of a broken object starts from the one before it, in place and in
// speed, so a long run of them wanders far from where the object asked.
void check_ember_run()
{
    std::vector<Drift> taken(DRIFTS);
    for (Drift &drift : taken) {
        drift.life = -1;
    }
    Kept old_drifts{drifts};
    drifts = taken.data();
    const float position[3]{10, 20, 30}, velocity[3]{1, -1, 1};
    const float *from = position, *speed = velocity;
    game_srand(5);
    drifts_start(position, 0, DRIFTS, DRIFT_DRAGGED, velocity);
    float widest = 0;
    for (const Drift &drift : taken) {
        for (int i = 0; i < 3; ++i) {
            assert(std::fabs(drift.position[i] - from[i]) <= .1001F);
            const float scale = drift.velocity[i] / speed[i];
            assert(scale >= .4999F && scale <= 1.5001F);
            widest =
                std::fmax(widest, std::fabs(drift.position[i] - position[i]));
        }
        from = drift.position;
        speed = drift.velocity;
    }
    assert(widest > .5F);
}

// The motors turn slower the farther an arrow hits from the player. The request
// goes on after the call that made it, and still has to know the place.
void check_arrow_rumble()
{
    Axes axes;
    Kept old_units{units};
    place_unit(units[0], 0, 0, 0);
    Unit &struck = units[UNIT];
    place_unit(struck, 40, 50, 60);
    struck.positions[0] = {40, 50, 60, 1};
    struck.family = UNIT_CHARACTER;
    struck.kind = CHAR_ARMY;
    struck.fresh = 0;
    Effect effect{};
    effect.age = 2;
    effect.life = 20;
    effect.unit = &units[0];
    effect.other = &struck;
    effect.arw01_hit_words.struck_variant = EFFECT_BLOOD_SPARKS;
    effect.arw01_hit.direction = {0, 0, 1, 0};
    const unsigned char port = player_pads[0];
    rumble_requests_reset_port(port);
    effect_arw01_hit_update(&effect);
    const float *const at = rumble_requests[0][port].position;
    assert(at && std::hypot(at[0] - 40, at[1] - 50, at[2] - 60) < 4);
    const Vector asked{at[0], at[1], at[2], 0};
    for (const float value : {0.0F, 5000.0F}) {
        stain(value);
        assert(at[0] == asked.x && at[1] == asked.y && at[2] == asked.z);
    }
    rumble_requests_reset_port(port);
}
} // namespace

void check_unset_values()
{
    Axes axes;
    check_dok_trail();
    check_spurt_decal();
    check_placeless_hit();
    check_dry_splash();
    check_uncarried_sword();
    check_late_run();
    check_nearest_lights();
    check_ended_look();
    check_plain_arrow();
    check_still_tank();
    check_partless_puffs();
    check_followed_part();
    check_box_order();
    check_lone_fade();
    check_random_order();
    check_ribbon_start();
    check_first_of_flock();
    check_ember_run();
    check_arrow_rumble();
    std::puts("Values that nothing sets were the same over a dirty stack");
}
