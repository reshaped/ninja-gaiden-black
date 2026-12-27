#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct SavedGame;
struct sqlite3;
struct XGAME_FIND_DATA;
namespace ngb
{
// A Mac profile has a separate database and file identity. Mount it on
// the simulation thread before game_boot and close it after the last task.
class Profile
{
  public:
    struct Volume {
        uint64_t available, total, free;
        unsigned cluster;
    };
    using VolumeProbe = bool (*)(const char *, Volume &);
    static bool volume(Volume &info);
    static const char *filename();
    // Why some of the session's settings are not in the file, or null. The game
    // drops the result of a write, so somebody else has to tell the player.
    static const char *unsaved_settings();
    // The Mac menu shares the profile across slots. Its settings live
    // outside the game's fixed-size SystemSave.
    bool flash_step_enabled() const;
    static void save_flash_step(bool enabled);
    explicit Profile(const char *path, VolumeProbe probe = nullptr);
    Profile(const Profile &) = delete;
    Profile &operator=(const Profile &) = delete;
    ~Profile();

    int64_t revision() const
    {
        return settings_.revision;
    }

    // The revision that a write to this slot replaces. Zero requires the
    // slot to have no row, and -1 refuses every write.
    int64_t game_revision(int slot) const
    {
        return games_.at(slot).revision;
    }

  private:
    struct Row {
        int64_t revision = -1;
        // The game was told that this row is damaged. A write keeps its bytes
        // in the table of damaged rows.
        bool damaged = false;
        // As stored, for a game. Two copies of a profile can come to the same
        // revision with different games.
        std::string digest = {};
    };
    sqlite3 *db_ = nullptr;
    Row settings_;
    std::string unsaved_;
    std::string unsaved_flash_step_;
    bool lost_ = false; // No later write can store those any more.
    std::array<Row, 30> games_;
    bool listed_ = false;
    VolumeProbe probe_;
    int read_slot(int slot, const char *directory, void *data, unsigned size,
                  int (*check)(void *), Row &row);
    void learn_free_slots(const std::vector<XGAME_FIND_DATA> &games);
    friend bool list_games(std::vector<XGAME_FIND_DATA> &);
    friend bool read_games(
        const std::function<bool(const XGAME_FIND_DATA &)> &,
        const std::function<void(XGAME_FIND_DATA &, SavedGame &, int)> &);
    friend int read_game(const char *, void *, unsigned, int (*)(void *));
    friend int write_game(char *, const char16_t *, void *, unsigned,
                          int (*)(void *));
    friend int read_settings(void *, unsigned, int (*)(void *));
    friend int write_settings(void *, unsigned, int (*)(void *));
};

// Until list_games has succeeded once, a failed query throws its error.
int read_settings(void *data, unsigned size, int (*check)(void *));
int write_settings(void *data, unsigned size, int (*check)(void *));
// Return every saved game in slot order and learn which slots are free.
// Return false when the query fails, which leaves every slot as it was. If the
// profile's first one fails, throw the error.
bool list_games(std::vector<XGAME_FIND_DATA> &games);
// List the saved games and read the wanted ones, all in one transaction. Each
// goes to take with the result of its read, which can say that it is damaged.
// After the last one, adopt the identities of those that were read and learn
// which slots are free. A failure returns false and leaves every slot as it
// was, so the caller must not show anything that take was given.
bool read_games(const std::function<bool(const XGAME_FIND_DATA &game)> &wanted,
                const std::function<void(XGAME_FIND_DATA &game, SavedGame &data,
                                         int result)> &take);
// Return SAVE_CHANGED if the slot holds another save than directory names.
int read_game(const char *directory, void *data, unsigned size,
              int (*check)(void *));
int write_game(char *directory, const char16_t *name, void *data, unsigned size,
               int (*check)(void *));
} // namespace ngb
