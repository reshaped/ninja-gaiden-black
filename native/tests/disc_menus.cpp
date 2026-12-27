// The pause menus over real play, driven by the pad. The fixture adds the
// items to the inventory. The loads, models and pictures that follow are the
// source's own.
#include "disc_files.h"
#include "disc_input.h"
#include "disc_picture.h"
#include "disc_read.h"
#include "flash_step_hooks.h"
#include "source_frame.h"
#include "character/info.h"
#include "content/disc.h"
#include "content/texture.h"
#include "content/xpr.h"
#include "file/block.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/mode.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "item/inventory.h"
#include "item/state.h"
#include "item/table.h"
#include "map/mark_box.h"
#include "menu/inventory.h"
#include "menu/inventory_lists.h"
#include "menu/level.h"
#include "menu/map_view.h"
#include "menu/options.h"
#include "menu/request.h"
#include "menu/tabs.h"
#include "model/model.h"
#include "online/screen.h"
#include "render/color.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"
#include "unit/create.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// From online/live.h and online/logon_screen.h, which bring the console's
// sockets with them.
extern int online_started, logon_state;
extern DWORD online_user_count;
constexpr int LOGON_CHOOSING = 0, LOGON_NEW_ACCOUNT = 1;

// The main menu's own table, which main_menu.cpp keeps to itself.
struct MainMenuChoice {
    int unlock;
    int mode;
};
extern const MainMenuChoice main_menu_choices[];
extern float map_mark_colors[MAP_MARK_VALUES][4];
extern BankSlot item_slots[ITEM_SLOTS];
bool player_may_open_menu();

