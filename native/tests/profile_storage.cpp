#include "profile.h"
#include "arm_save_text.h"
#include "profile_storage.h"
#include "app/save_devices.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/world.h"
#include "input/pad.h"
#include "map/link.h"
#include "menu/options.h"
#include "menu/save_summary.h"
#include "menu/saves_screen.h"
#include "menu/wheel_cursor.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "screen/shade.h"
#include "system/main.h"
#include "system/task.h"
#include <CommonCrypto/CommonDigest.h>
#include <sqlite3.h>
#include <xbox.h>

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <unistd.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

extern void system_save_load();

namespace
{
const auto validate = reinterpret_cast<SaveCheck>(system_save_is_valid);
int read(SystemSave &record)
{
    return save_read(SAVE_FILE_TITLE, nullptr, &record, sizeof record, validate,
                     nullptr, 0);
}

int write(SystemSave &record)
{
    return save_write(SAVE_FILE_TITLE, nullptr, &record, sizeof record,
                      validate, nullptr, 0);
}

struct Connection {
    sqlite3 *db = nullptr;
    explicit Connection(const char *path)
    {
        assert(sqlite3_open(path, &db) == SQLITE_OK);
    }
    ~Connection()
    {
        assert(sqlite3_close(db) == SQLITE_OK);
    }
    void exec(const char *sql)
    {
        assert(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK);
    }
    // The first column of every row, a line each.
    std::string rows(const char *sql)
    {
        sqlite3_stmt *query;
        assert(sqlite3_prepare_v2(db, sql, -1, &query, nullptr) == SQLITE_OK);
        std::string rows;
        int status;
        while ((status = sqlite3_step(query)) == SQLITE_ROW) {
            rows +=
                reinterpret_cast<const char *>(sqlite3_column_text(query, 0));
            rows += '\n';
        }
        assert(status == SQLITE_DONE);
        sqlite3_finalize(query);
        return rows;
    }
    // Every row's slot, revision, digest and contents.
    std::string games()
    {
        return rows("SELECT slot||':'||revision||':'||hex(digest)||hex(payload)"
                    " FROM games ORDER BY slot");
    }
    std::string settings()
    {
        return rows("SELECT revision||':'||hex(payload) FROM settings");
    }
    // What a replaced row kept, in the forms above, oldest first. A profile
    // that never replaced a damaged row has no table for them.
    std::string damaged()
    {
        if (rows("SELECT 1 FROM sqlite_schema WHERE name='damaged'").empty()) {
            return "";
        }
        return rows("SELECT ifnull(slot||':','')||revision||':'||"
                    "ifnull(hex(digest),'')||hex(payload) FROM damaged"
                    " ORDER BY id");
    }
    // Make every change of one kind fail while f runs.
    template <class F> void refusing(const std::string &change, F f)
    {
        exec(("CREATE TRIGGER refused BEFORE " + change +
              " BEGIN SELECT RAISE(ABORT,'refused'); END")
                 .c_str());
        f();
        exec("DROP TRIGGER refused");
    }
    void bind(const char *sql, const void *bytes, size_t size,
              const void *digest = nullptr)
    {
        sqlite3_stmt *query;
        assert(sqlite3_prepare_v2(db, sql, -1, &query, nullptr) == SQLITE_OK);
        assert(sqlite3_bind_blob(query, 1, bytes, int(size), SQLITE_STATIC) ==
               SQLITE_OK);
        if (digest) {
            assert(sqlite3_bind_blob(query, 2, digest, CC_SHA256_DIGEST_LENGTH,
                                     SQLITE_STATIC) == SQLITE_OK);
        }
        assert(sqlite3_step(query) == SQLITE_DONE);
        assert(sqlite3_finalize(query) == SQLITE_OK);
    }
    void put(const SystemSave &save)
    {
        bind("UPDATE settings SET payload=?1", &save, sizeof save);
    }
    // Store a payload that a build with other rules or another layout could
    // have written. Its digest is good.
    void put(int slot, const std::vector<std::byte> &payload)
    {
        unsigned char digest[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256(payload.data(), CC_LONG(payload.size()), digest);
        const auto sql = "INSERT INTO games VALUES(" + std::to_string(slot) +
                         ",1,?1,?2) ON CONFLICT DO UPDATE SET"
                         " payload=excluded.payload,digest=excluded.digest";
        bind(sql.c_str(), payload.data(), payload.size(), digest);
    }
    std::vector<std::byte> game(int slot)
    {
        const auto sql =
            "SELECT hex(payload) FROM games WHERE slot=" + std::to_string(slot);
        const auto text = rows(sql.c_str());
        std::vector<std::byte> payload(text.size() / 2);
        for (size_t i = 0; i < payload.size(); ++i) {
            payload[i] =
                std::byte(std::stoi(text.substr(2 * i, 2), nullptr, 16));
        }
        return payload;
    }
    // Damage a payload in place, without a new revision or digest.
    void damage(int slot, int offset, const void *bytes, int size)
    {
        sqlite3_blob *blob;
        assert(sqlite3_blob_open(db, "main", "games", "payload", slot, 1,
                                 &blob) == SQLITE_OK);
        assert(sqlite3_blob_write(blob, bytes, size, offset) == SQLITE_OK);
        assert(sqlite3_blob_close(blob) == SQLITE_OK);
    }
};

// SQLite sleeps between its tries to take a lock, and reads the clock to know
// when to give up. Here a sleep only moves the clock on, and the first one can
// end the lock that the profile waits for.
class LockWaits
{
  public:
    static inline std::function<void()> first;
    LockWaits()
    {
        assert(system && system->iVersion >= 2);
        vfs = *system;
        vfs.zName = "ngb-lock-waits";
        vfs.xSleep = [](sqlite3_vfs *, int microseconds) {
            slept += microseconds;
            if (auto end = std::exchange(first, nullptr)) {
                end();
            }
            return microseconds;
        };
        vfs.xCurrentTimeInt64 = [](sqlite3_vfs *, sqlite3_int64 *time) {
            const int result = system->xCurrentTimeInt64(system, time);
            *time += slept / 1000;
            return result;
        };
        assert(sqlite3_vfs_register(&vfs, 1) == SQLITE_OK);
    }
    ~LockWaits()
    {
        assert(!first && sqlite3_vfs_unregister(&vfs) == SQLITE_OK);
        assert(sqlite3_vfs_register(system, 1) == SQLITE_OK);
    }

