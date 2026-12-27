#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <list>
#include <set>
#include <sys/mman.h>
#include <utility>
#include <vector>
#include "camera/view.h"
#include "character/actions.h"
#include "character/file.h"
#include "character/info.h"
#include "character/move.h"
#include "character/vitals.h"
#include "contact/mark.h"
#include "effect/effect.h"
#include "effect/kind_records.h"
#include "effect/kinds.h"
#include "effect/record.h"
#include "effect/start.h"
#include "effect/trail.h"
#include "empty_mesh.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/loaded.h"
#include "file/rows.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/data_file.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/world.h"
#include "hud/life_meter.h"
#include "input/pad.h"
#include "item/category.h"
#include "item/current.h"
#include "item/hand.h"
#include "item/info.h"
#include "item/inventory.h"
#include "item/placement.h"
#include "item/script/flow.h"
#include "item/script/script.h"
#include "item/state.h"
#include "item/table.h"
#include "item/unit.h"
#include "lighting/fog.h"
#include "map/data.h"
#include "map/frame.h"
#include "map/link.h"
#include "map/map.h"
#include "map/request.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "menu/inventory.h"
#include "menu/install_screen.h"
#include "menu/inventory_lists.h"
#include "menu/level.h"
#include "menu/item_view.h"
#include "menu/list_page.h"
#include "menu/pages.h"
#include "menu/shop.h"
#include "menu/status.h"
#include "menu/tabs.h"
#include "model/model.h"
#include "model/node_slot.h"
#include "motion/command_codes.h"
#include "motion/motion.h"
#include "object/command.h"
#include "object/feature.h"
#include "object/object.h"
#include "object/part.h"
#include "object/state.h"
#include "particle/emit.h"
#include "particle/list.h"
#include "particle/meshes.h"
#include "particle/step.h"
#include "platform/kept_shape.h"
#include "render/draw_queue.h"
#include "render/graphics.h"
#include "render/vertex_draw.h"
#include "save/saved_game.h"
#include "scene/scene.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/set/church.h"
#include "stage/set/tomb.h"
#include "stage/stage.h"
#include "system/task.h"
#include "text/font.h"
#include "text/texts.h"
#include "ui/bank_slots.h"
#include "ui/draw_list.h"
#include "ui/image_bank.h"
#include "ui/label.h"
#include "ui/sprite.h"
#include "unit/kinds.h"
#include "unit/unit.h"

extern EffectVertex distortion_quad_vertices[];
extern int distortion_quad_count;
extern CatalogEntry key_catalog[KEYS + 1];
extern int effect_kasek_animated_at;
extern EffectRecordPool effect_record_pools[];
extern char *church_keys_help[LANGUAGES];
extern float install_screen_level;
extern float spread_row_distances[5];
extern int pendulum_player_hangs;
// as in src/item/script/block.cpp
struct ItemCommandLength {
    unsigned short code;
    unsigned short length;
};
extern ItemCommandLength item_command_lengths[ITEM_COMMANDS];
// as in src/unit/file.cpp
struct UnitFileOverride {
    unsigned short kind;
    void **sections;
};
extern UnitFileOverride unit_file_overrides[1];
// as in src/ui/draw_list.cpp
struct DrawListEntry {
    unsigned int kind : 2;
    unsigned int order : 15;
    unsigned int slot : 15;

    bool operator<(const DrawListEntry &other) const
    {
        return order < other.order;
    }
};
extern std::list<DrawListEntry> draw_list;
extern struct SprayLevel spray_levels[];
extern ModelNode *tomb_spore_nodes[TOMB_SPORES];
extern ModelNode *tomb_wisps_mesh_0_node;
void church_04_fog_begin(int argument);
float elevator_gate_width(unsigned short move, float steps, float narrow_end,
                          float widen_steps);
void install_screen_draw(void);
bool item_conditions_hold(const ItemCondition *condition);
void item_unit_take_back(void);
void object_drive_pendulum(int index);
void tailon_a_fog_begin(int argument);
void transition_on_downward_strike(int index, const ObjectCommand *command);
void kept_files_load(unsigned short map);
void motion_commands_step(void);
void particle_lists_queue(void);

namespace
{
// Copy the bytes of a recovered global and put them back at the end.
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
    bool unchanged() const
    {
        return !std::memcmp(place, old.data(), sizeof(T));
    }
    T *place;
    std::vector<unsigned char> old;
};

struct Axes {
    Axes()
    {
        axis_x = {1, 0, 0, 0};
        axis_y = {0, 1, 0, 0};
        axis_z = {0, 0, 1, 0};
        matrix_identity(&matrix_base);
    }
    Kept<Vector> x{axis_x}, y{axis_y}, z{axis_z};
    Kept<Matrix> base{matrix_base};
};

constexpr int FULL_LIST = 129; // last_index runs from -1 to its limit of 0x80

void collect(const DrawNode *node, std::set<const VertexDraw *> &draws)
{
    if (node) {
        collect(node->left, draws);
        assert(node->item.function == DRAW_CALLBACK(vertex_strip_draw));
        draws.insert(reinterpret_cast<const VertexDraw *>(node->item.argument));
        collect(node->right, draws);
    }
}

void check_full_distortion_list()
{
    Axes axes;
    Kept camera{camera_matrices};
    for (auto &matrix : camera_matrices.matrices) {
        matrix_identity(&matrix);
    }
    draw_queue_reset();
    ParticleList *list = particle_list_take(
        nullptr, PARTICLE_DRAW_DISTORTION, particle_step_fade_partial, nullptr);
    assert(list);
    const float still[] = {0, 0, 0};
    Particle particle{};
    particle_reset(&particle);
    particle.wobble_factor = 0.0F;
    for (int i = 0; i < FULL_LIST; ++i) {
        particle.position = {static_cast<float>(i), 2, 3, 1};
        [[maybe_unused]] int added = particle_emit(list, &particle, still);
        assert(added);
    }
    assert(!particle_emit(list, &particle, still));

    particle_lists_queue();
    assert(distortion_quad_count == FULL_LIST);
    std::set<const VertexDraw *> draws;
    collect(draw_queue_roots[DRAW_GROUP_FRAME][DRAW_FAR_FIRST], draws);
    assert(draws.size() == FULL_LIST);
    std::set<int> drawn;
    for (const VertexDraw *draw : draws) {
        auto first = draw->vertices - distortion_quad_vertices;
        assert(first >= 0 && first % 4 == 0 && first / 4 < FULL_LIST);
        assert(draw->count == 2 && draw->matrix == &matrix_base);
        // The corners surround the particle the quad was queued for.
        float x = 0, y = 0, z = 0;
        for (int i = 0; i < 4; ++i) {
            x += draw->vertices[i].x / 4;
            y += draw->vertices[i].y / 4;
            z += draw->vertices[i].z / 4;
        }
        int number = static_cast<int>(first / 4);
        assert(std::fabs(x - number) < 0.01F && std::fabs(y - 2) < 0.01F &&
               std::fabs(z - 3) < 0.01F);
        drawn.insert(number);
    }
    assert(drawn.size() == FULL_LIST);
    // The quads and their count are separate objects however they are linked.
    auto end =
        reinterpret_cast<uintptr_t>(distortion_quad_vertices + FULL_LIST * 4);
    auto count = reinterpret_cast<uintptr_t>(&distortion_quad_count);
    assert(count >= end ||
           count < reinterpret_cast<uintptr_t>(distortion_quad_vertices));
    particle_list_release(list);
    draw_queue_reset();
    std::printf("full distortion list count=%d quads drawn=%zu\n",
                distortion_quad_count, drawn.size());
}