namespace
{
template <class Done> void step_until(const char *what, Done done)
{
    for (int i = 0; i < 900; ++i) {
        if (done()) {
            return;
        }
        device_step({});
    }
    std::fprintf(stderr, "Menus: no %s, request %d level %d state %d\n", what,
                 menu_task_request, menu_levels.current,
                 menu_levels.levels[1].state);
    std::abort();
}

void press(const XINPUT_GAMEPAD &sample)
{
    device_step(sample);
    device_step({});
}

void press(WORD buttons)
{
    XINPUT_GAMEPAD sample{};
    sample.wButtons = buttons;
    press(sample);
}

void press_a()
{
    press(test_sample(0, 0, true));
}

bool in_play()
{
    return map_state == MAP_STATE_RUNNING && !play_menu_out &&
           !task_state(TASK_MENUS) && player_may_open_menu();
}

// Every block between two of the heap's marks, which the heap keeps apart.
std::vector<FileBlock> blocks_between(int first, int last)
{
    std::vector<FileBlock> found;
    const auto low = FileAddress(loaded_files[first].data);
    const auto high = FileAddress(loaded_files[last].data);
    assert(low >> 32 && high > low);
    for (const auto &block : file_blocks) {
        if (block.used && block.start < high && block.end > low) {
            assert(block.start >= low && block.end <= high);
            found.push_back(block);
        }
    }
    return found;
}

std::vector<FileBlock> slot_blocks()
{
    return blocks_between(LOADED_SLOT_ITEM_FILES, LOADED_SLOT_ITEM_FILES + 1);
}

void open_inventory()
{
    press(XINPUT_GAMEPAD_START);
    step_until("inventory", [] {
        const auto &tabs = menu_levels.levels[0];
        const auto &page = menu_levels.levels[1];
        return menu_task_request == MENU_REQUEST_INVENTORY &&
               menu_levels.current == 1 && tabs.item == MENU_TAB_EQUIP &&
               !page.state && !tabs.flags && !page.flags;
    });
}

// Close the inventory, then find the weapon's model in one of these blocks.
void close_with_model(unsigned short weapon)
{
    press(XINPUT_GAMEPAD_START);
    step_until("return to play", in_play);
    const Unit *held = nullptr;
    for (const auto &unit : units) {
        if (unit.family == UNIT_ITEM && unit.kind == weapon && unit.model) {
            held = &unit;
        }
    }
    assert(held);
    const auto model = FileAddress(held->model->file);
    const auto blocks = slot_blocks();
    assert(std::any_of(blocks.begin(), blocks.end(), [&](auto &block) {
        return block.kept && block.start <= model && model < block.end;
    }));
}

void equip_by_pad(unsigned short weapon)
{
    const auto &worn = character_infos[units[0].record].slot_items[0];
    assert(worn != weapon);
    const auto before = slot_blocks();
    open_inventory();
    auto &tabs = menu_levels.levels[0];
    auto &page = menu_levels.levels[1];
    const auto *ids = inventory_slot_0_ids;
    const auto *end = ids + inventory_slot_0_count;
    assert(std::find(ids, end, weapon) != end);
    for (int i = 0; ids[page.row] != weapon; ++i) {
        assert(i < inventory_slot_0_count);
        press(ids + page.row < std::find(ids, end, weapon)
                  ? XINPUT_GAMEPAD_DPAD_DOWN
                  : XINPUT_GAMEPAD_DPAD_UP);
        step_until("cursor", [&] { return !page.flags; });
    }
    press_a();
    step_until("equipped item",
               [&] { return worn == weapon && !tabs.flags && !page.flags; });

    // The files must sit in the slot's own span, kept for the slot.
    const auto after = slot_blocks();
    assert(!after.empty());
    for (const auto &block : after) {
        assert(block.kept);
        assert(std::none_of(before.begin(), before.end(),
                            [&](auto &old) { return old.file == block.file; }));
    }
    close_with_model(weapon);
    std::printf("Pad equipped item %u, %zu files in the slot's span, model "
                "bound\n",
                weapon, after.size());
}

// Synthetic. Another character's copy of the weapon, whose files are not
// loaded, must not take the ones in the player's slot.
void bind_other_owner(unsigned short weapon)
{
    auto *unit = std::find_if(std::begin(units), std::end(units), [](auto &u) {
        return u.family == UNIT_NO_FAMILY;
    });
    assert(unit != std::end(units));
    auto &state = item_states[ITEM_RECORDS - 1];
    const auto kept_unit = *unit;
    const auto kept_state = state;
    unit_reset(unit);
    unit->family = UNIT_ITEM;
    unit->kind = weapon;
    unit->stage = units[0].stage;
    unit->room = units[0].room;
    unit->record = ITEM_RECORDS - 1;
    auto bound = [&](unsigned char owner) {
        state.first_owner = state.owner = owner;
        unit->model = nullptr;
        unit->file = nullptr;
        unit_bind(unit);
        return unit->model || unit->file;
    };
    assert(!bound(5));
    assert(bound(0));
    *unit = kept_unit;
    state = kept_state;
    std::puts("Synthetic item of another owner left the slot's files alone");
}

// A continue finds the equipped item's files gone. The fixture drops them
// behind the open inventory. Closing it must load them again in their span.
void rebuild_slot(unsigned short weapon)
{
    open_inventory();
    const auto before = slot_blocks();
    const auto low = FileAddress(loaded_files[LOADED_SLOT_ITEM_FILES].data);
    const auto high =
        FileAddress(loaded_files[LOADED_SLOT_ITEM_FILES + 1].data);
    file_blocks_set_kept_in_range(low, high, 0);
    load_queue_unload_range(low, high);
    step_until("empty slot", [] { return slot_blocks().empty(); });
    close_with_model(weapon);
    const auto after = slot_blocks();
    for (const auto &old : before) {
        assert(std::any_of(after.begin(), after.end(), [&](auto &block) {
            return block.file == old.file && block.kept;
        }));
    }
    std::printf("Slot files dropped by the fixture, %zu loaded again in the "
                "slot's span\n",
                after.size());
}

struct MapPicture {
    ngb::content::XprResource page;
    std::span<const std::byte> colors;
    std::vector<std::byte> disc_colors;
};

MapPicture map_picture()
{
    auto *image = image_find(map_view.image);
    assert(image);
    auto *pair = paletted_texture(image->texture);
    assert(pair && pair->texture && pair->palette);
    for (const auto &bank : image_banks) {
        const auto base = uintptr_t(bank.file);
        if (!bank.loaded || uintptr_t(pair->palette) < base ||
            uintptr_t(pair->palette) >= uintptr_t(bank.data)) {
            continue;
        }
        const auto *block =
            std::find_if(std::begin(file_blocks), std::end(file_blocks),
                         [&](auto &b) { return b.used && b.start == base; });
        assert(block != std::end(file_blocks));
        const std::span live(reinterpret_cast<const std::byte *>(base),
                             block->end - base);
        ngb::content::XprView view(live,
                                   ngb::content::XprLayout::registered_bank);
        auto named = [&](const void *header) {
            for (const auto &item : view.resources) {
                if (item.header.bytes().data() == header) {
                    return item;
                }
            }
            std::abort();
        };
        const auto palette = named(pair->palette).data.bytes();

        // Only the marks' entries may differ from the file on the disc.
        const auto file = disc_file(*mounted_disc, block->file);
        const size_t data = uintptr_t(bank.data) - base;
        const size_t entries = palette.data() - live.data();
        assert(file.size() > data && file.size() <= live.size());
        const size_t marks = entries + 0xe0 * 4;
        assert(
            !std::memcmp(live.data() + data, file.data() + data, marks - data));
        const size_t rest = entries + palette.size();
        assert(!std::memcmp(live.data() + rest, file.data() + rest,
                            file.size() - rest));
        const auto *original =
            reinterpret_cast<const std::byte *>(file.data()) + entries;
        return {named(pair->texture),
                palette,
                {original, original + palette.size()}};
    }
    std::abort();
}

bool draws_image(const ngb::frame::Frame &frame,
                 const ngb::content::Image &expected)
{
    return std::any_of(
        frame.draws().begin(), frame.draws().end(), [&](auto &draw) {
            return draw.state.texture &&
                   std::ranges::equal(draw.state.texture->rgba, expected.rgba);
        });
}

// Whether the next frame draws the map with these palette entries.
bool frame_shows(const MapPicture &map, std::span<const std::byte> colors)
{
    const auto expected = ngb::content::texture_image(map.page, colors);
    picture_screen("map", 0);
    device_step({});
    return draws_image(picture_take(), expected);
}

void map_by_pad()
{
    const auto buttons = action_buttons(PAD_ACTION_MAP);
    XINPUT_GAMEPAD sample{};
    if (buttons & PAD_BACK) {
        sample.wButtons = XINPUT_GAMEPAD_BACK;
    } else {
        for (int i = 0; i < 8; ++i) {
            sample.bAnalogButtons[i] = buttons & (PAD_A << i) ? 255 : 0;
        }
    }
    press(sample);
    step_until("map", [] {
        return menu_task_request == MENU_REQUEST_MAP_ITEM &&
               menu_levels.current == 1 && map_view.shown &&
               map_view.marker_shown && !menu_levels.levels[1].flags;
    });
    // The bank can load after the page's turn. The page colors the marks on its
    // next turn, before it first draws the picture.
    device_step({});
    const auto map = map_picture();
    assert(!std::ranges::equal(map.colors, map.disc_colors));
    assert(frame_shows(map, map.colors));

    // The fixture visits one more place. The next frame must show its color.
    auto &mark = saved_game.map_marks[map_view.picture_index][0];
    const auto kept = mark;
    const std::vector<std::byte> old(map.colors.begin(), map.colors.end());
    mark = kept == 1 ? 2 : 1;
    device_step({});
    unsigned entry;
    std::memcpy(&entry, map.colors.data() + 0xe0 * 4, 4);
    assert(entry == color_pack(map_mark_colors[mark]));
    assert(!std::memcmp(old.data(), map.colors.data(), 0xe0 * 4) &&
           !std::memcmp(old.data() + 0xe1 * 4, map.colors.data() + 0xe1 * 4,
                        old.size() - 0xe1 * 4));
    assert(frame_shows(map, map.colors));
    assert(!frame_shows(map, old));
    mark = kept;
    device_step({});
    assert(std::ranges::equal(map.colors, old));
    std::printf("Pad opened map picture %u, only its marks' colors changed, "
                "and the next frame drew them\n",
                map_view.picture_index);
    press(sample);
    step_until("return to play", in_play);
}

// The return to play drops the file blocks of the inventory's pictures, but
// their slots keep the banks. The inventory opens again on those pictures.
void reopen_by_pad()
{
    open_inventory();
    step_until("item pictures", [] {
        return !load_queue_busy_inline() &&
               std::none_of(
                   std::begin(item_slots), std::end(item_slots),
                   [](auto &slot) { return slot.state == BANK_SLOT_WAITING; });
    });
    press(XINPUT_GAMEPAD_START);
    step_until("return to play", in_play);
    std::vector<ngb::content::Image> kept;
    for (const auto &slot : item_slots) {
        if (slot.state != BANK_SLOT_LOADED) {
            continue;
        }
        const auto &bank = image_banks[slot.bank];
        assert(bank.loaded && FileAddress(bank.file) == slot.buffer);
        assert(std::ranges::none_of(file_blocks, [&](auto &block) {
            return block.used && block.start == slot.buffer;
        }));
        const auto file = disc_file(*mounted_disc, slot.file);
        const size_t data = uintptr_t(bank.data) - slot.buffer;
        assert(file.size() > data &&
               !std::memcmp(bank.data, file.data() + data, file.size() - data));
        const ngb::content::XprView view(file,
                                         ngb::content::XprLayout::image_bank);
        assert(view.resources.size() > 1);
        kept.push_back(ngb::content::texture_image(
            view.resources[0], view.resources[1].data.bytes()));
    }
    assert(!kept.empty());
    open_inventory();
    picture_screen("inventory", 0);
    device_step({});
    const auto frame = picture_take();
    const auto drawn = std::ranges::count_if(
        kept, [&](auto &image) { return draws_image(frame, image); });
    assert(drawn);
    press(XINPUT_GAMEPAD_START);
    step_until("return to play", in_play);
    std::printf("Pad opened the inventory again, and it drew %zd of %zu "
                "pictures that it had kept\n",
                drawn, kept.size());
}

// How the next picture shows each level.
ngb::frame::Gamma shown_gamma()
{
    picture_screen("options", 0);
    device_step({});
    return picture_take().gamma();
}

// One step of the brightness adds five to every level.
ngb::frame::Gamma brightened()
{
    ngb::frame::Gamma ramp;
    for (int i = 0; i < int(ramp.size()); ++i) {
        ramp[i] = static_cast<unsigned char>((std::min)(i + 5, 255));
    }
    return ramp;
}

// Go from the top page of the options to the gauges, turn the brightness up a
// step and come back.
void edit_options_by_pad(bool flash_step)
{
    auto &level = menu_levels.levels[0];
    const auto settle = [&] {
        step_until("options page", [&] { return !level.flags; });
    };
    const auto down_to = [&](int row) {
        for (int i = 0; level.item != row; ++i) {
            assert(i < LANGUAGE_PAGE_ROWS);
            press(XINPUT_GAMEPAD_DPAD_DOWN);
            settle();
        }
    };
    const auto open = [&] {
        const auto page = level.page;
        press_a();
        step_until("next options page",
                   [&] { return level.page != page && !level.flags; });
    };
    if (flash_step) {
        down_to(TOP_LANGUAGE_ROW);
        open();
        assert(level.page == OPTIONS_PAGE_LANGUAGE);
        down_to(FLASH_STEP_ROW);
        const auto subtitles = options_edited.subtitles;
        assert(!ngb::flash_step_edited && !ngb::flash_step_enabled);
        press(XINPUT_GAMEPAD_DPAD_RIGHT);
        assert(ngb::flash_step_edited && !ngb::flash_step_enabled);
        press(XINPUT_GAMEPAD_DPAD_LEFT);
        assert(!ngb::flash_step_edited &&
               options_edited.subtitles == subtitles);
        press(XINPUT_GAMEPAD_DPAD_RIGHT);
        down_to(FLASH_STEP_ROW + 1);
        press_a(); // Reset
        settle();
        assert(!ngb::flash_step_edited);
        press(XINPUT_GAMEPAD_DPAD_UP);
        settle();
        assert(level.item == FLASH_STEP_ROW);
        press(XINPUT_GAMEPAD_DPAD_RIGHT);
        assert(ngb::flash_step_edited);
        down_to(LANGUAGE_PAGE_ROWS - 1);
        open(); // leave General
        assert(!ngb::flash_step_enabled);
    }
    down_to(TOP_SCREEN_ROW);
    open();
    down_to(GAUGES_PAGE_ROW);
    open();
    down_to(BRIGHTNESS_ROW);
    assert(shown_gamma() == ngb::frame::plain_gamma);
    press(XINPUT_GAMEPAD_DPAD_RIGHT);
    assert(shown_gamma() == brightened());
    for (int i = 0; i < 2; ++i) {
        const auto page = level.page;
        XINPUT_GAMEPAD back{};
        back.bAnalogButtons[1] = 255; // B
        press(back);
        step_until("last options page",
                   [&] { return level.page != page && !level.flags; });
    }
    std::printf("Pad turned the brightness up, and the picture followed\n");
}

// Ranking asks for a flag first. The network then does not start, and the
// screen lists no account and goes back to the main menu.
void rank_by_pad()
{
    XINPUT_GAMEPAD back{};
    back.bAnalogButtons[1] = 255; // B
    const auto rest = [] {
        for (int wait = 0; wait < 40; ++wait) {
            device_step({});
        }
    };
    const auto page_open = [](int page) {
        const auto &level = menu_levels.levels[0];
        return game_mode == MODE_OPTIONS && task_state(TASK_MENUS) &&
               menu_levels.phase == MENU_PHASE_RUN && level.page == page &&
               !level.flags;
    };
    rest();
    press(XINPUT_GAMEPAD_DPAD_UP);
    rest();
    press_a();
    step_until("question about the flag", [] {
        return game_mode == MODE_ONLINE && online_screen_offline;
    });
    rest();
    press_a();
    step_until("flags", [&] { return page_open(1); });
    press(XINPUT_GAMEPAD_DPAD_RIGHT);
    rest();
    press(back);
    step_until("options", [&] { return page_open(0); });
    press(back);
    step_until("ranking", [] {
        return game_mode == MODE_ONLINE && task_state(ONLINE_SCREEN_TASK) &&
               !online_screen_offline;
    });
    rest();
    assert(!online_started && !online_user_count);
    press_a();
    step_until("new account", [] { return logon_state == LOGON_NEW_ACCOUNT; });
    rest();
    press(back);
    step_until("accounts", [] { return logon_state == LOGON_CHOOSING; });
    press(back);
    step_until("main menu after the ranking", [] {
        return game_mode == MODE_MAIN_MENU && task_state(TASK_MENUS);
    });
    std::puts("Pad opened Ranking without a network and came back");
}
} // namespace