  private:
    static inline sqlite3_vfs *system = sqlite3_vfs_find(nullptr);
    static inline sqlite3_int64 slept;
    sqlite3_vfs vfs{};
};

// What f prints to stderr.
template <class F> std::string errors(F f)
{
    std::fflush(stderr);
    std::FILE *file = std::tmpfile();
    const int terminal = dup(STDERR_FILENO);
    assert(file && terminal >= 0);
    assert(dup2(fileno(file), STDERR_FILENO) == STDERR_FILENO);
    f();
    std::fflush(stderr);
    assert(dup2(terminal, STDERR_FILENO) == STDERR_FILENO);
    close(terminal);
    std::string text(std::ftell(file), '\0');
    std::rewind(file);
    assert(std::fread(text.data(), 1, text.size(), file) == text.size());
    std::fclose(file);
    return text;
}

using Bytes = std::vector<std::byte>;

// The live game, without the native pointers that a save leaves out.
Bytes game_bytes()
{
    auto *start = reinterpret_cast<const std::byte *>(&saved_game);
    Bytes bytes(start, start + sizeof saved_game);
    std::fill_n(bytes.begin() + offsetof(SavedGame, slot_blocks),
                sizeof saved_game.slot_blocks, std::byte{});
    return bytes;
}

// Fill the live game with values that depend on the seed. The time also
// goes in the save's name, so each seed gives a slot a different name.
Bytes make_game(unsigned seed)
{
    auto *bytes = reinterpret_cast<unsigned char *>(&saved_game);
    unsigned value = seed;
    for (size_t i = 0; i < sizeof saved_game; ++i) {
        value = value * 1664525 + 1013904223;
        bytes[i] = value >> 24;
    }
    // The game's writers keep these in range, and the profile checks them.
    saved_game.play_mode = PLAY_MODE_STORY;
    saved_game.chapter = CHAPTER_NONE;
    saved_game.difficulty = seed % DIFFICULTIES;
    saved_game.kept_chapter = seed % CHAPTERS;
    saved_game.player_set = seed % 8;
    saved_game.player_set_chosen = PLAYER_SET_NONE;
    saved_game.shade_preset = seed % SHADE_COLOR_PRESETS;
    saved_game.play_time = seed * 60 * 60 * 60;
    saved_game.player_health_total = seed;
    return game_bytes();
}

// Start with nothing in memory, as a new process does.
void forget_saves()
{
    std::memset(&saved_game, 0, sizeof saved_game);
    std::memset(&system_save, 0, sizeof system_save);
    std::memset(&save_slots, 0, sizeof save_slots);
}

// Break the chain of pages that holds a save. Each page of a long value starts
// with the number of the next one. Nothing may have the file open.
void damage_page(const char *path, int slot)
{
    Bytes payload;
    size_t page_size;
    {
        Connection other(path);
        payload = other.game(slot);
        page_size = std::stoul(other.rows("PRAGMA page_size"));
    }
    std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
    std::string contents(std::filesystem::file_size(path), '\0');
    assert(file.read(contents.data(), contents.size()));
    const std::string part(reinterpret_cast<const char *>(payload.data()) +
                               payload.size() / 2,
                           64);
    const auto found = contents.find(part);
    assert(found != contents.npos &&
           contents.find(part, found + 1) == contents.npos);
    const char beyond[] = {0x7f, -1, -1, -1};
    file.seekp(found / page_size * page_size);
    assert(file.write(beyond, sizeof beyond).flush());
}

// Wait for the game's own worker to list the saves.
void run_listing()
{
    save_list_read_start(&save_slots);
    assert(!finished_listing());
    unsigned long code;
    do {
        service_listing();
    } while (GetExitCodeThread(save_slots.thread, &code) &&
             code == STILL_ACTIVE);
    assert(!code);
    const auto *calls = finished_listing();
    assert(calls && calls->busy == 1 && calls->done == 1 && calls->mounts == 1);
}

void list_saves()
{
    forget_saves();
    run_listing();
}

// What game_boot does with the settings, and the listing that follows. After a
// refused read the game writes no settings until its notice is answered.
void boot_saves()
{
    forget_saves();
    const int result = read(system_save);
    system_save_unread = result != SAVE_OK && result != SAVE_NOT_FOUND;
    if (result != SAVE_OK) {
        for (int i = 0; i < SAVE_SLOTS; ++i) {
            system_save.save_order.slots[i] = i;
        }
    }
    run_listing();
}

void check_free(int slot)
{
    const auto &entry = save_slots.entries[slot];
    assert(entry.result == SAVE_LIST_EMPTY && !entry.directory[0] &&
           !entry.name[0] && save_summaries[slot].state == SAVE_SUMMARY_EMPTY);
}

// The slots listed must be the first count, in slot order.
void check_order(int count)
{
    assert(system_save.save_order.count == count);
    for (int slot = 0; slot < SAVE_SLOTS; ++slot) {
        assert(system_save.save_order.slots[slot] == slot);
        if (slot >= count) {
            check_free(slot);
        }
    }
    assert(save_game_count() == (count ? count : -1));
}

void check_failed(int slot, int result)
{
    const auto &entry = save_slots.entries[slot];
    const auto &summary = save_summaries[slot];
    assert(entry.result == result && entry.directory[0]);
    assert(save_name_number(entry.name, MAX_GAMENAME) == slot + 1);
    assert(summary.state == SAVE_SUMMARY_FAILED &&
           summary.picture == SAVE_PICTURE_FAILED);
    make_game(99);
    Bytes before(sizeof saved_game);
    std::memcpy(before.data(), &saved_game, before.size());
    assert(save_read(SAVE_FILE_GAME, entry.name, &saved_game, sizeof saved_game,
                     nullptr, nullptr, 0) == result);
    assert(save_game_read(entry.directory, &saved_game, sizeof saved_game,
                          nullptr, nullptr, 0) == result);
    assert(!std::memcmp(before.data(), &saved_game, before.size()));
}

// Load through the reader that a continue uses. It finds the save by name,
// then records the slot and may keep the caller's choice of player set.
void check_load(int slot, Bytes expected)
{
    make_game(98);
    auto keep = [&](size_t offset, unsigned char value) {
        expected[offset] = std::byte(value);
    };
    keep(offsetof(SavedGame, save_slot), slot);
    if (launch_type != LDT_TITLE) {
        keep(offsetof(SavedGame, player_set), saved_game.player_set);
        keep(offsetof(SavedGame, player_set_chosen),
             saved_game.player_set_chosen);
    }
    assert(saved_game_load(slot));
    assert(game_bytes() == expected);
    for (auto *blocks : saved_game.slot_blocks) {
        assert(!blocks);
    }
}

void check_saved(int slot, unsigned seed, const Bytes &expected)
{
    assert(save_slots.entries[slot].result == SAVE_OK);
    assert(save_summaries[slot].state == SAVE_SUMMARY_USED &&
           save_summaries[slot].health == seed);
    check_load(slot, expected);
}
} // namespace

TemporaryProfile::TemporaryProfile()
{
    namespace fs = std::filesystem;
    auto pattern =
        (fs::canonical(fs::temp_directory_path()) / "ngb-profile-XXXXXX")
            .string();
    auto *folder = mkdtemp(pattern.data());
    assert(folder);
    path = fs::path(folder) / "profile.sqlite";
}
TemporaryProfile::~TemporaryProfile()
{
    std::error_code error;
    std::filesystem::remove_all(path.parent_path(), error);
    assert(!error);
}

int64_t stored(const char *query)
{
    sqlite3 *db = nullptr;
    sqlite3_stmt *row = nullptr;
    assert(sqlite3_open_v2(ngb::Profile::filename(), &db, SQLITE_OPEN_READONLY,
                           nullptr) == SQLITE_OK);
    assert(sqlite3_prepare_v2(db, query, -1, &row, nullptr) == SQLITE_OK);
    assert(sqlite3_step(row) == SQLITE_ROW);
    const auto value = sqlite3_column_int64(row, 0);
    assert(sqlite3_finalize(row) == SQLITE_OK);
    assert(sqlite3_close(db) == SQLITE_OK);
    return value;
}

static void check_settings_storage()
{
    namespace fs = std::filesystem;
    TemporaryProfile mount;
    const auto &path = mount.path;
    SystemSave source{};
    system_save_reset(&source);
    assert(system_save_is_valid(&source));
    SystemSave candidate = source;
    candidate.play_time += 1000;
    {
        ngb::Profile profile(path.c_str());
        SystemSave output{};
        assert(read(output) == SAVE_NOT_FOUND && profile.revision() == 0);
        // Another session can be the first to store any.
        Connection first(path.c_str());
        first.exec("INSERT INTO settings VALUES(1,1,zeroblob(1288))");
        assert(write(source) == SAVE_IO_FAILED && profile.revision() == 0);
        assert(ngb::Profile::unsaved_settings() ==
               std::string_view("Another session has stored newer settings."));
        first.exec("DELETE FROM settings");
        assert(write(source) == SAVE_OK && profile.revision() == 1);
        assert(!ngb::Profile::unsaved_settings());
        auto invalid = candidate;
        ++invalid.version;
        assert(write(invalid) == SAVE_REFUSED && profile.revision() == 1);
        assert(!profile.flash_step_enabled());
        ngb::Profile::save_flash_step(true);
        assert(profile.flash_step_enabled() && profile.revision() == 1);

        // A real reader lets BEGIN IMMEDIATE and UPDATE succeed but prevents
        // the writer acquiring the exclusive lock needed to commit.
        Connection reader(path.c_str());
        reader.exec("BEGIN; SELECT * FROM settings");
        ngb::Profile::save_flash_step(false);
        assert(ngb::Profile::unsaved_settings() &&
               profile.flash_step_enabled());
        reader.exec("COMMIT");
        ngb::Profile::save_flash_step(true);
        assert(!ngb::Profile::unsaved_settings());
        reader.exec("BEGIN; SELECT * FROM settings");
        assert(write(candidate) == SAVE_IO_FAILED);
        assert(profile.revision() == 1);
        assert(ngb::Profile::unsaved_settings() ==
               std::string_view("database is locked"));
        reader.exec("COMMIT");
        assert(write(candidate) == SAVE_OK);
        assert(!ngb::Profile::unsaved_settings());
        assert(write(source) == SAVE_OK && profile.revision() == 3);
        reader.exec("UPDATE settings SET revision=1");
    }
    {
        ngb::Profile cold(path.c_str());
        assert(cold.flash_step_enabled());
        ngb::Profile::save_flash_step(false);
        assert(!cold.flash_step_enabled());
        SystemSave output{};
        assert(read(output) == SAVE_OK && cold.revision() == 1);
        assert(!std::memcmp(&output, &source, sizeof source));
        assert(write(candidate) == SAVE_OK && cold.revision() == 2);
        Connection newer(path.c_str());
        newer.exec("UPDATE settings SET revision=revision+1");
        assert(write(source) == SAVE_IO_FAILED && cold.revision() == 2);
        assert(ngb::Profile::unsaved_settings() ==
               std::string_view("Another session has stored newer settings."));
        // The game reads its settings again at the main menu. What it could
        // not store is gone then, whatever it stores later.
        assert(read(output) == SAVE_OK && cold.revision() == 3);
        assert(write(candidate) == SAVE_OK && cold.revision() == 4);
        assert(ngb::Profile::unsaved_settings());
        newer.exec("UPDATE settings SET revision=3");
        assert(read(output) == SAVE_OK && cold.revision() == 3);
        assert(!std::memcmp(&output, &candidate, sizeof candidate));

        // A damaged row must not touch the caller. The next write keeps its
        // bytes, or fails and leaves the row where it was.
        newer.exec("UPDATE settings SET payload=zeroblob(length(payload))");
        const auto zeros = newer.settings();
        assert(read(output) == SAVE_REFUSED && cold.revision() == 3);
        assert(!std::memcmp(&output, &candidate, sizeof candidate));
        newer.exec("BEGIN; SELECT * FROM settings");
        assert(write(source) == SAVE_IO_FAILED && cold.revision() == 3);
        newer.exec("COMMIT");
        assert(newer.settings() == zeros && newer.damaged().empty());
        assert(write(source) == SAVE_OK && cold.revision() == 4);
        assert(newer.damaged() == zeros);
        assert(read(output) == SAVE_OK);
        assert(!std::memcmp(&output, &source, sizeof source));
        assert(write(candidate) == SAVE_OK && cold.revision() == 5);
        assert(newer.damaged() == zeros);

        // The copy and the replacement succeed or fail together.
        newer.exec("UPDATE settings SET payload=zeroblob(length(payload))");
        assert(read(output) == SAVE_REFUSED);
        const auto again = newer.settings();
        for (auto *change : {"INSERT ON damaged", "UPDATE ON settings"}) {
            newer.refusing(change,
                           [&] { assert(write(source) == SAVE_IO_FAILED); });
            assert(newer.settings() == again && newer.damaged() == zeros);
        }

        // A row that changed after it was refused is not the one to replace.
        newer.exec("UPDATE settings SET revision=revision+1");
        const auto changed = newer.settings();
        assert(write(source) == SAVE_IO_FAILED);
        assert(newer.settings() == changed && newer.damaged() == zeros);

        // Another length means another layout, which must stay as it is.
        newer.exec("UPDATE settings SET payload=x'01'");
        const auto other = newer.settings();
        assert(read(output) == SAVE_WRONG_SIZE && cold.revision() == -1);
        assert(!std::memcmp(&output, &source, sizeof source));
        assert(write(source) == SAVE_REFUSED);
        assert(newer.settings() == other && newer.damaged() == zeros);
    }
    auto check_mount_refused = [&](const fs::path &file) {
        try {
            ngb::Profile refused(file.c_str());
            assert(false);
        } catch (const std::runtime_error &) {
        }
    };
    {
        // The game drops the result of a settings write, so it must not run
        // over settings that it cannot replace.
        Connection newer(path.c_str());
        const auto other = newer.settings();
        check_mount_refused(path);
        assert(newer.settings() == other);
        newer.exec("UPDATE settings SET payload=zeroblob(1288)");
        ngb::Profile accepted(path.c_str());
    }
    {
        Connection newer(path.c_str());
        newer.exec("PRAGMA user_version=777");
        check_mount_refused(path);
    }
    {
        // The folder can lie behind a link. A link in place of the file is
        // refused.
        const auto folder = path.parent_path();
        const auto elsewhere = folder / "elsewhere";
        fs::create_directory(elsewhere);
        fs::create_directory_symlink(elsewhere, folder / "link");
        const auto linked = folder / "link/profile.sqlite";
        {
            ngb::Profile mounted(linked.c_str());
            assert(ngb::Profile::filename() == elsewhere / "profile.sqlite");
        }
        fs::rename(elsewhere / "profile.sqlite", elsewhere / "saves.sqlite");
        fs::create_symlink("saves.sqlite", elsewhere / "profile.sqlite");
        check_mount_refused(linked);
        check_mount_refused(elsewhere / "profile.sqlite");
        check_mount_refused(folder / "missing/profile.sqlite");
    }
    auto foreign = path.parent_path() / "unrelated.sqlite";
    {
        Connection other(foreign.c_str());
        other.exec("CREATE TABLE original(value INTEGER)");
        check_mount_refused(foreign);
        other.exec("SELECT * FROM original");
    }

    std::puts("Cold settings revision 1 survived a failed commit. A damaged "
              "row was replaced and kept. Stale writers, other layouts and "
              "other databases rejected.");
}

namespace
{
// Enter the main menu from the title, which is where the game reads its
// settings again and repairs them. Return whether it showed its notice, which
// waits for A.
bool enter_main_menu()
{
    static bool entered;
    entered = false;
    mode_left = MODE_MENU_FADE;
    auto &pressed = pads[player_pads[0]].pressed;
    pressed = 0;
    task_start(TASK_MENUS, [] {
        system_save_load();
        entered = true;
        task_end_current_inline();
    });
    for (int turn = 0; turn < 10; ++turn) {
        tasks_run();
    }
    const bool notice = !entered;
    if (notice) {
        assert(system_save_unread);
        pressed = PAD_A;
        tasks_run();
        pressed = 0;
    }
    assert(entered && !task_state(TASK_MENUS));
    return notice;
}

// Each of these reaches an array of the game's through a field that nothing
// else checks. A count of 200 is the one that stopped the game at every boot.
const std::function<void(SystemSave &)> settings_out_of_range[] = {
    [](SystemSave &save) { save.save_order.count = 200; },
    [](SystemSave &save) { save.save_order.count = SAVE_SLOTS + 1; },
    [](SystemSave &save) { save.save_order.slots[0] = SAVE_SLOTS; },
    [](SystemSave &save) { save.save_order.slots[29] = SAVE_SLOTS; },
    [](SystemSave &save) {
        save.save_order.count = 2;
        save.save_order.slots[1] = save.save_order.slots[0];
    },
    [](SystemSave &save) { save.save_chosen = SAVE_SLOTS; },
    [](SystemSave &save) { save.button_actions[9] = BUTTON_ACTIONS; },
    [](SystemSave &save) { save.button_actions[0] = -1; },
    [](SystemSave &save) { save.voice_language = LANGUAGES; },
    [](SystemSave &save) { save.subtitles = 3; },
    [](SystemSave &save) { save.vibration = 2; },
    [](SystemSave &save) { save.first_person_tilt_inverted = 2; },
    [](SystemSave &save) { save.underwater_stick_inverted = 2; },
    [](SystemSave &save) { save.full_width = 2; },
};

void check_settings_range()
{
    TemporaryProfile mount;
    ngb::Profile profile(mount.path.c_str());
    Connection other(mount.path.c_str());
    SystemSave source{}, output{};
    system_save_reset(&source);
    // As at boot. With every slot in the order once, only the limit on the
    // count refuses a count past the end.
    for (int i = 0; i < SAVE_SLOTS; ++i) {
        source.save_order.slots[i] = i;
    }
    assert(read(output) == SAVE_NOT_FOUND && write(source) == SAVE_OK);
    const auto row = other.settings();
    for (const auto &change : settings_out_of_range) {
        auto bad = source;
        change(bad);
        // Something wrote over the settings in memory. The game would drop a
        // refusal, so the run ends and the row stays.
        try {
            write(bad);
            assert(false);
        } catch (const std::logic_error &) {
        }
        assert(other.settings() == row);
        // The ranking screen reads with no check of its own.
        other.put(bad);
        output = source;
        for (auto check : {validate, SaveCheck()}) {
            assert(save_read(SAVE_FILE_TITLE, nullptr, &output, sizeof output,
                             check, nullptr, 0) == SAVE_REFUSED);
            assert(!std::memcmp(&output, &source, sizeof output));
        }
        other.put(source);
        assert(read(output) == SAVE_OK && other.settings() == row);
    }
    // The ends of each range, and a full list.
    source.save_order.count = SAVE_SLOTS;
    for (int i = 0; i < SAVE_SLOTS; ++i) {
        source.save_order.slots[i] = SAVE_SLOTS - 1 - i;
    }
    source.save_chosen = SAVE_SLOTS - 1;
    source.button_actions[0] = 0;
    source.button_actions[9] = BUTTON_ACTIONS - 1;
    source.voice_language = LANGUAGES - 1;
    source.subtitles = 2;
    source.vibration = source.full_width = 1;
    source.first_person_tilt_inverted = source.underwater_stick_inverted = 1;
    source.emblem = EMBLEMS;
    assert(write(source) == SAVE_OK && read(output) == SAVE_OK);
    assert(!std::memcmp(&output, &source, sizeof output));
    assert(other.damaged().empty());
}

// Launch over settings that the game must refuse, with one save on the disk.
void check_settings_recovery(void (*damage)(Connection &))
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    steps_per_second = 60;
    language = LANGUAGE_ENGLISH;
    {
        // The first launch has no row, no notice and nothing to keep.
        ngb::Profile profile(path);
        boot_saves();
        assert(!enter_main_menu() && profile.revision() == 1);
        make_game(1);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        system_save.story_reached = 5;
        system_save_write();
        assert(profile.revision() == 2);
    }
    Connection other(path);
    damage(other);
    const auto damaged = other.settings();
    {
        ngb::Profile profile(path);
        boot_saves();
        check_order(1);
        system_save_write();
        assert(system_save_unread && other.settings() == damaged);
        assert(enter_main_menu() && !system_save_unread);
        assert(profile.revision() == 3 && other.damaged() == damaged);
        check_order(1);
        assert(!system_save.story_reached);
        system_save.story_reached = 2;
        system_save_write();
        assert(profile.revision() == 4);
    }
    {
        // The next launch is clean and keeps what the last one stored.
        ngb::Profile profile(path);
        boot_saves();
        assert(!system_save_unread && !enter_main_menu());
        assert(system_save.story_reached == 2 && profile.revision() == 4);
        check_order(1);
        assert(other.damaged() == damaged);
    }
    const auto good = system_save;
    damage(other);
    {
        // Another session can repair them before this one's main menu. The game
        // then shows no notice, and still stores nothing until the next launch.
        ngb::Profile profile(path);
        boot_saves();
        other.put(good);
        assert(!ngb::Profile::unsaved_settings());
        assert(!enter_main_menu() && system_save_unread);
        const auto row = other.settings();
        system_save_write();
        assert(other.settings() == row && ngb::Profile::unsaved_settings());
        system_save_unread = 0;
    }
}

void damage_version(Connection &other)
{
    other.exec("UPDATE settings SET payload=zeroblob(length(payload))");
}

// The settings are in order but for the count of saves.
void damage_order(Connection &other)
{
    auto bad = system_save;
    bad.save_order.count = 200;
    other.put(bad);
}
} // namespace

