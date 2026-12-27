#include "profile.h"
#include "arm_save_text.h"
#include "stop.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "map/link.h"
#include "menu/options.h"
#include "save/saved_game.h"
#include "screen/shade.h"
#include <CommonCrypto/CommonDigest.h>
#include <xbox.h>
#include "save/save_file.h"
#include "save/system_save.h"
#include <sqlite3.h>
#include <sys/statvfs.h>

#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace ngb
{
namespace
{
// The title record contains fixed width values and arrays only. Version one
// pins this layout, including the source's completion bytes and slot order.
static_assert(std::is_trivially_copyable_v<SystemSave> &&
              sizeof(SystemSave) == 1288 &&
              offsetof(SystemSave, scenes_seen) == 247 &&
              offsetof(SystemSave, unk_1f8) == 504);

// Each thread has its own mount, and the connection has no lock. The game's
// save list worker must therefore run on the simulation thread. On a thread
// of its own it would find no profile and throw at its first search.
thread_local Profile *active;

// The Mac record is versioned separately from Xbox files. All members of
// these two spans are values or indices. player_start_place reconstructs
// the eight motion tables from the equipped item IDs after files load.
constexpr size_t prefix = offsetof(SavedGame, slot_blocks);
constexpr size_t suffix = prefix + sizeof(SavedGame::slot_blocks);
static_assert(std::is_trivially_copyable_v<SavedGame> &&
              std::is_standard_layout_v<SavedGame> &&
              sizeof(SavedGame) == 95368 && prefix == 91616 &&
              suffix == 91680 && offsetof(SavedGame, kept_map) == 92230 &&
              offsetof(SavedGame, event_flags) == 92301 && SAVE_SLOTS == 30);

struct SlotRecord {
    char16_t name[MAX_GAMENAME];
    std::byte before[prefix];
    std::byte after[sizeof(SavedGame) - suffix];
};
static_assert(sizeof(SlotRecord) == 95560);

using Digest = std::array<unsigned char, CC_SHA256_DIGEST_LENGTH>;
Digest checksum(const void *record, size_t size)
{
    Digest digest{};
    CC_SHA256(record, CC_LONG(size), digest.data());
    return digest;
}

// save_game_name always writes the one-based slot number followed by a
// period. Validate it before save_list_entry_read uses it as an index.
int slot_number(const char16_t *name)
{
    if (!name) {
        return -1;
    }
    int slot = 0;
    size_t i = 0;
    while (i < 2 && name[i] >= u'0' && name[i] <= u'9') {
        slot = slot * 10 + name[i++] - u'0';
    }
    if (!slot || slot > SAVE_SLOTS || name[i] != u'.') {
        return -1;
    }
    for (; i < MAX_GAMENAME; ++i) {
        if (!name[i]) {
            return slot - 1;
        }
    }
    return -1;
}

// Directory identifiers are private to the device. A later save in the
// same slot must not silently replace the selection of an open menu. A copy of
// the profile counts its own revisions, so the number alone does not name one.
void directory_id(char *path, int slot, int64_t revision,
                  std::string_view digest)
{
    int end = std::snprintf(path, MAX_PATH, "U:\\%02d-%lld-", slot,
                            (long long)revision);
    // A damaged row can have a digest of any length.
    for (unsigned char byte : digest.substr(0, sizeof(Digest))) {
        end += std::snprintf(path + end, MAX_PATH - end, "%02x", byte);
    }
    std::snprintf(path + end, MAX_PATH - end, "\\");
}

struct Statement {
    sqlite3_stmt *value = nullptr;
    Statement(sqlite3 *db, const char *sql)
    {
        if (sqlite3_prepare_v2(db, sql, -1, &value, nullptr) != SQLITE_OK) {
            throw std::runtime_error(sqlite3_errmsg(db));
        }
    }
    ~Statement()
    {
        sqlite3_finalize(value);
    }
    Statement(const Statement &) = delete;
    Statement &operator=(const Statement &) = delete;
};

std::string blob(sqlite3_stmt *s, int column)
{
    auto *bytes = static_cast<const char *>(sqlite3_column_blob(s, column));
    return bytes ? std::string(bytes, sqlite3_column_bytes(s, column)) : "";
}

void exec(sqlite3 *db, const char *sql)
{
    if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
}

// SQLite reads a page again only after the file's count of commits changes.
// Another copy of the profile, written over the open file, can have the same
// count. Forget the pages, or the rows seen would be those of the old file.
void forget_pages(sqlite3 *db)
{
    sqlite3_file_control(db, "main", SQLITE_FCNTL_RESET_CACHE, nullptr);
}

int64_t integer(sqlite3 *db, const char *sql)
{
    Statement s(db, sql);
    if (sqlite3_step(s.value) != SQLITE_ROW) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
    return sqlite3_column_int64(s.value, 0);
}

// The game shows a notice before it rewrites damaged settings, and asks before
// it saves over a slot. The answer cannot bring the old bytes back, so keep
// them in the transaction that replaces them. Settings have no slot or digest.
bool keep_damaged(sqlite3 *db, int64_t revision, int slot = -1)
{
    exec(db, "CREATE TABLE IF NOT EXISTS damaged(id INTEGER PRIMARY KEY,"
             " slot INTEGER, revision INTEGER NOT NULL,"
             " payload BLOB NOT NULL, digest BLOB) STRICT");
    const bool game = slot >= 0;
    Statement copy(
        db, game ? "INSERT INTO damaged(slot,revision,payload,digest)"
                   " SELECT slot,revision,payload,digest FROM games"
                   " WHERE revision=?1 AND slot=?2"
                 : "INSERT INTO damaged(revision,payload)"
                   " SELECT revision,payload FROM settings WHERE revision=?1");
    auto s = copy.value;
    if (sqlite3_bind_int64(s, 1, revision) != SQLITE_OK ||
        (game && sqlite3_bind_int(s, 2, slot) != SQLITE_OK) ||
        sqlite3_step(s) != SQLITE_DONE) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
    return sqlite3_changes(db) == 1;
}

// A save's name is the start of its contents. SQLite reads all the contents to
// return the start or the digest behind them, so one damaged page is enough to
// lose both. Leave them empty then, and the other saves can still be listed.
void stored_name(sqlite3 *db, int slot, int64_t revision, XGAME_FIND_DATA &game)
{
    directory_id(game.szSaveGameDirectory, slot, revision, "");
    Statement query(
        db, "SELECT substr(payload,1,?1),digest FROM games WHERE slot=?2");
    auto s = query.value;
    constexpr int size = sizeof game.szSaveGameName;
    if (sqlite3_bind_int(s, 1, size) != SQLITE_OK ||
        sqlite3_bind_int(s, 2, slot) != SQLITE_OK) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
    const int status = sqlite3_step(s);
    if (status == SQLITE_CORRUPT) {
        return;
    }
    if (status != SQLITE_ROW) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
    directory_id(game.szSaveGameDirectory, slot, revision, blob(s, 1));
    auto *name = sqlite3_column_blob(s, 0);
    if (name && sqlite3_column_bytes(s, 0) == size) {
        std::memcpy(game.szSaveGameName, name, size);
    }
}

// The Xbox signed its saves, so the game trusts the numbers in one and uses
// them as indices, often with no check of its own. The two functions below
// check the fields that they name and no others. They accept every value that
// the game's own writers can store, so do not tighten them to what a menu
// offers.

// The save list writes to arrays on its stack through save_order, at every
// launch. Leaving the controller page does the same with button_actions. The
// options pages look the other settings up in tables of names.
bool settings_fit(const SystemSave &save)
{
    const auto &order = save.save_order;
    std::array<bool, SAVE_SLOTS> listed{};
    for (int i = 0; i < SAVE_SLOTS; ++i) {
        const auto slot = order.slots[i];
        if (slot >= SAVE_SLOTS || (i < order.count && listed[slot])) {
            return false;
        }
        listed[slot] = true;
    }
    for (int action : save.button_actions) {
        if (action < 0 || action >= BUTTON_ACTIONS) {
            return false;
        }
    }
    return order.count <= SAVE_SLOTS && save.save_chosen < SAVE_SLOTS &&
           save.voice_language < LANGUAGES && save.subtitles < 3 &&
           save.vibration < 2 && save.first_person_tilt_inverted < 2 &&
           save.underwater_stick_inverted < 2 && save.full_width < 2;
}

// Clearing a chapter or a mission writes to system_save through difficulty and
// chapter. The other fields are read through as soon as play resumes.
//
// A game that passes can still have a card_title of 64 or more. It is one byte,
// and reads a flag of an event instead, as on the Xbox. The game has room for
// all owners in kept_blocks and for a full inventory. Indices into files, such
// as the lighting and the placements' commands, need the file and are not
// checked here.
bool game_fits(const SavedGame &game)
{
    // install_player_set_archives has an archive for each player set.
    constexpr int player_sets = 8;
    // The play mode says what the chapter indexes. Only a mission has a place
    // in the lists of missions, and nothing sets the mode for a chapter row.
    const bool chapter =
        game.play_mode == PLAY_MODE_CHAPTER_ROW
            ? game.chapter < CHAPTER_ROWS
            : game.chapter < MISSIONS || (game.chapter == CHAPTER_NONE &&
                                          game.play_mode != PLAY_MODE_MISSION);
    return chapter && game.difficulty < DIFFICULTIES &&
           game.kept_chapter < CHAPTERS && game.player_set < player_sets &&
           (game.player_set_chosen < player_sets ||
            game.player_set_chosen == PLAYER_SET_NONE) &&
           game.shade_preset >= 0 && game.shade_preset < SHADE_COLOR_PRESETS;
}

bool accepts(SaveCheck check, SystemSave &record)
{
    if (!check) {
        return true;
    }
    // The recovered callers cast this function to the generic Xbox ABI.
    // Invoke the actual prototype on arm64.
    if (check != reinterpret_cast<SaveCheck>(system_save_is_valid)) {
        throw std::logic_error("unrecognized title validator");
    }
    return system_save_is_valid(&record);
}
} // namespace

bool Profile::volume(Volume &info)
{
    const char *path = filename();
    if (active->probe_) {
        return active->probe_(path, info) && info.cluster;
    }
    struct statvfs disk{};
    if (statvfs(path, &disk) || !disk.f_frsize || disk.f_frsize > UINT32_MAX) {
        return false;
    }
    info = {disk.f_bavail * disk.f_frsize, disk.f_blocks * disk.f_frsize,
            disk.f_bfree * disk.f_frsize, unsigned(disk.f_frsize)};
    return true;
}

Profile::Profile(const char *path, VolumeProbe probe) : probe_(probe)
{
    if (active || !path || !*path) {
        throw std::logic_error("invalid profile mount");
    }
    // The flag against links refuses one anywhere on the way. A home folder can
    // lie behind a link, and the Mac's temporary folder always does. Follow
    // those, and refuse a link only in place of the file itself.
    namespace fs = std::filesystem;
    const auto place = fs::absolute(path);
    const auto file = fs::canonical(place.parent_path()) / place.filename();
    sqlite3 *raw = nullptr;
    int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE |
                SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_NOFOLLOW;
    auto status = sqlite3_open_v2(file.c_str(), &raw, flags, nullptr);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> db(raw, sqlite3_close);
    if (status != SQLITE_OK) {
        throw std::runtime_error(raw ? sqlite3_errmsg(raw)
                                     : "profile open failed");
    }
    // Another program can lock the file for a moment. That must not stop the
    // game or cost its settings, so wait for the lock. The simulation stands
    // still meanwhile, so do not wait long.
    sqlite3_busy_timeout(raw, 500);
    exec(raw, "PRAGMA trusted_schema=OFF; PRAGMA synchronous=FULL;"
              "BEGIN IMMEDIATE");
    auto id = integer(raw, "PRAGMA application_id");
    auto version = integer(raw, "PRAGMA user_version");
    if (!id && !version &&
        !integer(raw, "SELECT count(*) FROM sqlite_schema")) {
        exec(raw, "CREATE TABLE settings(id INTEGER PRIMARY KEY CHECK(id=1),"
                  " revision INTEGER NOT NULL CHECK(revision>0),"
                  " payload BLOB NOT NULL) STRICT;"
                  "PRAGMA application_id=0x4e474253; PRAGMA user_version=1");
        version = 1;
    } else if (id != 0x4e474253 || (version != 1 && version != 2)) {
        throw std::runtime_error("unrecognized Mac profile or version");
    }
    if (version == 1) {
        exec(raw, "CREATE TABLE games(slot INTEGER PRIMARY KEY CHECK(slot "
                  "BETWEEN 0 AND 29),"
                  " revision INTEGER NOT NULL CHECK(revision>0),"
                  " payload BLOB NOT NULL, digest BLOB NOT NULL) STRICT;"
                  "PRAGMA user_version=2");
    }
    // Settings have no digest to tell damage from another build's layout, so
    // take another length for a layout and leave the row alone. The game drops
    // the result of a settings write. If it ran over a row it can neither read
    // nor replace, the player would lose every unlock without a word.
    if (integer(raw, "SELECT count(*) FROM settings"
                     " WHERE length(payload)<>1288")) {
        throw std::runtime_error("Mac profile has settings of another layout");
    }
    exec(raw, "CREATE TABLE IF NOT EXISTS mac_options("
              "id INTEGER PRIMARY KEY CHECK(id=1),"
              "flash_step INTEGER NOT NULL CHECK(flash_step IN (0,1))) STRICT");
    exec(raw, "COMMIT");
    db_ = db.release();
    active = this;
}

const char *Profile::filename()
{
    const char *path =
        active ? sqlite3_db_filename(active->db_, "main") : nullptr;
    if (!path || !*path) {
        throw std::logic_error("profile volume not mounted");
    }
    return path;
}

const char *Profile::unsaved_settings()
{
    if (active && !active->unsaved_flash_step_.empty()) {
        return active->unsaved_flash_step_.c_str();
    }
    return active && !active->unsaved_.empty() ? active->unsaved_.c_str()
                                               : nullptr;
}

bool Profile::flash_step_enabled() const
{
    return integer(db_, "SELECT EXISTS(SELECT 1 FROM mac_options "
                        "WHERE id=1 AND flash_step=1)");
}

void Profile::save_flash_step(bool enabled)
{
    if (!active) {
        throw std::logic_error("Flash Step choice without a mounted profile");
    }
    try {
        Statement s(
            active->db_,
            "INSERT INTO mac_options(id,flash_step) VALUES(1,?1) "
            "ON CONFLICT(id) DO UPDATE SET flash_step=excluded.flash_step");
        if (sqlite3_bind_int(s.value, 1, enabled) != SQLITE_OK ||
            sqlite3_step(s.value) != SQLITE_DONE) {
            throw std::runtime_error(sqlite3_errmsg(active->db_));
        }
        active->unsaved_flash_step_.clear();
    } catch (const std::runtime_error &e) {
        active->unsaved_flash_step_ =
            std::string("Could not save the Flash Step setting. ") + e.what();
    }
}

Profile::~Profile()
{
    active = nullptr;
    sqlite3_close(db_);
}

int read_settings(void *data, unsigned size, SaveCheck check)
{
    if (!active) {
        throw std::logic_error("title read without a mounted profile");
    }
    note_operation("read of the settings");
    if (size != sizeof(SystemSave) || !data) {
        return SAVE_WRONG_SIZE;
    }
    // The game replaces what it has in memory, stored or not.
    active->lost_ = !active->unsaved_.empty();
    auto &row = active->settings_;
    row = {};
    try {
        Statement query(active->db_,
                        "SELECT revision,payload FROM settings WHERE id=1");
        auto s = query.value;
        int status = sqlite3_step(s);
        if (status == SQLITE_DONE) {
            row.revision = 0;
            return SAVE_NOT_FOUND;
        }
        if (status != SQLITE_ROW) {
            throw std::runtime_error(sqlite3_errmsg(active->db_));
        }
        auto revision = sqlite3_column_int64(s, 0);
        if (revision < 1 || sqlite3_column_type(s, 1) != SQLITE_BLOB ||
            sqlite3_column_bytes(s, 1) != int(size)) {
            return SAVE_WRONG_SIZE;
        }
        auto *bytes = sqlite3_column_blob(s, 1);
        if (!bytes) {
            return SAVE_IO_FAILED;
        }
        SystemSave candidate;
        std::memcpy(&candidate, bytes, size);
        row = {revision,
               !accepts(check, candidate) || !settings_fit(candidate)};
        if (row.damaged) {
            return SAVE_REFUSED;
        }
        std::memcpy(data, &candidate, size);
        if (system_save_unread) {
            // The game refused its settings at the start, and another session
            // has repaired them since. The game shows no notice then, but it
            // stores nothing until the next launch.
            active->unsaved_ = "They were damaged when this session started.";
        }
        return SAVE_OK;
    } catch (const std::runtime_error &e) {
        std::fprintf(stderr, "Profile read failed. %s\n", e.what());
        // The game's first read comes before its list of saves. If it fails,
        // the game stores no settings until the next launch, even after a
        // later read is good. Nothing is lost yet, so stop.
        if (!active->listed_) {
            throw;
        }
        return SAVE_IO_FAILED;
    }
}

int write_settings(void *data, unsigned size, SaveCheck check)
{
    if (!active) {
        throw std::logic_error("title write without a mounted profile");
    }
    note_operation("write of the settings");
    if (size != sizeof(SystemSave) || !data) {
        return SAVE_WRONG_SIZE;
    }
    if (!accepts(check, *static_cast<SystemSave *>(data))) {
        return SAVE_REFUSED;
    }
    // The game's writers cannot make such settings, so something has written
    // over them. The game would not notice a refusal, and the next launch would
    // not take the record. Stop while the last good settings are on the disk.
    if (!settings_fit(*static_cast<SystemSave *>(data))) {
        throw std::logic_error("settings in memory index out of bounds");
    }
    auto &row = active->settings_;
    const auto expected = row.revision;
    if (expected < 0 || expected == INT64_MAX) {
        active->unsaved_ = "The last read of them failed.";
        std::fprintf(stderr, "Settings write refused. %s\n",
                     active->unsaved_.c_str());
        return SAVE_REFUSED;
    }
    auto *db = active->db_;
    try {
        exec(db, "BEGIN IMMEDIATE");
        if (row.damaged && !keep_damaged(db, expected)) {
            throw std::runtime_error("damaged row changed since load");
        }
        Statement update(
            db,
            expected
                ? "UPDATE settings SET payload=?1, revision=revision+1 "
                  "WHERE id=1 AND revision=?2"
                : "INSERT INTO settings(id,revision,payload) VALUES(1,1,?1) "
                  "ON CONFLICT DO NOTHING");
        auto s = update.value;
        if (sqlite3_bind_blob(s, 1, data, int(size), SQLITE_TRANSIENT) !=
                SQLITE_OK ||
            (expected && sqlite3_bind_int64(s, 2, expected) != SQLITE_OK) ||
            sqlite3_step(s) != SQLITE_DONE) {
            throw std::runtime_error(sqlite3_errmsg(db));
        }
        if (sqlite3_changes(db) != 1) {
            throw std::runtime_error(
                "Another session has stored newer settings.");
        }
        exec(db, "COMMIT");
        row = {expected + 1};
        if (!active->lost_) {
            active->unsaved_.clear();
        }
        return SAVE_OK;
    } catch (const std::runtime_error &e) {
        active->unsaved_ = e.what();
        std::fprintf(stderr, "Profile write failed. %s\n", e.what());
        if (!sqlite3_get_autocommit(db)) {
            exec(db, "ROLLBACK");
        }
        return SAVE_IO_FAILED;
    }
}

int write_game(char *directory, const char16_t *name, void *data, unsigned size,
               SaveCheck check)
{
    if (!active) {
        throw std::logic_error("game write without a mounted profile");
    }
    if (!data || size != sizeof(SavedGame)) {
        return SAVE_WRONG_SIZE;
    }
    int slot = slot_number(name);
    note_operation("write of saved game " + std::to_string(slot));
    if (!directory || slot < 0 || (check && !check(data))) {
        return SAVE_REFUSED;
    }
    // The next launch would not take this record. The save screen reports a
    // refusal, and the slot keeps the game it has.
    if (!game_fits(*static_cast<SavedGame *>(data))) {
        std::fputs("Game write refused. It would index out of bounds.\n",
                   stderr);
        return SAVE_REFUSED;
    }
    auto &row = active->games_[slot];
    const auto expected = row.revision;
    if (expected < 0 || expected == INT64_MAX) {
        return SAVE_REFUSED;
    }
    // An enumeration alone cannot promote a new save to a replacement or
    // turn a missing replacement into an insert.
    char target[MAX_PATH]{};
    if (expected) {
        directory_id(target, slot, expected, row.digest);
    }
    if (std::strcmp(directory, target)) {
        return SAVE_CHANGED;
    }
    auto record = std::make_unique<SlotRecord>();
    save_name_copy(record->name, name, MAX_GAMENAME);
    auto *bytes = static_cast<const std::byte *>(data);
    std::memcpy(record->before, bytes, prefix);
    std::memcpy(record->after, bytes + suffix, sizeof(record->after));
    auto digest = checksum(record.get(), sizeof(*record));
    auto *db = active->db_;
    try {
        forget_pages(db);
        exec(db, "BEGIN IMMEDIATE");
        // A changed digest at the same revision also rolls back this copy
        // when the guarded update below finds no matching row.
        if (row.damaged && !keep_damaged(db, expected, slot)) {
            exec(db, "ROLLBACK");
            return SAVE_CHANGED;
        }
        Statement write(
            db,
            expected
                ? "UPDATE games SET payload=?2, digest=?3, revision=revision+1 "
                  "WHERE slot=?1 AND revision=?4 AND digest=?5"
                : "INSERT INTO games(slot,revision,payload,digest) "
                  "VALUES(?1,1,?2,?3) ON CONFLICT(slot) DO NOTHING");
        auto s = write.value;
        if (sqlite3_bind_int(s, 1, slot) != SQLITE_OK ||
            sqlite3_bind_blob(s, 2, record.get(), sizeof(*record),
                              SQLITE_STATIC) != SQLITE_OK ||
            sqlite3_bind_blob(s, 3, digest.data(), digest.size(),
                              SQLITE_STATIC) != SQLITE_OK ||
            (expected &&
             (sqlite3_bind_int64(s, 4, expected) != SQLITE_OK ||
              sqlite3_bind_blob(s, 5, row.digest.data(), int(row.digest.size()),
                                SQLITE_TRANSIENT) != SQLITE_OK)) ||
            sqlite3_step(s) != SQLITE_DONE) {
            throw std::runtime_error(sqlite3_errmsg(db));
        }
        if (sqlite3_changes(db) != 1) {
            exec(db, "ROLLBACK");
            return SAVE_CHANGED;
        }
        exec(db, "COMMIT");
        row = {expected + 1, false, {digest.begin(), digest.end()}};
        directory_id(directory, slot, row.revision, row.digest);
        return SAVE_OK;
    } catch (const std::runtime_error &e) {
        std::fprintf(stderr, "Game write failed. %s\n", e.what());
        if (!sqlite3_get_autocommit(db)) {
            exec(db, "ROLLBACK");
        }
        return SAVE_IO_FAILED;
    }
}

// Keep the result private through the last row. A malformed later slot
// must not publish a prefix or change any write permissions.
static std::vector<XGAME_FIND_DATA> game_list(sqlite3 *db)
{
    std::vector<XGAME_FIND_DATA> games;
    Statement query(db, "SELECT slot,revision FROM games ORDER BY slot");
    auto s = query.value;
    int status;
    while ((status = sqlite3_step(s)) == SQLITE_ROW) {
        auto slot = sqlite3_column_int64(s, 0);
        if (slot < 0 || slot >= SAVE_SLOTS) {
            throw std::runtime_error("game slot out of range");
        }
        XGAME_FIND_DATA game{};
        stored_name(db, int(slot), sqlite3_column_int64(s, 1), game);
        // A damaged name cannot index the source arrays. Use its slot and
        // leave read_slot to refuse it.
        if (slot_number(game.szSaveGameName) != slot) {
            save_name_format(game.szSaveGameName, MAX_GAMENAME, u"%d.",
                             int(slot) + 1);
        }
        games.push_back(game);
    }
    if (status != SQLITE_DONE) {
        throw std::runtime_error(sqlite3_errmsg(db));
    }
    return games;
}

// Only an actual read may adopt the identity of an occupied slot.
void Profile::learn_free_slots(const std::vector<XGAME_FIND_DATA> &games)
{
    std::array<bool, SAVE_SLOTS> used{};
    for (const auto &game : games) {
        used[slot_number(game.szSaveGameName)] = true;
    }
    for (int slot = 0; slot < SAVE_SLOTS; ++slot) {
        if (!used[slot]) {
            games_[slot] = {0};
        }
    }
}

bool list_games(std::vector<XGAME_FIND_DATA> &games)
{
    if (!active) {
        throw std::logic_error("game list without a mounted profile");
    }
    try {
        games = game_list(active->db_);
    } catch (const std::runtime_error &e) {
        std::fprintf(stderr, "Game list failed. %s\n", e.what());
        // A failure at startup would look like an empty profile.
        if (!active->listed_) {
            throw;
        }
        return false;
    }
    active->learn_free_slots(games);
    active->listed_ = true;
    return true;
}

bool read_games(
    const std::function<bool(const XGAME_FIND_DATA &)> &wanted,
    const std::function<void(XGAME_FIND_DATA &, SavedGame &, int)> &take)
{
    if (!active) {
        throw std::logic_error("game list without a mounted profile");
    }
    auto *db = active->db_;
    auto rows = active->games_;
    auto data = std::make_unique<SavedGame>();
    std::vector<XGAME_FIND_DATA> games;
    try {
        forget_pages(db);
        exec(db, "BEGIN");
        games = game_list(db);
        for (auto &game : games) {
            if (!wanted(game)) {
                continue;
            }
            const int slot = slot_number(game.szSaveGameName);
            const int result =
                active->read_slot(slot, game.szSaveGameDirectory, data.get(),
                                  sizeof *data, nullptr, rows[slot]);
            if (result == SAVE_IO_FAILED || result == SAVE_CHANGED ||
                result == SAVE_NOT_FOUND) {
                throw std::runtime_error("cannot read a listed game");
            }
            take(game, *data, result);
        }
        exec(db, "COMMIT");
    } catch (const std::runtime_error &e) {
        std::fprintf(stderr, "Game list refresh failed. %s\n", e.what());
        if (!sqlite3_get_autocommit(db)) {
            exec(db, "ROLLBACK");
        }
        return false;
    }
    active->games_ = std::move(rows);
    active->learn_free_slots(games);
    return true;
}

int read_game(const char *directory, void *data, unsigned size, SaveCheck check)
{
    if (!active) {
        throw std::logic_error("game read without a mounted profile");
    }
    if (!data || size != sizeof(SavedGame)) {
        return SAVE_WRONG_SIZE;
    }
    forget_pages(active->db_);
    if (!directory || std::strncmp(directory, "U:\\", 3) ||
        directory[3] < '0' || directory[3] > '9' || directory[4] < '0' ||
        directory[4] > '9') {
        return SAVE_NOT_FOUND;
    }
    int slot = 10 * (directory[3] - '0') + directory[4] - '0';
    if (slot >= SAVE_SLOTS) {
        return SAVE_NOT_FOUND;
    }
    note_operation("read of saved game " + std::to_string(slot));
    return active->read_slot(slot, directory, data, size, check,
                             active->games_[slot]);
}

int Profile::read_slot(int slot, const char *directory, void *data,
                       unsigned size, SaveCheck check, Row &row)
{
    try {
        Statement read(
            db_, "SELECT revision,payload,digest FROM games WHERE slot=?1");
        auto s = read.value;
        if (sqlite3_bind_int(s, 1, slot) != SQLITE_OK) {
            return SAVE_IO_FAILED;
        }
        int status = sqlite3_step(s);
        if (status != SQLITE_ROW) {
            return status == SQLITE_DONE ? SAVE_NOT_FOUND : SAVE_IO_FAILED;
        }
        auto revision = sqlite3_column_int64(s, 0);
        char current[MAX_PATH];
        const auto digest = blob(s, 2);
        directory_id(current, slot, revision, digest);
        if (std::strcmp(current, directory)) {
            return SAVE_CHANGED;
        }
        if (revision < 1) {
            return SAVE_WRONG_SIZE;
        }
        auto *record =
            static_cast<const std::byte *>(sqlite3_column_blob(s, 1));
        const size_t length = sqlite3_column_bytes(s, 1);
        const bool whole = record && digest.size() == sizeof(Digest) &&
                           !std::memcmp(checksum(record, length).data(),
                                        digest.data(), sizeof(Digest));
        // The digest covers the bytes that were stored, whatever their length.
        // Another length with a good digest is a whole save from a build with
        // another layout, and nothing may replace it.
        row = {};
        if (whole && length != sizeof(SlotRecord)) {
            return SAVE_WRONG_SIZE;
        }
        // The caller chose this row. Keep its identity even if the contents
        // are damaged, so that the player can choose to save over them.
        row = {revision, true, digest};
        if (!whole) {
            return length == sizeof(SlotRecord) ? SAVE_REFUSED
                                                : SAVE_WRONG_SIZE;
        }
        char16_t name[MAX_GAMENAME];
        std::memcpy(name, record, sizeof name);
        if (slot_number(name) != slot) {
            return SAVE_REFUSED;
        }
        auto candidate = std::make_unique<SavedGame>();
        auto *bytes = reinterpret_cast<std::byte *>(candidate.get());
        std::memcpy(bytes, record + offsetof(SlotRecord, before), prefix);
        std::memcpy(bytes + suffix, record + offsetof(SlotRecord, after),
                    sizeof(SlotRecord::after));
        if (!game_fits(*candidate) || (check && !check(candidate.get()))) {
            return SAVE_REFUSED;
        }
        std::memcpy(data, bytes, size);
        row.damaged = false;
        return SAVE_OK;
    } catch (const std::runtime_error &e) {
        std::fprintf(stderr, "Game read failed. %s\n", e.what());
        return SAVE_IO_FAILED;
    }
}
} // namespace ngb

namespace
{
// The game reads and writes saves between the calls of one search, so a
// search owns a copy of the rows and holds no database lock.
struct Search {
    std::vector<XGAME_FIND_DATA> games;
    size_t next = 0;
};
} // namespace

void *XFindFirstSaveGame(const char *root, XGAME_FIND_DATA *data)
{
    if (std::strcmp(root, saves_root)) {
        throw std::logic_error("save search outside the profile");
    }
    auto search = std::make_unique<Search>();
    if (!ngb::list_games(search->games) ||
        !XFindNextSaveGame(search.get(), data)) {
        return INVALID_HANDLE_VALUE;
    }
    return search.release();
}

BOOL XFindNextSaveGame(void *handle, XGAME_FIND_DATA *data)
{
    auto &search = *static_cast<Search *>(handle);
    if (search.next == search.games.size()) {
        return FALSE;
    }
    *data = search.games[search.next++];
    return TRUE;
}

BOOL XFindClose(void *handle)
{
    delete static_cast<Search *>(handle);
    return TRUE;
}