// A life of 23 has 12 steps to a table of 10. Its last two steps are past it.
void check_spray_table()
{
    ParticleList list{};
    Particle particle{};
    particle_reset(&particle);
    particle.life = 23;
    particle.velocity_scale = {0.5F, 0, 0.5F, 1};
    particle.spray_life = 23;
    particle.spray_count = 1;
    for (int age = 0; age < particle.life; ++age) {
        particle.age = age;
        particle.velocity = {8, 0, -8, 0};
        particle_step_spray(&list, &particle);
        const float x = particle.velocity.x;
        assert(particle.velocity.z == -x);
        assert(age < 20 ? x > 0 && x <= 4 : x == 0);
    }
    std::puts("A spray particle stopped once its life passed the table");
}

constexpr int WIELDER = 1, PUT_AWAY = 2, BLADE = 3; // units
constexpr int WIELDER_RECORD = 3, PUT_AWAY_RECORD = 5;
constexpr int PLACE = 1;

struct Categories {
    ItemCategoryFile file;
    int offsets[1];
    ItemCategory category;
    ItemMove moves[1];
};

// The byte a read of units[UNIT_NONE].record would take belongs to whatever
// this build links there.
unsigned char &stray_record()
{
    return *reinterpret_cast<unsigned char *>(
        reinterpret_cast<uintptr_t>(units) + UNIT_NONE * sizeof(Unit) +
        offsetof(Unit, record));
}

// On the Xbox that byte is the low one of this pointer.
const Matrix *&stray_matrix()
{
    return trails[15].samples[11].draws[2].matrix;
}

void run_hand_effect(short word)
{
    short commands[] = {MOTION_COMMAND_CALL,
                        MOTION_CALL_HAND_EFFECT,
                        PLACE,
                        EFFECT_YOTO,
                        word,
                        EFFECT_YOTO_LASTING,
                        -1};
    Motion &motion = motions[WIELDER];
    motion.commands = commands;
    motion.commands_ended = 0;
    motion.command_frame = 0;
    motion.clock = 0;
    motion.started = 1;
    motion_current = &motion;
    motion_current_index = WIELDER;
    motion_current_unit = &units[WIELDER];
    motion_current_info = &character_infos[WIELDER_RECORD];
    motion_commands_step();
    assert(motion.commands_ended);
    motion.commands = nullptr;
}

void check_emptied_hand()
{
    Kept old_units{units};
    Kept old_states{item_states};
    Kept old_hands{character_hands};
    Kept old_effects{effects};
    Kept old_motion{motions[WIELDER]};
    Kept old_file{loaded_files[LOADED_ITEM_CATEGORIES]};
    Categories categories{};
    categories.file.categories_offset = offsetof(Categories, offsets);
    categories.offsets[0] = offsetof(Categories, category);
    categories.category.moves_offset = offsetof(Categories, moves);
    loaded_files[LOADED_ITEM_CATEGORIES].data = &categories;

    for (auto &effect : effects) {
        effect_reset(&effect);
    }
    Unit &wielder = units[WIELDER];
    wielder.family = UNIT_CHARACTER;
    wielder.kind = CHAR_RYU;
    wielder.record = WIELDER_RECORD;
    for (int index : {PUT_AWAY, BLADE}) {
        units[index].family = UNIT_ITEM;
        units[index].kind = ITEM_KATANA;
        units[index].carrier = WIELDER;
    }
    units[PUT_AWAY].record = PUT_AWAY_RECORD;
    units[BLADE].record = 0;
    std::memset(static_cast<void *>(item_states), 0, sizeof(item_states));
    auto &hand = character_hands[WIELDER_RECORD];
    hand.units[PLACE] = PUT_AWAY;
    hand.items[PLACE] = ITEM_KATANA;
    character_hand_bring(WIELDER, PLACE, ITEM_KEY_AWAY);
    assert(hand.units[PLACE] == UNIT_NONE && hand.items[PLACE] == ITEM_NONE);
    assert(item_states[PUT_AWAY_RECORD].move_requested);

    // Fill in the stray byte, as a live game would.
    Kept old_stray{stray_record()};
    Kept old_matrix_at{stray_matrix()};
    stray_record() = 7;
    stray_matrix() = nullptr;
    std::vector<ItemState> expected(ITEM_RECORDS);
    Kept same_effects{effects};
    for (short word : {1, 0, 1}) {
        std::memcpy(static_cast<void *>(expected.data()), item_states,
                    sizeof(item_states));
        expected[0].effect = EFFECT_YOTO;
        expected[0].effect_word = word;
        expected[0].effect_value = EFFECT_YOTO_LASTING;
        run_hand_effect(word);
        assert(!std::memcmp(expected.data(), item_states, sizeof(item_states)));
        assert(same_effects.unchanged());
        assert(hand.units[PLACE] == UNIT_NONE);
    }
    // Once enough trails have run, the request lands past the item states.
    stray_matrix() = &matrix_base;
    item_states[0].effect_word = 5;
    {
        Kept same_states{item_states};
        run_hand_effect(1);
        assert(same_states.unchanged() && same_effects.unchanged());
    }
    stray_matrix() = nullptr;
    run_hand_effect(1);
    assert(item_states[0].effect_word == 1);

    // The item holding state 0 consumes the request on being taken back. It
    // ends the effect of that kind which is on it and leaves the wielder's.
    for (int i : {0, 1}) {
        effects[i].used = 1;
        effects[i].kind = EFFECT_YOTO;
        effects[i].unit = &units[i ? WIELDER : BLADE];
        effects[i].words[0] = EFFECT_YOTO_LASTING;
    }
    Kept old_info{item_current_info};
    Kept old_state{item_current_state};
    Kept old_unit{item_current_unit};
    Kept old_index{item_current_index};
    Kept old_matrix{matrix_base};
    item_unit_select(BLADE);
    assert(item_current_state == &item_states[0]);
    item_states[0].steps = 1;
    item_states[0].any_side = 1;
    wielder.motion_mark = MOTION_MARK_STARTED;
    item_unit_take_back();
    assert(!item_states[0].effect_word);
    assert(!effects[0].used && effects[1].used);
    std::puts("Emptied hand's request reached item state 0 and its return");
}