static void check_settings_recovery()
{
    tasks_init();
    check_settings_range();
    check_settings_recovery(damage_version);
    check_settings_recovery(damage_order);
    std::puts("The main menu's notice replaced damaged settings once and the "
              "next launch read them back.");
}

// Another program holds the file while the game uses it.
static void check_locks()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    {
        ngb::Profile profile(path);
        boot_saves();
        assert(!enter_main_menu());
        system_save.story_reached = 5;
        make_game(1);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        system_save_write();
    }
    Connection other(path);
    auto hold = [&](const char *lock) {
        other.exec(lock);
        LockWaits::first = [&] { other.exec("COMMIT"); };
    };
    const auto waited = [] { return !LockWaits::first; };
    hold("BEGIN IMMEDIATE");
    ngb::Profile profile(path);
    assert(waited());

    // A lock that stays stops the run at the game's first read.
    SystemSave output;
    other.exec("BEGIN EXCLUSIVE");
    try {
        read(output);
        assert(false);
    } catch (const std::runtime_error &) {
    }
    other.exec("COMMIT");

    // The game reads its settings at boot and again at the main menu.
    hold("BEGIN EXCLUSIVE");
    boot_saves();
    assert(waited() && !system_save_unread && system_save.story_reached == 5);
    check_order(1);
    hold("BEGIN EXCLUSIVE");
    assert(!enter_main_menu() && waited() && system_save.story_reached == 5);
    hold("BEGIN; SELECT * FROM settings");
    system_save.story_reached = 6;
    system_save_write();
    assert(waited() && profile.revision() == 3);

    // Later it makes the read fail. The good row must stay, and the writes that
    // the game thinks it made must leave a trace.
    const auto row = other.settings();
    other.exec("BEGIN EXCLUSIVE");
    assert(read(output) == SAVE_IO_FAILED && profile.revision() == -1);
    other.exec("COMMIT");
    system_save.story_reached = 7;
    assert(!ngb::Profile::unsaved_settings());
    assert(errors(system_save_write) ==
           "Settings write refused. The last read of them failed.\n");
    assert(ngb::Profile::unsaved_settings());
    assert(other.settings() == row);
    std::puts("Short locks were waited out. A long one cost no settings on the "
              "disk, and the refused write was reported.");
}