void check_inventory()
{
    // The route ends with the scene skip's Start still held.
    device_step({});
    step_until("play", in_play);
    inventory_add(ITEM_FLAIL, 1);
    equip_by_pad(ITEM_FLAIL);
    bind_other_owner(ITEM_FLAIL);
    rebuild_slot(ITEM_FLAIL);
    const auto map = item_with_word(mark_box_current);
    assert(map != ITEM_NONE);
    inventory_add(map, 1);
    map_by_pad();
    reopen_by_pad();
}

void check_options()
{
    // No game is saved, so the cursor opens on New Game and skips Load Game.
    assert(!system_save.save_order.count);
    int options = 0, downs = 1;
    while (main_menu_choices[options].mode != MODE_OPTIONS) {
        ++options;
    }
    for (int i = 2; i < options; ++i) {
        downs += unlock_is_on(main_menu_choices[i].unlock) == 1;
    }
    for (int i = 0; i < downs; ++i) {
        press(XINPUT_GAMEPAD_DPAD_DOWN);
        for (int wait = 0; wait < 30; ++wait) {
            device_step({});
        }
    }
    press_a();
    step_until("Options", [] {
        return game_mode == MODE_OPTIONS && task_state(TASK_MENUS) &&
               menu_task_request == MENU_REQUEST_OPTIONS &&
               menu_levels.phase == MENU_PHASE_RUN &&
               !menu_levels.levels[0].flags;
    });
    const bool flash_step = std::getenv("NGB_TEST_FLASH_OPTIONS");
    edit_options_by_pad(flash_step);
    auto &bank = image_banks[0];
    const auto &place = loaded_files[LOADED_IMAGE_BANK_0];
    assert(bank.loaded && bank.file == place.data);

    // B leaves. The mode reads bank 0 again before the main menu returns. The
    // fixture spoils a byte first, or the old bytes could pass for new ones.
    const auto spoiled = reinterpret_cast<unsigned char *>(bank.data);
    *spoiled ^= 0xff;
    XINPUT_GAMEPAD sample{};
    sample.bAnalogButtons[1] = 255;
    press(sample);
    bool released = false;
    step_until("main menu", [&] {
        released |= !bank.loaded;
        return game_mode == MODE_MAIN_MENU && task_state(TASK_MENUS);
    });
    assert(ngb::flash_step_enabled == flash_step);
    assert(released && bank.loaded && bank.in_use && bank.file == place.data);
    const auto start = FileAddress(place.data);
    const auto *block =
        std::find_if(std::begin(file_blocks), std::end(file_blocks),
                     [&](auto &b) { return b.used && b.start == start; });
    assert(block != std::end(file_blocks) && start >> 32);
    assert(block->file == IMAGE_BANK_0_FILE && block->end <= place.end);
    assert(shown_gamma() == brightened());
    const auto file = disc_file(*mounted_disc, IMAGE_BANK_0_FILE);
    const size_t data = uintptr_t(bank.data) - uintptr_t(bank.file);
    assert(file.size() > data &&
           !std::memcmp(bank.data, file.data() + data, file.size() - data));
    std::printf("Pad left Options, bank 0 reloaded in its place, %zu bytes\n",
                file.size());
    rank_by_pad();
}