// An item without an owner counts its serial from the hand that the Xbox finds
// through units[UNIT_NONE].
void check_ownerless_item()
{
    // A kind that starts no effects of its own.
    constexpr int KIND = ITEM_SYURI3;
    struct {
        int offsets[KIND + 1];
        Item item;
    } table{};
    table.offsets[KIND] = offsetof(decltype(table), item);
    // This data file gives the item no files and no children.
    static struct {
        DataFile file;
        DataHeader header;
        int children[3];
        int tables[ROW_TABLES];
        // each kind's first row and its count of rows, all zero
        int items[ITEM_KINDS][2];
    } data;
    data.file.row_tables = offsetof(decltype(data), tables);
    data.file.header = offsetof(decltype(data), header);
    data.header.children = offsetof(decltype(data), children);
    data.children[0] = UNIT_NO_FAMILY;
    data.tables[int{ROW_TABLE_FAMILIES} + UNIT_ITEM] =
        offsetof(decltype(data), items);
    Categories categories{};
    categories.file.categories_offset = offsetof(Categories, offsets);
    categories.offsets[0] = offsetof(Categories, category);
    categories.category.moves_offset = offsetof(Categories, moves);

    Kept old_units{units};
    Kept old_infos{item_infos};
    Kept old_states{item_states};
    Kept old_hands{character_hands};
    Kept old_ages{mark_list_ages};
    Kept old_count{item_count};
    Kept old_data{loaded_files[LOADED_DATA_FILE]};
    Kept old_table{loaded_files[LOADED_ITEM_TABLE]};
    Kept old_categories{loaded_files[LOADED_ITEM_CATEGORIES]};
    Kept old_stray{stray_record()};
    Kept old_matrix{stray_matrix()};
    // The fixture's record pools are zero. End the list at its first.
    Kept old_pool{effect_record_pools[0]};
    effect_record_pools[0].kind = EFFECT_NO_KIND;
    loaded_files[LOADED_DATA_FILE].data = &data;
    loaded_files[LOADED_ITEM_TABLE].data = &table;
    loaded_files[LOADED_ITEM_CATEGORIES].data = &categories;
    item_count = KIND + 1;
    for (int i = 0; i < CHARACTERS; ++i) {
        character_hands[i].brought = static_cast<unsigned char>(20 + i);
    }
    stray_record() = 7;

    const Axes axes;
    matrix_stack_reset();
    ItemPlacement placement;
    item_placement_reset(&placement);
    placement.item = KIND;
    placement.move = ITEM_MOVE_GONE;
    placement.stage = 0;
    placement.room = 0;
    const auto serial = [&](unsigned char owner) {
        placement.owner = owner;
        const auto slot = item_unit_make(&placement);
        assert(slot < UNITS);
        const auto made = item_states[units[slot].record].serial;
        item_infos[units[slot].record].in_use = 0;
        unit_reset(&units[slot]);
        return made;
    };
    units[WIELDER].record = WIELDER_RECORD;
    assert(serial(WIELDER) == 20 + WIELDER_RECORD - 1);
    stray_matrix() = nullptr;
    assert(serial(UNIT_NONE) == 20 - 1);
    // Enough trails have run. The count is now the low byte of the first run
    // of contact marks that unit 26 uses, or 0 without one.
    stray_matrix() = &matrix_base;
    mark_list_ages[26][0].run = nullptr;
    assert(serial(UNIT_NONE) == -1);
    alignas(256) static int marks[64];
    mark_list_ages[26][0].run = &marks[5];
    assert(serial(UNIT_NONE) == 5 * sizeof(int) - 1);
    std::puts("Ownerless items counted from the hand the Xbox reads");
}

// The save's list takes 64 blocks. Its neighbours must survive a fuller heap.
void check_kept_blocks()
{
    constexpr FileAddress LOW = 0x100000;
    constexpr int USED = KEPT_BLOCKS + 6;
    Kept old_blocks{file_blocks};
    Kept old_sorted{file_blocks_sorted};
    Kept old_low{loaded_files[LOADED_HEAP_LOW]};
    Kept old_high{loaded_files[LOADED_HEAP_HIGH]};
    Kept old_game{saved_game};
    loaded_files[LOADED_HEAP_LOW].data = reinterpret_cast<void *>(LOW);
    loaded_files[LOADED_HEAP_HIGH].data =
        reinterpret_cast<void *>(LOW + USED * FILE_BLOCK_ALIGN);
    for (auto &block : file_blocks) {
        file_block_reset(&block);
    }
    for (int i = 0; i < USED; ++i) {
        auto &block = file_blocks[i];
        block.used = block.kept = block.unrecorded = 1;
        block.owner = static_cast<unsigned short>(40 + i % 3);
        block.file = static_cast<unsigned short>(100 + i);
        block.start = LOW + i * FILE_BLOCK_ALIGN;
        block.end = block.start + FILE_BLOCK_ALIGN;
    }
    file_blocks_sorted = 0;
    Kept old_slots{saved_game.slot_blocks};
    kept_blocks_record();
    for (int i = 0; i < KEPT_BLOCKS; ++i) {
        assert(saved_game.kept_blocks[i].owner == 40 + i % 3 &&
               saved_game.kept_blocks[i].file == 100 + i);
    }
    assert(old_slots.unchanged());
    std::puts("A save kept the files its list has room for");
}

// Every file of the save's list can have another owner than the one before.
void check_kept_owners()
{
    // The console's array takes 10 owners, and the queue 32 requests.
    constexpr int OWNERS = KEPT_BLOCKS;
    Kept old_blocks{file_blocks};
    Kept old_queue{load_queue};
    Kept old_list{load_list};
    Kept old_game{saved_game};
    load_queue.head = load_queue.tail = 0;
    for (auto &request : load_queue.requests) {
        request.state = LOAD_FREE;
    }
    for (auto &block : file_blocks) {
        file_block_reset(&block);
    }
    // The last block's owner is not in the save.
    for (int i = 0; i <= OWNERS; ++i) {
        file_blocks[i].used = 1;
        file_blocks[i].owner = static_cast<unsigned short>(40 + i);
        if (i < OWNERS) {
            saved_game.kept_blocks[i] = {file_blocks[i].owner,
                                         static_cast<unsigned short>(200 + i)};
        }
    }
    saved_game.player_kept = 1;
    task_start(MAP_TASK, +[] { kept_files_load(7); });
    // Finish one request a step. The next run takes its place.
    for (int i = 0; i < OWNERS; ++i) {
        tasks_run();
        assert(task_state(MAP_TASK));
        auto &request = load_queue.requests[i % LOAD_REQUESTS];
        assert(request.state == LOAD_QUEUED &&
               request.kind == LOAD_LIST_NEAR_OWNER && request.map == 7 &&
               request.owner == 40 + i && request.files.count == 1 &&
               request.files.files[0] == 200 + i && !file_blocks[i].kept);
        request.state = LOAD_FREE;
        // Another task fills the shared list in the meantime.
        file_list_clear(&load_list);
        load_list_add(9);
    }
    tasks_run();
    assert(!task_state(MAP_TASK));
    for (int i = 0; i <= OWNERS; ++i) {
        assert(file_blocks[i].kept == (i < OWNERS));
    }
    std::puts("A save's files stayed loaded for each of their 64 owners");
}