// A synthetic save, and settings that the game must refuse at its next boot.
static std::string damaged_settings;
void make_damaged_settings(const char *path, bool order)
{
    steps_per_second = 60;
    system_save_unread = 0;
    {
        ngb::Profile profile(path);
        list_saves();
        system_save_reset(&system_save);
        SystemSave none;
        assert(read(none) == SAVE_NOT_FOUND);
        make_game(1);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        system_save.story_reached = 5;
        system_save_write();
        assert(profile.revision() == 1);
    }
    Connection other(path);
    order ? damage_order(other) : damage_version(other);
    damaged_settings = other.settings();
    forget_saves();
}

// The game may not write settings until the player answers its notice. After
// that the old row must be aside, and the save must still be listed.
void check_damaged_settings(const ngb::Profile &profile, bool answered)
{
    Connection other(ngb::Profile::filename());
    assert(system_save_unread == !answered);
    if (!answered) {
        assert(other.settings() == damaged_settings && other.damaged().empty());
        return;
    }
    assert(other.damaged() == damaged_settings && profile.revision() >= 2);
    assert(save_slots.entries[0].result == SAVE_OK);
    assert(system_save.save_order.count == 1 && !system_save.story_reached);
    std::printf("Damaged settings are aside, revision %lld replaced them\n",
                (long long)profile.revision());
}

static void check_game_storage()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    Bytes first, second, third;
    SaveListEntry entry;
    // The name of a save gives its time. world_reset sets this rate at boot.
    steps_per_second = 60;
    {
        ngb::Profile profile(path);
        // Nothing has looked at the disk, so the slots are unknown.
        std::memset(&save_slots, 0, sizeof save_slots);
        for (auto &slot : save_slots.entries) {
            slot.result = SAVE_LIST_EMPTY;
        }
        make_game(1);
        assert(save_list_write_new(&save_slots) == SAVE_LIST_EMPTY);
        assert(save_game_count() == -1);

        list_saves();
        check_order(0);
        first = make_game(1);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        entry = save_slots.entries[0];
        assert(entry.directory[0] && entry.name[0]);
        assert(profile.game_revision(0) == 1);
        check_order(1);
    }
    {
        ngb::Profile profile(path);
        assert(profile.game_revision(0) == -1 &&
               profile.game_revision(1) == -1);
        list_saves();
        check_order(1);
        assert(!std::memcmp(&entry, &save_slots.entries[0], sizeof entry));
        check_saved(0, 1, first);
        second = make_game(2);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        check_order(2);
        check_load(0, first);
        check_load(1, second);

        // The previous name and directory end with the previous revision.
        first = make_game(3);
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
        assert(profile.game_revision(0) == 2 && profile.game_revision(1) == 1);
        assert(!save_name_equal(entry.name, save_slots.entries[0].name,
                                MAX_GAMENAME));
        const auto before = game_bytes();
        const char16_t *stale = entry.name;
        for (auto *name : {stale, u""}) {
            assert(save_read(SAVE_FILE_GAME, name, &saved_game,
                             sizeof saved_game, nullptr, nullptr,
                             0) == SAVE_NOT_FOUND);
        }
        assert(save_game_read(entry.directory, &saved_game, sizeof saved_game,
                              nullptr, nullptr, 0) == SAVE_IO_FAILED);
        assert(game_bytes() == before);
        check_load(0, first);
    }
    {
        ngb::Profile profile(path);
        list_saves();
        check_order(2);
        check_saved(0, 3, first);
        check_saved(1, 2, second);

        // A reader lets the update run but prevents its commit. The game's
        // list keeps the save that is still on the disk.
        Connection reader(path);
        const auto rows = reader.games();
        entry = save_slots.entries[0];
        reader.exec("BEGIN; SELECT * FROM games");
        make_game(4);
        assert(save_list_write_over(&save_slots, 0) == SAVE_IO_FAILED);
        assert(save_list_write_new(&save_slots) == SAVE_LIST_EMPTY);
        assert(!std::memcmp(&entry, &save_slots.entries[0], sizeof entry));
        check_load(0, first);
        reader.exec("COMMIT");
        assert(reader.games() == rows && profile.game_revision(0) == 2);
        third = make_game(5);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        check_order(3);

        // Damage the contents of slot 0 and the name in slot 1.
        const std::byte flipped = ~first[100];
        reader.damage(0, MAX_GAMENAME * sizeof(WCHAR) + 100, &flipped, 1);
        const char16_t nothing[MAX_GAMENAME]{};
        reader.damage(1, 0, nothing, sizeof nothing);
    }
    {
        ngb::Profile profile(path);
        list_saves();
        check_order(3);
        check_failed(0, SAVE_REFUSED);
        check_failed(1, SAVE_REFUSED);
        check_saved(2, 5, third);

        // None of these names may reach the source's array index.
        Connection other(path);
        char16_t endless[MAX_GAMENAME];
        std::fill_n(endless, MAX_GAMENAME, u'1');
        char16_t outside[MAX_GAMENAME] = u"99.";
        char16_t neighbor[MAX_GAMENAME] = u"3.";
        for (auto *name : {endless, outside, neighbor}) {
            other.damage(1, 0, name, MAX_GAMENAME * sizeof *name);
            list_saves();
            check_order(3);
            check_failed(1, SAVE_REFUSED);
            check_saved(2, 5, third);
        }
        other.exec("UPDATE games SET payload=x'01' WHERE slot=0;"
                   "UPDATE games SET digest=zeroblob(1000) WHERE slot=1");
        list_saves();
        check_order(3);
        check_failed(0, SAVE_WRONG_SIZE);
        check_failed(1, SAVE_REFUSED);

        // The player may replace a save that cannot be read. Its bytes move
        // aside in the same commit, or stay where they were.
        const auto rows = other.games();
        const auto lost = other.rows(
            "SELECT slot||':'||revision||':'||hex(digest)||hex(payload)"
            " FROM games WHERE slot<2 ORDER BY slot");
        other.exec("BEGIN; SELECT * FROM games");
        first = make_game(6);
        assert(save_list_write_over(&save_slots, 0) == SAVE_IO_FAILED);
        other.exec("COMMIT");
        assert(other.games() == rows && other.damaged().empty());
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
        second = make_game(7);
        const auto one_left = other.games(), one_kept = other.damaged();
        for (auto *change : {"INSERT ON damaged", "UPDATE ON games"}) {
            other.refusing(change, [] {
                assert(save_list_write_over(&save_slots, 1) == SAVE_IO_FAILED);
            });
            assert(other.games() == one_left && other.damaged() == one_kept);
        }
        assert(save_list_write_over(&save_slots, 1) == SAVE_OK);
        assert(profile.game_revision(0) == 3 && profile.game_revision(1) == 2);
        assert(other.damaged() == lost);
        check_load(0, first);
        check_load(1, second);
        check_load(2, third);

        // A save in good order is replaced without a copy.
        first = make_game(6);
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
        check_load(0, first);
        assert(other.damaged() == lost);
    }
    {
        // A whole save of another length comes from another layout. The game
        // lists it as damaged, but saving over it fails where the player can
        // see it, and a new save goes to another slot.
        ngb::Profile profile(path);
        Connection other(path);
        auto shorter = other.game(0);
        shorter.resize(shorter.size() - 4);
        other.put(3, shorter);
        const auto rows = other.games(), kept = other.damaged();
        list_saves();
        check_order(4);
        check_failed(3, SAVE_WRONG_SIZE);
        make_game(10);
        assert(save_list_write_over(&save_slots, 3) == SAVE_REFUSED);
        assert(save_slots.status == SAVE_REFUSED);
        assert(profile.game_revision(3) == -1);
        assert(other.games() == rows && other.damaged() == kept);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        check_order(5);
        other.exec("DELETE FROM games WHERE slot>2");
    }
    {
        // Each of these reaches an array of the game's, in a save that is
        // whole. The offsets skip the pointers that a save leaves out.
        struct Change {
            size_t offset;
            int size, value, legal;
            unsigned char play_mode = PLAY_MODE_STORY;
        };
        const Change changes[] = {
            {offsetof(SavedGame, difficulty), 1, DIFFICULTIES,
             DIFFICULTIES - 1},
            {offsetof(SavedGame, chapter), 1, MISSIONS, MISSIONS - 1},
            {offsetof(SavedGame, chapter), 1, CHAPTER_NONE, 0,
             PLAY_MODE_MISSION},
            {offsetof(SavedGame, chapter), 1, CHAPTER_ROWS, CHAPTER_ROWS - 1,
             PLAY_MODE_CHAPTER_ROW},
            {offsetof(SavedGame, chapter), 1, CHAPTER_NONE, 0,
             PLAY_MODE_CHAPTER_ROW},
            {offsetof(SavedGame, kept_chapter), 1, CHAPTERS, CHAPTERS - 1},
            {offsetof(SavedGame, player_set), 1, 8, 7},
            {offsetof(SavedGame, player_set_chosen), 1, 8, 7},
            {offsetof(SavedGame, shade_preset), 4, SHADE_COLOR_PRESETS,
             SHADE_COLOR_PRESETS - 1},
            {offsetof(SavedGame, shade_preset), 4, -1, 0},
        };
        ngb::Profile profile(path);
        Connection other(path);
        const auto start = other.games();
        for (const auto &change : changes) {
            auto live = [&](int value) {
                saved_game.play_mode = change.play_mode;
                std::memcpy(reinterpret_cast<std::byte *>(&saved_game) +
                                change.offset,
                            &value, change.size);
            };
            list_saves();
            const auto rows = other.games(), kept = other.damaged();
            // The save screen reports a refusal. Every slot stays as it was.
            make_game(6);
            live(change.value);
            assert(save_list_write_over(&save_slots, 0) == SAVE_REFUSED);
            assert(save_slots.status == SAVE_REFUSED);
            assert(save_list_write_new(&save_slots) == SAVE_LIST_EMPTY);
            assert(other.games() == rows && system_save.save_order.count == 3);

            // The same save on the disk is listed as damaged, and the player
            // may replace it.
            make_game(6);
            live(change.legal);
            assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
            const auto legal = game_bytes();
            check_load(0, legal);
            auto payload = other.game(0);
            std::memcpy(payload.data() + MAX_GAMENAME * sizeof(WCHAR) +
                            change.offset - sizeof saved_game.slot_blocks,
                        &change.value, change.size);
            other.put(0, payload);
            const auto refused = other.rows(
                "SELECT slot||':'||revision||':'||hex(digest)||hex(payload)"
                " FROM games WHERE slot=0");
            list_saves();
            check_order(3);
            check_failed(0, SAVE_REFUSED);
            first = make_game(6);
            assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
            assert(other.damaged() == kept + refused);
            check_load(0, first);
        }
    }
    {
        ngb::Profile profile(path);
        Connection other(path);
        const auto rows = other.games();
        // The game would show no saves after a failed list, so the run stops.
        // No slot is known, and so none can be written.
        other.exec("BEGIN EXCLUSIVE");
        try {
            list_saves();
            assert(false);
        } catch (const std::runtime_error &) {
        }
        for (int slot = 0; slot < SAVE_SLOTS; ++slot) {
            assert(profile.game_revision(slot) == -1);
        }
        other.exec("COMMIT");
        make_game(8);
        assert(save_list_write_over(&save_slots, 0) == SAVE_LIST_EMPTY);
        assert(save_list_write_over(&save_slots, 5) == SAVE_LIST_EMPTY);
        assert(other.games() == rows);
    }
    {
        ngb::Profile profile(path);
        list_saves();
        // Later the game only counts its saves, and plays on without a number.
        Connection other(path);
        other.exec("BEGIN EXCLUSIVE");
        assert(save_game_count() == -1);
        other.exec("COMMIT");
        assert(save_game_count() == 3 && profile.game_revision(0) > 0);
    }
    {
        ngb::Profile profile(path);
        list_saves();
        check_order(3);
        check_saved(0, 6, first);
        check_saved(1, 7, second);
        check_saved(2, 5, third);

        // Another connection replaces a listed save and fills a free slot.
        Connection other(path);
        other.exec("UPDATE games SET revision=revision+1 WHERE slot=0;"
                   "INSERT INTO games SELECT 3,1,payload,digest FROM games"
                   " WHERE slot=2");
        const auto rows = other.games();
        make_game(9);
        assert(save_list_write_over(&save_slots, 0) == SAVE_CHANGED);
        const auto before = game_bytes();
        assert(save_game_read(save_slots.entries[0].directory, &saved_game,
                              sizeof saved_game, nullptr, nullptr,
                              0) == SAVE_IO_FAILED);
        assert(game_bytes() == before);
        check_free(3);
        assert(save_list_write_new(&save_slots) == SAVE_CHANGED);
        assert(save_game_count() == 4);
        assert(save_list_write_new(&save_slots) == SAVE_CHANGED);
        assert(other.games() == rows);
        list_saves();
        check_saved(0, 6, first);
        // The new row has the digest of its bytes and the name of slot 2.
        check_failed(3, SAVE_REFUSED);
    }

    {
        // A damaged page hides one save. The others still load, a new one goes
        // to a free slot, and the damaged slot cannot be replaced.
        const auto copy = mount.path.parent_path() / "damaged-page.sqlite";
        std::filesystem::copy_file(path, copy);
        Connection(copy.c_str()).exec("DELETE FROM games WHERE slot=3");
        damage_page(copy.c_str(), 1);
        ngb::Profile profile(copy.c_str());
        list_saves();
        check_order(3);
        check_saved(0, 6, first);
        check_failed(1, SAVE_IO_FAILED);
        check_saved(2, 5, third);
        const auto fourth = make_game(11);
        assert(save_list_write_over(&save_slots, 1) == SAVE_REFUSED);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        list_saves();
        check_order(4);
        check_failed(1, SAVE_IO_FAILED);
        check_saved(2, 5, third);
        check_saved(3, 11, fourth);
    }

    std::puts("Three saves listed, loaded and replaced over several mounts. "
              "Failed commits, damaged rows, stale directories and unseen "
              "saves kept what was on the disk.");
}