// Every entry of a full inventory can belong to the same list.
void check_inventory_lists()
{
    constexpr int FIRST = 512; // past the two items that the flags add
    static struct {
        int offsets[FIRST + INVENTORY_ENTRIES];
        Item items[INVENTORY_ENTRIES];
    } table;
    Kept old_table{loaded_files[LOADED_ITEM_TABLE]};
    Kept old_count{item_count};
    Kept old_game{saved_game};
    Kept old_unit{units[0]};
    loaded_files[LOADED_ITEM_TABLE].data = &table;
    item_count = FIRST + INVENTORY_ENTRIES;
    units[0].record = 0;
    // Hold the items in the opposite of their order.
    for (int i = 0; i < INVENTORY_ENTRIES; ++i) {
        table.offsets[FIRST + i] =
            offsetof(decltype(table), items) + i * sizeof(Item);
        table.items[i].order = static_cast<unsigned char>(1 + i);
        auto &entry = saved_game.inventory[INVENTORY_ENTRIES - 1 - i];
        entry.item = static_cast<unsigned short>(FIRST + i);
        entry.count = static_cast<unsigned char>(1 + i);
    }
    const auto build = [](char list) {
        for (auto &item : table.items) {
            item.inventory_list = list;
        }
        inventory_lists_clear();
        inventory_lists_build();
    };
    saved_game.event_flags[EVENT_FLAG_EX_SYURI] = 0;
    saved_game.event_flags[EVENT_FLAG_SMOKEBOM] = 0;
    build(INVENTORY_LIST_USABLE);
    assert(inventory_usable_count == INVENTORY_ENTRIES);
    for (int i = 0; i < INVENTORY_ENTRIES; ++i) {
        assert(inventory_usable_ids[i] == FIRST + i &&
               inventory_usable_held[i] == 1 + i &&
               inventory_usable_marks[i] == INVENTORY_MARK_LISTED);
    }
    for (int i = 0; i < INVENTORY_LIST_SIZE; ++i) {
        assert(inventory_slot_0_ids[i] == ITEM_NONE &&
               inventory_slot_1_ids[i] == ITEM_NONE &&
               inventory_slot_2_ids[i] == ITEM_NONE &&
               inventory_slot_7_ids[i] == ITEM_NONE &&
               inventory_map_ids[i] == ITEM_NONE &&
               inventory_leveled_ids[i] == ITEM_NONE &&
               inventory_leveled_values[i] == INVENTORY_VALUE_NONE &&
               inventory_described_ids[i] == ITEM_NONE &&
               inventory_map_marks[i] == INVENTORY_MARK_EMPTY &&
               inventory_slot_1_marks[i] == INVENTORY_MARK_EMPTY);
    }
    // Two more join these without being held.
    saved_game.event_flags[EVENT_FLAG_EX_SYURI] = 1;
    saved_game.event_flags[EVENT_FLAG_SMOKEBOM] = 1;
    build(INVENTORY_LIST_SLOT_1);
    assert(inventory_slot_1_count == INVENTORY_ENTRIES + 2);
    int held = 0;
    for (int i = 0; i < inventory_slot_1_count; ++i) {
        held += inventory_slot_1_flags[i] == INVENTORY_FLAG_HELD;
        assert(i < 2 || inventory_slot_1_ids[i] == FIRST + i - 2);
    }
    assert(held == INVENTORY_ENTRIES && !inventory_usable_count &&
           inventory_usable_ids[0] == ITEM_NONE);
    // Down on slot 2's empty list leaves the cursor at row 255. The Xbox finds
    // no item to raise there. The marks of two empty places would read as one.
    constexpr int MARKS = INVENTORY_MARK_EMPTY << 8 | INVENTORY_MARK_EMPTY;
    table.offsets[MARKS] = offsetof(decltype(table), items);
    table.items[0].limit = 3;
    saved_game.inventory[0].item = MARKS;
    saved_game.inventory[0].count = 1;
    Kept old_levels{menu_levels};
    auto &level = menu_levels.levels[1];
    level.state = INVENTORY_SLOT_2_OPEN;
    level.row = 255;
    {
        Kept same_game{saved_game};
        inventory_sublist_return();
        assert(same_game.unchanged());
    }
    inventory_lists_clear();
    std::puts("Every entry of a full inventory fitted one list");
}

// An effect's rows are read twice, by its start and by effects_update.
Effect *start(unsigned char kind, Unit *unit, void *data)
{
    for (auto &effect : effects) {
        effect_reset(&effect);
    }
    [[maybe_unused]] auto made = effect_start(kind, unit, data, 1);
    assert(made && effects[0].used && effects[0].kind == kind);
    return &effects[0];
}

// Count the updates the effect sees before its slot is free again.
int lasts(const Effect *effect, unsigned char kind, int most)
{
    int count = 0;
    while (count < most) {
        ++count;
        play_steps = effect_kasek_animated_at;
        effects_update();
        if (!effect->used) {
            break;
        }
        assert(effect->kind == kind);
    }
    return count;
}

void check_high_kinds()
{
    Axes axes;
    Kept old_units{units};
    Kept old_effects{effects};
    Kept old_used{unit_used_by_effects};
    Kept old_steps{play_steps};
    Kept old_info{character_infos[WIELDER_RECORD]};
    Kept old_puffs{fade_drag_particles};
    Kept old_trails{trail_particles};
    Kept old_records{unit_effect_records[WIELDER]};
    std::memset(unit_effect_records[WIELDER], EFFECT_NO_RECORD,
                sizeof(unit_effect_records[WIELDER]));
    Unit &wielder = units[WIELDER];
    Unit &item = units[BLADE];
    wielder.family = UNIT_CHARACTER;
    wielder.kind = CHAR_KASEK;
    wielder.record = WIELDER_RECORD;
    wielder.alpha = 1;
    wielder.sounds_and_effects_off = 0;
    item.family = UNIT_ITEM;
    item.kind = ITEM_KATANA;
    item.record = 0;
    item.carrier = WIELDER;
    item.sounds_and_effects_off = 0;
    character_infos[WIELDER_RECORD].slot_items[0] = ITEM_KATANA;

    EffectImpactStart hit{};
    hit.direction = {0, 0, 1, 0};
    Effect *effect = start(EFFECT_ROD_HIT, &wielder, &hit);
    assert(lasts(effect, EFFECT_ROD_HIT, 100) == 26);
    effect = start(EFFECT_ROD_HIT, &wielder, &hit);
    lasts(effect, EFFECT_ROD_HIT, 10);
    // Its drawing turns and rises by these.
    assert(effect->rod_hit.turn > 1.0F && effect->rod_hit.offset.y > 0.4F);

    effect = start(EFFECT_EMPTY, &wielder, nullptr);
    assert(lasts(effect, EFFECT_EMPTY, 60) == 60);
    effect = start(EFFECT_PLAYER_BLOOD_BURST, &wielder, nullptr);
    assert(lasts(effect, EFFECT_PLAYER_BLOOD_BURST, 60) == 1);
    // The other way to start an effect reads the same rows.
    for (auto &each : effects) {
        effect_reset(&each);
    }
    float place[] = {1, 2, 3, 1};
    [[maybe_unused]] auto made =
        effect_start_at(EFFECT_EMPTY, place, nullptr, &wielder, 1);
    assert(made && effects[0].frame == effect_kind_meshes(EFFECT_EMPTY).first &&
           effects[0].life == effect_kind_meshes(EFFECT_EMPTY).life);
    assert(lasts(effects, EFFECT_EMPTY, 60) == 60);

    unsigned short variant = EFFECT_KASEK_FIRST_LIMB;
    effect = start(EFFECT_KASEK, &wielder, &variant);
    assert(lasts(effect, EFFECT_KASEK, 40) == 40);
    effect = start(EFFECT_BLAST_00, &item, nullptr);
    assert(lasts(effect, EFFECT_BLAST_00, 4) == 4);

    ParticleList *puffs =
        particle_list_take(nullptr, PARTICLE_DRAW_ANIMATED,
                           particle_step_fade_drag, &effect_meshes[0]);
    assert(puffs);
    fade_drag_particles = puffs;
    trail_particles = particle_list_take(nullptr, PARTICLE_DRAW_TRAILS,
                                         particle_step_trail, nullptr);
    assert(trail_particles);
    variant = EFFECT_WEAPON_FLASH_IMPACT;
    effect = start(EFFECT_WEAPON_FLASH, &wielder, &variant);
    // This state has no life of its own and keeps the row's.
    assert(lasts(effect, EFFECT_WEAPON_FLASH, 100) == 17);
    // So do a part spurt in any state but 0 and a star given no state.
    variant = 1;
    effect = start(EFFECT_PART_SPURT, &wielder, &variant);
    assert(lasts(effect, EFFECT_PART_SPURT, 100) == 17);
    item.move = 0;
    item.move_before = 0;
    effect = start(EFFECT_FU_SYURI, &item, nullptr);
    assert(lasts(effect, EFFECT_FU_SYURI, 100) == 17);
    particle_list_release(puffs);
    particle_list_release(trail_particles);
    std::puts("High effect kinds kept or released by their retail rows");
}