namespace
{
// Let another session play on the same profile. It has a mount of its own, on a
// thread of its own, and all of the game's memory while it runs.
template <class F> void in_another_session(const char *path, F play)
{
    const auto game = std::make_unique<SavedGame>(saved_game);
    const auto settings = std::make_unique<SystemSave>(system_save);
    const auto list = std::make_unique<SaveList>(save_slots);
    std::vector<SaveSummary> summaries(save_summaries,
                                       save_summaries + SAVE_SUMMARIES);
    std::thread([&] {
        ngb::Profile profile(path);
        list_saves();
        play();
    }).join();
    saved_game = *game;
    system_save = *settings;
    save_slots = *list;
    std::copy(summaries.begin(), summaries.end(), save_summaries);
}

// Synthetic version 2 records from the ace8bc38 layout. Keep the offsets
// literal so a field move cannot silently change this input along with the
// reader. A new layout needs a version decision and this old-record check.
void check_version_two()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    Bytes game(95560);
    constexpr char16_t name[] = u"4. Prior";
    std::memcpy(game.data(), name, sizeof name);
    game[91908] = std::byte{5}; // story chapter
    game[92006] = std::byte{17}; // third equipped item
    game[92413] = std::byte{2}; // difficulty
    game[92414] = std::byte{4}; // kept chapter
    game[92416] = std::byte{0xff}; // chapter none
    game[92418] = std::byte{1}; // story mode
    game[92425] = std::byte{0xff}; // no chosen player set
    {
        ngb::Profile profile(path);
        Connection disk(path);
        assert(disk.rows("PRAGMA user_version") == "2\n");
        disk.put(3, game);
        Bytes settings(1288);
        const unsigned char version[] = {0x30, 0x07, 0x03, 0x20};
        std::memcpy(settings.data() + 124, version, sizeof version);
        settings[128] = std::byte{6}; // furthest chapter
        settings[150] = std::byte{1}; // viewer unlocked
        settings[454] = std::byte{1}; // one occupied slot
        settings[455] = settings[485] = std::byte{3}; // first and chosen
        disk.bind("INSERT INTO settings(id,revision,payload) VALUES(1,1,?1)",
                  settings.data(), settings.size());
    }
    for (int vibration = 0; vibration <= 1; ++vibration) {
        ngb::Profile profile(path);
        boot_saves();
        assert(!system_save_unread && system_save.vibration == vibration);
        assert(system_save.story_reached == 6 && system_save.viewer_unlocked);
        assert(system_save.save_chosen == 3 &&
               system_save.save_order.count == 1);
        assert(save_slots.entries[3].result == SAVE_OK);
        assert(save_summaries[3].slot_2_item == 17);
        assert(saved_game_load(system_save.save_chosen));
        assert(saved_game.story_chapter == 5 && saved_game.kept_chapter == 4);
        assert(saved_game.difficulty == 2 &&
               saved_game.player_slot_items[2] == 17);
        assert(!saved_game.slot_blocks[2] && saved_game.save_slot == 3);
        if (!vibration) {
            system_save.vibration = 1;
            assert(write(system_save) == SAVE_OK);
        }
        assert(Connection(path).game(3) == game);
    }
}

// Both menus opened with an empty list. The first confirmation in this
// session must leave the other player's saves intact and keep our run live.
void check_conflict(bool full)
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    const int count = full ? SAVE_SLOTS : 1;
    Bytes first, second;
    {
        ngb::Profile profile(path);
        list_saves();
        check_order(0);
        second = make_game(2);
        SavePrompt prompt{};
        assert(prompt.ask(0) == SAVES_ASK_SAVE_NEW_TEXT_ID);
        in_another_session(path, [&] {
            check_order(0);
            first = make_game(1);
            for (int i = 0; i < count; ++i) {
                assert(save_list_write_new(&save_slots) == SAVE_OK);
            }
        });
        Connection disk(path);
        const auto before = disk.games();
        assert(prompt.confirm(0) == SAVE_CHANGED);
        assert(game_bytes() == second && disk.games() == before);
        check_order(count);
        for (int i = 0; i < count; ++i) {
            assert(save_summaries[i].health == 1);
        }
        WheelCursorKept cursor(0, 0, 0, 20, 15);
        const int last = full ? SAVE_SLOTS - 1 : 1;
        assert(save_wheel_refresh(cursor, count) == last);
        assert(cursor.current() == last && cursor.last() == last);
        if (full) {
            assert(save_list_write_new(&save_slots) == SAVE_LIST_NO_ROOM);
            assert(disk.games() == before);
        } else {
            assert(prompt.ask(1) == SAVES_ASK_SAVE_NEW_TEXT_ID);
            assert(prompt.confirm(1) == SAVE_OK);
            check_order(2);
        }
    }
    ngb::Profile again(path);
    list_saves();
    check_order(full ? SAVE_SLOTS : 2);
    check_saved(0, 1, first);
    if (full) {
        check_saved(SAVE_SLOTS - 1, 1, first);
    } else {
        check_saved(1, 2, second);
    }
}

void check_failed_refresh()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    ngb::Profile profile(path);
    list_saves();
    make_game(1);
    saved_game.story_chapter = 1;
    assert(save_list_write_new(&save_slots) == SAVE_OK);
    list_saves();
    const auto before = save_slots.entries[0];
    const auto summary = save_summaries[0];
    const auto revision = profile.game_revision(0);
    const auto live = make_game(2);
    SavePrompt prompt{};
    assert(prompt.ask(0) == SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID);
    in_another_session(path, [&] {
        make_game(3);
        saved_game.story_chapter = 2;
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
    });

    // Force enumeration to fail after the changed row.
    Connection disk(path);
    disk.exec("PRAGMA ignore_check_constraints=ON;"
              "INSERT INTO games SELECT 30,1,payload,digest FROM games");
    std::vector<XGAME_FIND_DATA> rows(1);
    assert(!ngb::list_games(rows) && rows.size() == 1 &&
           !rows.front().szSaveGameDirectory[0]);
    assert(prompt.confirm(0) == SAVE_IO_FAILED);
    assert(!std::memcmp(&before, &save_slots.entries[0], sizeof before));
    assert(!std::memcmp(&summary, &save_summaries[0], sizeof summary));
    assert(profile.game_revision(0) == revision && game_bytes() == live);

    disk.exec("DELETE FROM games WHERE slot=30");
    const auto newer = disk.games();
    assert(prompt.ask(0) == SAVES_ASK_SAVE_OVER_STORY_CHAPTER_1_TEXT_ID);
    assert(prompt.confirm(0) == SAVE_CHANGED);
    assert(disk.games() == newer && game_bytes() == live);
    check_order(1);
    assert(save_summaries[0].health == 3);
    assert(prompt.ask(0) == SAVES_ASK_SAVE_OVER_TEXT_ID);
    assert(prompt.confirm(0) == SAVE_OK);
    list_saves();
    check_saved(0, 2, live);

    // The listed save is gone. After the conflict its slot takes a new one.
    disk.exec("DELETE FROM games");
    assert(prompt.ask(0) != SAVES_ASK_SAVE_NEW_TEXT_ID);
    assert(prompt.confirm(0) == SAVE_CHANGED);
    assert(prompt.ask(0) == SAVES_ASK_SAVE_NEW_TEXT_ID);
    assert(prompt.confirm(0) == SAVE_OK);
}

// A stale load shows what its slot holds now, and leaves the other rows alone.
void check_stale_load()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    ngb::Profile profile(path);
    list_saves();
    for (int health : {1, 2}) {
        make_game(health);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
    }
    list_saves();
    in_another_session(path, [] {
        make_game(3);
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
    });
    const auto list = std::make_unique<SaveList>(save_slots);
    const std::vector<SaveSummary> summaries(save_summaries,
                                             save_summaries + SAVE_SUMMARIES);
    assert(save_game_read(save_slots.entries[0].directory, &saved_game,
                          sizeof saved_game, nullptr, nullptr,
                          0) == SAVE_IO_FAILED);
    assert(std::strcmp(list->entries[0].directory,
                       save_slots.entries[0].directory));
    assert(!std::memcmp(list->entries + 1, save_slots.entries + 1,
                        sizeof list->entries - sizeof *list->entries));
    assert(!std::memcmp(summaries.data() + 1, save_summaries + 1,
                        sizeof save_summaries - sizeof *save_summaries));
}

// Another session replaces two saves, and a page of the second is damaged.
// The first can still be read, but neither refresh may show it alone.
void check_partial_refresh()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    ngb::Profile profile(path);
    list_saves();
    for (int health : {1, 2}) {
        make_game(health);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
    }
    list_saves();
    in_another_session(path, [] {
        for (int slot : {0, 1}) {
            make_game(3 + slot);
            assert(save_list_write_over(&save_slots, slot) == SAVE_OK);
        }
    });
    damage_page(path, 1);
    const auto live = make_game(5);
    const auto list = std::make_unique<SaveList>(save_slots);
    const std::vector<SaveSummary> summaries(save_summaries,
                                             save_summaries + SAVE_SUMMARIES);
    auto unchanged = [&] {
        check_order(2);
        return !std::memcmp(list->entries, save_slots.entries,
                            sizeof list->entries) &&
               !std::memcmp(summaries.data(), save_summaries,
                            sizeof save_summaries) &&
               profile.game_revision(0) == 1 && profile.game_revision(1) == 1 &&
               game_bytes() == live;
    };
    assert(save_game_read(save_slots.entries[0].directory, &saved_game,
                          sizeof saved_game, nullptr, nullptr,
                          0) == SAVE_IO_FAILED);
    assert(unchanged());
    SavePrompt prompt{};
    assert(prompt.ask(0) != SAVES_ASK_SAVE_NEW_TEXT_ID);
    assert(prompt.confirm(0) == SAVE_IO_FAILED);
    assert(unchanged());
}