// Play the second key puzzle and hold off its last turn key until told.
int solve_church_keys(int last_press)
{
    constexpr int LEFT = PAD_LEFT_TRIGGER, RIGHT = PAD_RIGHT_TRIGGER;
    Pad &pad = pads[player_pads[0]];
    pad.pressed = pad.held = 0;
    church_keys_1_start(nullptr);
    // From position 0: down to 1, up to 4, down to 1 and up to 0.
    std::vector<int> turns;
    for (auto [key, count] : {std::pair{RIGHT, 9}, {LEFT, 3}, {RIGHT, 3}}) {
        turns.insert(turns.end(), count, key);
    }
    turns.insert(turns.end(), 9, LEFT);
    auto result = church_keys_step(nullptr);
    const auto rest = [&](int steps) {
        for (int i = 0; i < steps; ++i) {
            assert(result == PUZZLE_RUNNING);
            result = church_keys_step(nullptr);
        }
    };
    rest(19); // the fade
    for (size_t i = 0; i < turns.size(); ++i) {
        pad.pressed = pad.held = turns[i];
        rest(1);
        pad.pressed = 0;
        rest(19); // the turn, whose key is held to its end
        pad.held = 0;
        if (i + 1 == turns.size()) {
            pad.pressed = pad.held = last_press;
        }
        rest(1); // enters a step that ends here
        pad.pressed = pad.held = 0;
    }
    for (int i = 0; i < 100 && result == PUZZLE_RUNNING; ++i) {
        result = church_keys_step(nullptr);
    }
    return result;
}

// A key that comes as the last step is entered belongs to no step.
void check_church_keys()
{
    Kept old_pads{pads};
    // A data file of zeros has no row for the sounds of the wheel.
    const std::vector<int> rows(0x4000);
    Kept old_data{loaded_files[LOADED_DATA_FILE]};
    loaded_files[LOADED_DATA_FILE].data = const_cast<int *>(rows.data());
    // The fixture has no font for the caption.
    Kept old_help{church_keys_help};
    static char none[] = "";
    for (char *&help : church_keys_help) {
        help = none;
    }
    assert(solve_church_keys(0) == PUZZLE_SOLVED);
    assert(solve_church_keys(PAD_LEFT_TRIGGER) == PUZZLE_SOLVED);
    assert(solve_church_keys(PAD_RIGHT_TRIGGER) == PUZZLE_SOLVED);
    std::puts("The key puzzle stayed solved with a key on its last step");
}

// A mission starts a cluster of seven at each of the 35 spores.
void check_tomb_spores()
{
    EmptyMesh storage;
    storage.info = 0; // with no mesh to take, every node is null
    Model model{};
    model.file = storage.file();
    Kept old_mode{game_mode_running};
    Kept old_nodes{tomb_spore_nodes};
    game_mode_running = MODE_MISSION_PLAY;
    tomb_reset(nullptr);
    tomb_spores_start(&model);
    for ([[maybe_unused]] const ModelNode *node : tomb_spore_nodes) {
        assert(!node);
    }
    for (int i = 0; i < TOMB_SPORES; ++i) {
        assert(model_node_slots[i].node_at == &tomb_spore_nodes[i]);
    }
    tomb_reset(nullptr);
    std::puts("A mission's spores left their 35 node pointers alone");
}

// STG_RM_TMB02 places four nodes at the two points its own wisps start from.
void check_tomb_places()
{
    const Axes axes;
    EmptyMesh storage;
    Model model{};
    model.file = storage.file();
    static ModelNode hidden, placed[RM_TOMB_02_PLACE_NODES];
    static Stage stage;
    stage.model = &model;
    Kept old_places{rm_tomb_02_wisp_places};
    Kept old_first{tomb_wisps_mesh_0_node};
    Kept old_nodes{rm_tomb_01_place_nodes};
    Kept old_placed{rm_tomb_02_place_nodes};
    Kept old_wisp_nodes{tomb_wisp_nodes};
    Kept old_trail_nodes{tomb_wisp_trail_nodes};
    Kept old_slow_nodes{tomb_slow_wisp_nodes};
    Kept old_large_nodes{tomb_large_wisp_nodes};
    Kept old_scene{scene_current};
    Kept old_clock{scene_clock};
    Kept old_frame{map_frames[map_frame_current]};
    Kept old_count{matrix_pool_count};
    Kept old_steps{tasks_steps};
    Kept old_made{tasks_steps_made};
    tomb_wisps_mesh_0_node = &hidden;
    std::fill(std::begin(rm_tomb_01_place_nodes),
              std::end(rm_tomb_01_place_nodes), &hidden);
    std::fill(std::begin(tomb_wisp_nodes), std::end(tomb_wisp_nodes), &hidden);
    std::fill(std::begin(tomb_wisp_trail_nodes),
              std::end(tomb_wisp_trail_nodes), &hidden);
    std::fill(std::begin(tomb_slow_wisp_nodes), std::end(tomb_slow_wisp_nodes),
              &hidden);
    std::fill(std::begin(tomb_large_wisp_nodes),
              std::end(tomb_large_wisp_nodes), &hidden);
    for (int i = 0; i < RM_TOMB_02_PLACE_NODES; ++i) {
        rm_tomb_02_place_nodes[i] = &placed[i];
    }
    rm_tomb_02_wisp_places[0] = {10, 20, 30, 0};
    rm_tomb_02_wisp_places[1] = {40, 50, 60, 90};
    matrix_stack_reset();
    matrix_identity(&map_frames[map_frame_current].to_world);
    matrix_pool_count = 0;
    // With another step to come this frame, the nodes are placed, not queued.
    tasks_steps = 3;
    tasks_steps_made = 0;
    scene_current = 1;
    scene_clock = RM_TOMB_02_FALL_LAST + 1;
    StageMessage message{};
    message.id = STG_RM_TMB02;
    tomb_wisps_draw(&stage, &message);
    for (int i = 0; i < RM_TOMB_02_PLACE_NODES; ++i) {
        const float *m = placed[i].matrix->m;
        const float turned = i / 2;
        const float at = 30 * turned;
        assert(m[12] == 10 + at && m[13] == 20 + at && m[14] == 30 + at);
        assert(std::fabs(m[0] - (1 - turned)) < 1e-5F);
    }
    std::puts("The second tomb room's nodes stood at that room's points");
}

// A mission's links are a global, which can be anywhere from the data file.
void check_mission_links()
{
    constexpr unsigned short MAP = 40, STEPS = 3;
    struct Links {
        DataFile file;
        DataHeader header;
        int offsets[STEPS];
        DataLink links[STEPS];
    };
    // Ask for a page some 8 GB from the globals, past what an int can hold.
    const auto near = reinterpret_cast<uintptr_t>(units) & ~uintptr_t{0xffff};
    void *page = mmap(reinterpret_cast<void *>(near + (uintptr_t{8} << 30)),
                      sizeof(Links), PROT_READ | PROT_WRITE,
                      MAP_PRIVATE | MAP_ANON, -1, 0);
    assert(page != MAP_FAILED);
    assert(reinterpret_cast<uintptr_t>(page) - near > uintptr_t{4} << 30);
    auto *data = static_cast<Links *>(page);
    Kept old_data{loaded_files[LOADED_DATA_FILE]};
    Kept old_mode{game_mode_running};
    Kept old_map{map_current};
    Kept old_game{saved_game};
    loaded_files[LOADED_DATA_FILE].data = data;
    data->file.header = offsetof(Links, header);
    data->header.links = offsetof(Links, offsets);
    data->offsets[2] = offsetof(Links, links);
    data->links[0] = {MAP, 7, MAP + 1, 8, 9};
    data->links[1].to = MAP_NONE;
    map_current = MAP;
    game_mode_running = MODE_PLAY;
    unsigned short map = 0, stage = 0, exit = 0;
    assert(data_link_find(2, &map, &stage, &exit, 7));
    assert(map == MAP + 1 && stage == 8 && exit == 9);
    game_mode_running = MODE_MISSION_PLAY;
    chapter_links_build(CHAPTER_LINKS_MAP, MAP);
    assert(data_link_find(0, &map, &stage, &exit, 0));
    assert(map == MAP_IDS && stage == STAGE_ID_NONE && exit == 0);
    assert(!data_link_find(0, &map, &stage, &exit, 7));
    munmap(page, sizeof(Links));
    std::puts("A mission found its links far from the data file");
}

// Fill what a call finds unset on the stack and in the registers it keeps.
[[gnu::noinline]] void leave_behind(unsigned word)
{
    volatile unsigned stack[0x1000];
    for (auto &each : stack) {
        each = word;
    }
    asm volatile("fmov s8, %w0\nfmov s9, %w0\nfmov s10, %w0\n"
                 "fmov s11, %w0\nfmov s12, %w0\nfmov s13, %w0\n"
                 "fmov s14, %w0\nfmov s15, %w0"
                 :
                 : "r"(word));
}

// The fixture has no texts and no fonts. There is no text in a language past
// the last, and no image for any character.
struct Mute {
    Mute()
    {
        text_language = TEXT_LANGUAGES;
        for (auto &font : fonts) {
            font.reader.read = [](int *, const char *) { return 0; };
        }
    }
    Kept<unsigned char> language{text_language};
    Kept<Font[FONTS]> readers{fonts};
};

// Menu values that the console leaves unset, whatever the last call left.
void check_unset_menus()
{
    MenuLevel level{};
    Kept old_levels{menu_levels};
    Kept old_detail{item_detail_shown};
    Kept old_words{inventory_map_words};
    Kept old_word_count{inventory_map_word_count};
    const Mute mute;
    static unsigned short words[INVENTORY_LIST_SIZE];
    inventory_map_words = words;
    inventory_map_word_count = 1;
    // Both halves name the shop's list, which would show an item's details.
    constexpr unsigned LEFT = SHOP_LIST_BUY << 16 | SHOP_LIST_BUY;
    item_detail_shown = 0;
    for (auto *draw : {inventory_usable_draw, inventory_ninpo_draw,
                       inventory_cards_draw, inventory_maps_draw}) {
        leave_behind(LEFT);
        draw(&level, 0);
        assert(!item_detail_shown);
    }
    level.state = INVENTORY_MAP_LEAVING;
    leave_behind(LEFT);
    inventory_maps_draw(&level, 0);
    assert(list_page_choice == INVENTORY_CHOICE_MAP);
    item_view_reset();
    std::puts("The item view and a leaving map took no leftovers");
}

// Take the quads that a screen queues.
struct Quads {
    Quads()
    {
        quad_queue = {headers, corners, QUAD_QUEUE_SIZE, 0};
        draw_list_enabled = 1;
    }
    ~Quads()
    {
        draw_list.clear();
    }
    Kept<QuadQueue> queue{quad_queue};
    Kept<int> enabled{draw_list_enabled};
    static inline QuadHeader headers[QUAD_QUEUE_SIZE];
    static inline QuadCorners corners[QUAD_QUEUE_SIZE];
};

// The place of a quad on the television, as wide and as high as the picture
// makes it there. The height of the picture is 1.
struct ShownQuad {
    float left, right, top, bottom;
};

std::vector<ShownQuad> shown_quads()
{
    std::vector<ShownQuad> shown;
    for (unsigned i = 0; i < quad_queue.count; ++i) {
        const auto &corners = Quads::corners[i].corners;
        const auto [left, right] = std::ranges::minmax(
            corners, {}, [](const auto &corner) { return corner.x; });
        const auto [top, bottom] = std::ranges::minmax(
            corners, {}, [](const auto &corner) { return corner.y; });
        const float across = screen_aspect() / 720;
        shown.push_back(
            {left.x * across, right.x * across, top.y / 480, bottom.y / 480});
    }
    return shown;
}

// The mark at the left of the life bar is round on a 4:3 television. It must
// be the same circle at the same place on a 16:9 one, and the bar as long.
void check_round_mark()
{
    constexpr int IMAGES = 0x400;
    constexpr unsigned short LIFE = 100;
    Kept old_flags{present_parameters.Flags};
    Kept old_bank{image_banks[0]};
    Kept old_texture{paletted_textures[0]};
    Kept old_scale{sprite_width_scale};
    Kept old_layout{life_meter_layout};
    Kept old_most{life_meter_max};
    Kept old_length{life_meter_length};
    Kept old_restart{life_meter_restart};
    Kept old_total{player_script_total};
    std::vector<Image> images(IMAGES, {0, 0, 1, 1, 0, 64, 64});
    static D3DResource texture;
    image_banks[0] = {};
    image_banks[0].loaded = 1;
    image_banks[0].images = images.data();
    image_banks[0].image_count = IMAGES;
    paletted_textures[0] = {&texture, nullptr};
    sprite_width_scale = 1;
    // The menus' meter is the one of play, drawn without a map.
    life_meter_layout = LIFE_METER_SAVES;
    life_meter_max = life_meter_length = player_script_total = LIFE;
    const auto drawn = [&](unsigned flags, auto &&draw) {
        const Quads quads;
        present_parameters.Flags = flags;
        draw();
        return shown_quads();
    };
    // The game shifts what it places by half a pixel.
    const auto near = [](float a, float b) { return std::abs(a - b) < 2e-3F; };
    const auto both = [&](auto &&draw, float edge) {
        const auto narrow = drawn(0, draw);
        const auto wide = drawn(D3DPRESENTFLAG_WIDESCREEN, draw);
        assert(!narrow.empty() && narrow.size() == wide.size());
        // What the wider picture adds is on the other side of the edge.
        const float moved = edge * (ASPECT_WIDE - ASPECT_NARROW);
        for (size_t i = 0; i < narrow.size(); ++i) {
            const auto &a = narrow[i], &b = wide[i];
            assert(near(a.left + moved, b.left));
            assert(near(a.right + moved, b.right));
            assert(near(a.top, b.top) && near(a.bottom, b.bottom));
        }
        return narrow.size();
    };
    const auto meter = [] {
        life_meter_restart = 1;
        life_meter_draw(ITEM_NONE, LIFE, LIFE, 0, 0);
    };
    const auto pictures = both(meter, 0);
    // A panel across the screen still covers it, and one that reaches an edge
    // still does.
    for (const int x : {0, 164}) {
        for (const unsigned flags : {0U, unsigned(D3DPRESENTFLAG_WIDESCREEN)}) {
            const auto shown = drawn(flags, [&] {
                const ngb::KeptShape shape(ngb::KeptShape::left);
                Panel panel;
                panel_init(&panel, x, 0, 720 - x, 480);
                panel_queue(&panel);
            });
            assert(shown.size() == 1);
            assert(near(shown[0].right,
                        flags ? float(ASPECT_WIDE) : float(ASPECT_NARROW)));
            assert(near(shown[0].left, x * ASPECT_NARROW / 720));
        }
    }
    const auto across = drawn(D3DPRESENTFLAG_WIDESCREEN, [] {
        const ngb::KeptShape shape(ngb::KeptShape::middle);
        Sprite sprite;
        sprite_init(&sprite, 0, 0, 0, 0);
        sprite.scale_x = 720 / 64.0F;
        sprite_queue(&sprite);
    });
    assert(near(across[0].left, 0) && near(across[0].right, ASPECT_WIDE));
    // A text in the middle stays there with its own letters. Measured, it is
    // as many of the 720 pixels wide as it shows.
    Kept old_font{fonts[FONT_OTHER]};
    fonts[FONT_OTHER].reader.read = [](int *number, const char *) {
        *number = 1;
        return 1;
    };
    fonts[FONT_OTHER].reader.kerning = nullptr;
    Vector box[2];
    unsigned measured = 0;
    const auto letters = both(
        [&] {
            static const char text[] = "AAAA";
            Label label;
            label_init(&label, text, 360, 100, 0, FONT_OTHER);
            label.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_START);
            label_measure(&box[measured++], &label);
            label_draw(&label);
        },
        0.5F);
    assert(letters >= 4 && box[0].z > 0 && box[1].z == box[0].z * 0.75F);
    // The outermost of two counts, and nothing is left when it is gone.
    const auto picture = [] {
        Sprite sprite;
        sprite_init(&sprite, 0, 600, 40, 0);
        sprite_queue(&sprite);
    };
    both(
        [&] {
            const ngb::KeptShape outer(ngb::KeptShape::right);
            const ngb::KeptShape inner(ngb::KeptShape::left);
            picture();
        },
        1);
    const auto after = drawn(D3DPRESENTFLAG_WIDESCREEN, picture);
    assert(near(after[0].right - after[0].left, 64 * ASPECT_WIDE / 720));
    std::printf(
        "The life meter's %zu pictures have one shape in 4:3 and 16:9\n",
        pictures);
}