void check_space_at_confirmation()
{
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    static uint64_t available;
    static int calls;
    static bool ok;
    constexpr uint64_t enough = 1U << 24;
    auto probe = [](const char *, ngb::Profile::Volume &info) {
        ++calls;
        info = {available, available, available, 4096};
        return ok;
    };
    Bytes first, second;
    {
        available = enough;
        ok = true;
        ngb::Profile profile(path, probe);
        list_saves();
        make_game(1);
        assert(save_list_write_new(&save_slots) == SAVE_OK);
        list_saves();
        Connection disk(path);
        const auto before = disk.games();
        first = make_game(2);
        SavePrompt prompt{};
        WheelCursorKept cursor(0, 0, 0, 20, 15);
        calls = 0;
        assert(save_wheel_refresh(cursor, 1) == 1 && cursor.last() == 1);
        assert(prompt.ask(1) == SAVES_ASK_SAVE_NEW_TEXT_ID && calls == 1);
        available = 0;
        assert(prompt.confirm(1) == SAVE_LIST_NO_ROOM && calls == 2);
        assert(disk.games() == before);
        check_order(1);
        assert(save_wheel_refresh(cursor, 1) == 0 && cursor.last() == 0);
        assert(prompt.ask(0) != SAVES_ASK_SAVE_NEW_TEXT_ID);
        available = enough;
        assert(prompt.confirm(0) == SAVE_OK);
        check_order(1);
        assert(save_wheel_refresh(cursor, 0) == 0 && cursor.last() == 1);

        second = make_game(3);
        assert(prompt.ask(1) == SAVES_ASK_SAVE_NEW_TEXT_ID);
        ok = false;
        assert(prompt.confirm(1) == SAVE_IO_FAILED);
        check_order(1);
        ok = true;
        disk.refusing("INSERT ON games", [&] {
            assert(prompt.ask(1) == SAVES_ASK_SAVE_NEW_TEXT_ID);
            assert(prompt.confirm(1) == SAVE_LIST_EMPTY);
        });
        check_order(1);
        assert(save_wheel_refresh(cursor, 1) == 1 && cursor.current() == 1);
        assert(prompt.ask(1) == SAVES_ASK_SAVE_NEW_TEXT_ID);
        assert(prompt.confirm(1) == SAVE_OK);
        check_order(2);
    }
    ngb::Profile again(path);
    list_saves();
    check_order(2);
    check_saved(0, 2, first);
    check_saved(1, 3, second);
}

// Take Continue after a defeat. Return whether the game loaded its save. If
// not, it must hold its own failure screen until A.
bool continue_game(unsigned char slot)
{
    static int loaded;
    static unsigned char chosen;
    loaded = -1;
    chosen = slot;
    auto &pressed = pads[player_pads[0]].pressed;
    pressed = 0;
    task_start(TASK_MENUS, [] {
        loaded = saved_game_load(chosen);
        task_end_current_inline();
    });
    for (int turn = 0; turn < 10; ++turn) {
        tasks_run();
    }
    if (loaded < 0) {
        pressed = PAD_A;
        tasks_run();
        pressed = 0;
        assert(!loaded);
    }
    assert(!task_state(TASK_MENUS));
    return loaded;
}

// Session A lists and loads a game. Session B stores a newer one in the slot.
// A never saw that game, so its Continue must fail, and the list must offer the
// newer game after that.
void check_two_sessions()
{
    namespace fs = std::filesystem;
    TemporaryProfile mount;
    const char *path = mount.path.c_str();
    const auto copy = mount.path.parent_path() / "copy.sqlite";
    ngb::Profile profile(path);
    tasks_init();
    list_saves();
    make_game(1);
    assert(save_list_write_new(&save_slots) == SAVE_OK);
    list_saves();
    auto &entry = save_slots.entries[0];
    auto load = [&] {
        return save_game_read(entry.directory, &saved_game, sizeof saved_game,
                              nullptr, nullptr, 0);
    };
    assert(load() == SAVE_OK);
    auto commits = [](const fs::path &file) {
        std::string count(4, '\0');
        std::ifstream header(file, std::ios::binary);
        assert(header.seekg(24).read(count.data(), count.size()));
        return count;
    };

    // The control. Nothing has changed, or this session changed it.
    saved_game.player_health_total = 50;
    assert(continue_game(0) && saved_game.player_health_total == 1);
    saved_game.player_health_total = 2;
    assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
    saved_game.player_health_total = 50;
    assert(continue_game(0) && saved_game.player_health_total == 2);

    int health = 2;
    for (int variant = 0; variant < 16; ++variant) {
        const bool continues = variant & 1, renamed = variant & 2;
        const bool copied = variant & 4, saves = variant & 8;
        // B can also play on a copy of the profile while A saves again. The
        // two games then have the same revision.
        if (copied) {
            fs::copy_file(path, copy, fs::copy_options::overwrite_existing);
            saved_game.player_health_total = 40;
            assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
        }
        const auto before = entry;
        // B plays on. The name gives the minute, so it can stay the same.
        const int newer = ++health;
        in_another_session(copied ? copy.c_str() : path, [&] {
            assert(saved_game_load(0));
            saved_game.player_health_total = newer;
            saved_game.play_time += renamed ? 60 * 60 * 60 : 1;
            assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
            assert(save_name_equal(before.name, save_slots.entries[0].name,
                                   MAX_GAMENAME) == !renamed);
        });
        // The copy then goes over the file that A has open. SQLite tells by the
        // count of commits, at byte 24, whether the file has changed.
        if (copied) {
            assert(commits(path) == commits(copy));
            fs::copy_file(copy, path, fs::copy_options::overwrite_existing);
        }
        Connection disk(path);
        const auto rows = disk.games();
        const auto revision =
            std::stoll(disk.rows("SELECT revision FROM games"));
        assert((profile.game_revision(0) == revision) == copied);
        assert(!std::memcmp(&before, &entry, sizeof entry));

        // A can neither save over that game nor load it unseen.
        saved_game.player_health_total = 50;
        if (saves) {
            assert(save_list_write_over(&save_slots, 0) == SAVE_CHANGED);
        }
        const auto live = game_bytes();
        if (continues) {
            assert(!continue_game(0));
        } else {
            assert(load() == SAVE_IO_FAILED);
        }
        assert(game_bytes() == live && disk.games() == rows);
        assert(disk.damaged().empty());

        // The list now shows the newer game, and the player can load it, go on
        // from it and save over it.
        assert(save_summaries[0].state == SAVE_SUMMARY_USED &&
               save_summaries[0].health == newer);
        assert(entry.result == SAVE_OK &&
               save_name_equal(before.name, entry.name, MAX_GAMENAME) ==
                   !renamed);
        check_order(1);
        assert(load() == SAVE_OK);
        assert(saved_game.player_health_total == newer);
        assert(continue_game(0));
        assert(saved_game.player_health_total == newer);
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
        assert(profile.game_revision(0) == revision + 1);
    }
    std::puts("A session refused to continue from a save that another session "
              "had replaced, listed the newer one and loaded it.");
}
} // namespace

void save_in_another_session(int money)
{
    in_another_session(ngb::Profile::filename(), [=] {
        const auto before = save_slots.entries[0];
        assert(saved_game_load(0));
        saved_game.money = money;
        ++saved_game.play_time;
        assert(save_list_write_over(&save_slots, 0) == SAVE_OK);
        assert(save_name_equal(before.name, save_slots.entries[0].name,
                               MAX_GAMENAME));
    });
}

void check_profile_storage()
{
    LockWaits waits;
    system_state.language = XC_LANGUAGE_ENGLISH;
    check_settings_storage();
    check_settings_recovery();
    check_locks();
    check_game_storage();
    check_version_two();
    check_conflict(false);
    check_conflict(true);
    check_failed_refresh();
    check_stale_load();
    check_partial_refresh();
    check_space_at_confirmation();
    check_two_sessions();
}