// A piece used with 90 in hand has no place in the row of nine.
void check_full_row()
{
    constexpr int HEADING = 0x1b6, PIECES = 9;
    const Quads quads;
    Kept old_bank{image_banks[0]};
    Kept old_texture{paletted_textures[0]};
    Kept old_game{saved_game};
    std::vector<Image> images(PIECES + 2, {0, 0, 1, 1, 0, 8, 8});
    static D3DResource texture;
    image_banks[0] = {};
    image_banks[0].loaded = 1;
    image_banks[0].images = images.data();
    image_banks[0].first_image = HEADING;
    image_banks[0].image_count = PIECES + 2;
    paletted_textures[0] = {&texture, nullptr};
    Kept old_scale{sprite_width_scale};
    sprite_width_scale = 1;
    saved_game.pieces = PIECES_MOST;
    collection_raise_start(PIECES - 1);
    static MenuTabs tabs;
    collection_step_draw(&tabs, nullptr);
    collection_raise_active = 0;
    int drawn = 0;
    for (unsigned i = 0; i < quad_queue.count; ++i) {
        drawn += quads.headers[i].texture == &texture;
    }
    assert(drawn == 1 + PIECES);
    std::puts("A full collection drew its nine pieces and no tenth");
}

void check_closing_install()
{
    const Quads quads;
    Kept old_state{install_screen_state};
    Kept old_level{install_screen_level};
    const Mute mute;
    install_screen_state = INSTALL_SCREEN_CLOSING;
    install_screen_level = 1;
    leave_behind(0);
    install_screen_draw();
    // Each edge is black at the screen's border and clear at its other side.
    int edges = 0;
    for (unsigned i = 0; i < quad_queue.count; ++i) {
        const auto &corners = quads.corners[i].corners;
        const unsigned top = corners[0].color, bottom = corners[2].color;
        edges +=
            (top == 0xff000000 && !bottom) || (!top && bottom == 0xff000000);
    }
    assert(edges == 2);
    std::puts("The closing install screen kept both its black edges");
}

// Where a read of units[UNIT_NONE] lands in this build.
Unit &stray_unit()
{
    return *reinterpret_cast<Unit *>(reinterpret_cast<uintptr_t>(units) +
                                     UNIT_NONE * sizeof(Unit));
}

// A unit without a carrier takes what the console has past its units, which
// is zero until enough trails run, and not what this build has there.
void check_no_carrier()
{
    constexpr int OBJECT = 4, SHOT = 5;
    Unit &stray = stray_unit();
    Kept old_family{stray.family};
    Kept old_kind{stray.kind};
    Kept old_motion{stray.motion};
    Kept old_velocity{stray.velocities[2]};
    Kept old_units{units};
    Kept old_objects{object_states};
    Kept old_keys{carrier_keys};
    Kept old_next{trails[15].samples[10].next};
    Kept old_vertex{trails[14].vertices[459]};
    const TrailSample *&next =
        const_cast<const TrailSample *&>(trails[15].samples[10].next);
    next = nullptr;
    trails[14].vertices[459] = {};
    stray.family = UNIT_OBJECT;
    stray.kind = SOBJ_CH_KINKO;
    stray.motion = 0x6bb;
    stray.velocities[2] = {0, -1, 0, 0};

    // An object hung on nothing.
    units[OBJECT].record = 1;
    ObjectPlacement placement{};
    placement.unit = OBJECT;
    placement.carrier = UNIT_NONE;
    matrix_identity(&placement.matrix);
    object_attach(&placement);
    assert(carrier_keys[OBJECT].family == UNIT_CHARACTER &&
           !carrier_keys[OBJECT].kind);
    next = &trails[15].samples[11];
    object_attach(&placement);
    assert(carrier_keys[OBJECT].kind == 0x4de0);
    next = nullptr;

    // A weapon in no hand falls on it, straight down by the stray record.
    auto &strike = units[OBJECT].contacts[0].strikes[0];
    std::memset(static_cast<void *>(units[OBJECT].contacts), 0,
                sizeof(units[OBJECT].contacts));
    strike.used = 1;
    strike.striker = SHOT;
    units[SHOT].family = UNIT_ITEM;
    units[SHOT].kind = ITEM_KATANA;
    units[SHOT].carrier = UNIT_NONE;
    Kept old_count{item_count};
    item_count = 0; // without a table, no item has a category of its own
    ObjectCommand command{};
    command.words[0] = 3;
    object_states[1].move_requested = 0;
    transition_on_downward_strike(OBJECT, &command);
    assert(!object_states[1].move_requested);

    // The pendulum is not grabbed by a player who hangs from nothing.
    units[0].carrier = UNIT_NONE;
    Kept old_grip{pendulum_player_hangs};
    pendulum_player_hangs = 0;
    stray.kind = 0x16;
    object_drive_pendulum(OBJECT);
    assert(!pendulum_player_hangs);

    // An item without an owner passes for the player's until then.
    Kept old_state{item_current_state};
    static ItemState state;
    state.owner = UNIT_NONE;
    item_current_state = &state;
    const ItemCondition owned[] = {{ITEM_IF_OWNER_KIND, CHAR_RYU}, {}};
    assert(item_conditions_hold(owned));
    next = &trails[15].samples[11];
    assert(!item_conditions_hold(owned));
    // So does a shot in the air, which is why the player can parry one.
    constexpr int ENEMY = 6;
    static Move parry;
    parry.action = ACTION_TALLIED_PARRY_BY_MOVE;
    static MoveClass classes[] = {{MOVE_CLASS_END, 0, 1}};
    Kept old_override{unit_file_overrides[0]};
    void *sections[UNIT_SECTIONS]{};
    sections[UNIT_MOVES] = &parry;
    sections[UNIT_MOVE_CLASSES] = classes;
    unit_file_overrides[0] = {CHAR_RYU, sections};
    units[0].family = units[ENEMY].family = UNIT_CHARACTER;
    units[0].kind = CHAR_RYU;
    units[0].record = units[0].move = 0;
    units[ENEMY].record = 2;
    Kept old_info{character_infos[2]};
    character_infos[2].side = 1;
    Kept old_unit{item_current_unit};
    Kept old_item{item_current_info};
    static ItemInfo info;
    info.side = 0;
    item_current_info = &info;
    item_current_unit = &units[SHOT];
    std::memset(static_cast<void *>(units[SHOT].contacts), 0,
                sizeof(units[SHOT].contacts));
    units[SHOT].contacts[0].pairs[0].used = 1;
    units[SHOT].contacts[0].pairs[0].other = ENEMY;
    Kept old_length{item_command_lengths[ITEM_COMMAND_IF]};
    item_command_lengths[ITEM_COMMAND_IF] = {ITEM_COMMAND_IF,
                                             sizeof(ItemIfCommand)};
    ItemIfCommand script[3]{};
    script[0].code = script[1].code = ITEM_COMMAND_IF;
    script[0].kind = ITEM_TEST_PLAYER_PARRIES;
    script[0].mode = ITEM_IF_TRUE;
    script[1].kind = ITEM_TEST_ALWAYS;
    ItemIfCommand *at = script;
    next = nullptr;
    item_command_if(&at);
    assert(at == script + 1);
    // Once enough trails have run, the shot can't be parried.
    next = &trails[15].samples[11];
    at = script;
    item_command_if(&at);
    assert(at == script + 2);
    std::puts("Units without a carrier read what the Xbox has past its units");
}

// A move that sets no value for its step.
void check_unset_objects()
{
    constexpr int OBJECT = 4;
    const Axes axes;
    Kept old_unit{units[OBJECT]};
    Kept old_object{object_states[1]};
    Kept old_rows{spread_row_distances};
    Kept old_current{matrix_current};
    units[OBJECT].record = 1;
    units[OBJECT].move = 13;
    leave_behind(0x3f800000);
    spread_feature_step(OBJECT, nullptr);
    for ([[maybe_unused]] float distance : spread_row_distances) {
        assert(distance == 1.75F);
    }
    // The gate folds onto one place in the moves that give it no width.
    for (unsigned short move = 11; move <= 14; ++move) {
        leave_behind(0x3f800000);
        [[maybe_unused]] const float width =
            elevator_gate_width(move, 0, 90, 90);
        assert(width == 0);
    }
    // The swing starts over where no case has a place for its clock.
    Matrix first;
    for (auto *swing : {part_step_swing, part_step_swing_slow}) {
        for (float clock : {0.0F, 500.0F}) {
            matrix_identity(&matrix_current);
            object_states[1].clock = clock;
            leave_behind(0x3f800000);
            swing(OBJECT, nullptr, 1);
            if (clock == 0) {
                first = matrix_current;
            }
        }
        assert(!std::memcmp(&first, &matrix_current, sizeof(first)));
    }
    std::puts("Objects in a move without a value stood at rest");

    // Two stages set a linear fog without its alpha and its density.
    Kept old_fog{fog_state};
    for (auto *begin : {church_04_fog_begin, tailon_a_fog_begin}) {
        fog_state.current.color[3] = fog_state.current.density = NAN;
        leave_behind(0x7fc00000);
        begin(0);
        assert(!fog_state.current.color[3] && !fog_state.current.density);
    }
}
} // namespace

// The table rows are zero in the fixture. Give each high kind's row values
// which only that row has, so that a read of any other row shows.
void check_array_bounds()
{
    // The placeholder catalog is all zeros and has no end. The lists below look
    // up keys in it, and would read on until some later memory looks like one.
    Kept old_catalog{key_catalog[0]};
    key_catalog[0].id = KEYS;
    check_full_distortion_list();
    check_spray_table();
    check_emptied_hand();
    check_ownerless_item();
    check_kept_blocks();
    check_kept_owners();
    check_inventory_lists();
    check_church_keys();
    check_tomb_spores();
    check_tomb_places();
    check_mission_links();
    check_unset_menus();
    check_round_mark();
    check_full_row();
    check_closing_install();
    check_no_carrier();
    check_unset_objects();

    constexpr int RINGS = 0xe2, SPRAYS = 0xf2, NEAR = 0x97;
    Kept old_offsets{effect_outward_puffs_ring_offsets};
    Kept old_near{effect_meshes[NEAR]};
    // The blood burst's row lies in the second spray level.
    auto &burst = reinterpret_cast<EffectMeshes *>(
        spray_levels)[EFFECT_PLAYER_BLOOD_BURST - SPRAYS];
    Kept old_burst{burst};
    Kept old_effect{effects[0]};
    // The fixture's record pools are zero too. End the list at its first.
    Kept old_pool{effect_record_pools[0]};
    effect_record_pools[0].kind = EFFECT_NO_KIND;
    for (int kind = RINGS; kind < SPRAYS; ++kind) {
        EffectMeshes row{static_cast<short>(kind), 1, 1,
                         static_cast<short>(1000 + kind)};
        std::memcpy(
            reinterpret_cast<char *>(effect_outward_puffs_ring_offsets) +
                (kind - RINGS) * sizeof(row),
            &row, sizeof(row));
    }
    static Unit unit;
    unit.family = UNIT_CHARACTER;
    unit.alpha = 1;
    Effect *effect = start(EFFECT_EMPTY, &unit, nullptr);
    assert(effect->frame == EFFECT_EMPTY &&
           effect->life == 1000 + EFFECT_EMPTY);
    effect_reset(effect);
    check_high_kinds();

    // A period in the blood burst's row keeps it, so the row is really read.
    Kept old_unit{units[WIELDER]};
    Kept old_record{unit_effect_records[WIELDER][EFFECT_BLOOD]};
    unit_effect_records[WIELDER][EFFECT_BLOOD] = EFFECT_NO_RECORD;
    units[WIELDER].family = UNIT_CHARACTER;
    units[WIELDER].alpha = 1;
    burst = {0, 9, 4, 0};
    effect = start(EFFECT_PLAYER_BLOOD_BURST, &units[WIELDER], nullptr);
    assert(lasts(effect, EFFECT_PLAYER_BLOOD_BURST, 5) == 5);
    assert(effect->frame == 2);

    // A kind the table does hold still reads its own row.
    effect_meshes[NEAR] = {2, 4, 3, 40};
    effect = start(NEAR, &units[WIELDER], nullptr);
    assert(effect->frame == 2 && effect->life == 40);
    assert(lasts(effect, NEAR, 60) == 7);
}

// The same kinds with the rows built from the user's disc.
void check_disc_effect_rows()
{
    matrix_stack_reset();
    check_high_kinds();
    for (int kind = 0; kind < EFFECT_MESH_KINDS; ++kind) {
        assert(&effect_kind_meshes(kind) == &effect_meshes[kind]);
    }
}
