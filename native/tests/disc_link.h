#pragma once
// The tests of the link between map 0 and map 1 share these. They start from
// the synthetic save of make_link_start, and disc_fortress.cpp from a save that
// play has reached. The numbers of events, stages and objects belong to the
// real disc.
#include "disc_input.h"
#include "disc_walk.h"
#include "character/info.h"
#include "event/event.h"
#include "game/level.h"
#include "item/inventory.h"
#include "system/main.h"
#include "unit/unit.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

extern unsigned short preload_done_map;
extern unsigned read_seed();
extern unsigned next_seed(unsigned seed);

// Where a test of the link begins.
enum class LinkBegin { NewGame, Menu };
// Find the option that argv gives, set link_run and the profile, and keep the
// words after them.
std::optional<LinkBegin> choose_link_run(int argc, char **argv);
// disc_link_fault.cpp
void check_link_fault();
void check_change_fault();
// disc_link_return.cpp
void check_link_repeat();
void make_link_save();
void check_link_defeat();
void check_link_retry();
// disc_fortress.cpp
void check_fortress_key();
void check_fortress_chapter_2();
void check_fortress_well();
// disc_village.cpp
void check_village_river();
void check_village_yard();

namespace link_test
{
extern const char *const *link_arguments; // the words after the profile
inline const Unit &player = units[0];
constexpr unsigned a = 0, b = 1; // the pad's analog buttons
XINPUT_GAMEPAD button(unsigned index);
void print_state(const char *what);

// Reads that finish in their own time take any number of turns, and only a
// clock can bound a wait for them. Paced reads take the same turns every time,
// but on a busy machine any time. Give up once a wait is long by both.
class Wait
{
    using Clock = std::chrono::steady_clock;
    const char *what;
    Clock::time_point began = Clock::now();
    unsigned first = system_state.frame_count;

  public:
    explicit Wait(const char *what) : what(what)
    {
    }
    void check() const;
    void turn(const XINPUT_GAMEPAD &sample) const
    {
        check();
        device_step(sample);
    }
};

template <class Done, class Input>
void step_until(const char *what, Done done, Input input)
{
    const Wait wait(what);
    for (unsigned turns = 0; !done(); ++turns) {
        wait.turn(input(turns));
    }
}

template <class Done> void step_until(const char *what, Done done)
{
    step_until(what, done, [](unsigned) { return XINPUT_GAMEPAD{}; });
}

// Press A on every fortieth turn, for screens that ask for it.
XINPUT_GAMEPAD accept(unsigned turn);
// The committed games, through a connection of the test's own.
int64_t saved_games();

// Wait for a screen's banner to slide in. The screen takes no press before.
void wait_screen(int request, int banner);
// On the open save screen, save the game over the one that is there or into the
// first slot, and go back to play.
void write_save();

// Turn a New Game, at the player's first control, into the end of chapter 1.
void end_chapter();
// Ask for the save screen where the player stands, and save there with the pad.
// The event that follows the link down can be ready to do so in the save.
void save_here(bool follows = false);

// Load the only saved game from the main menu, up to the press that accepts the
// chapter prompt.
void load_save();
// Load it up to the player's control.
void load_game();
// From where the synthetic save puts the player, take the item beside the well
// and get into the bucket.
void reach_well();
// Jump from a stand toward a point, and stop pushing over it.
void jump(float x, float z, bool far);
// Lean toward the bucket with X until the game takes control.
void use_bucket();

// What the player owns. A change of the map may touch none of it.
struct Kept {
    std::array<unsigned, 4> vitals;
    std::array<unsigned, CHARACTER_SLOTS> slots;
    std::array<unsigned, INVENTORY_ENTRIES> items;
    std::array<unsigned char, LEVELS> level_counts, level_tries, level_states;
    std::array<unsigned, 6> totals;
    bool operator==(const Kept &) const = default;
};
Kept kept();
// The bytes of the frame that is not in play, which holds the map before.
std::vector<char> frame_behind();
// What it held on the turn of the last change.
extern std::vector<char> left_behind;
void print_kept(const char *what, const Kept &all);

// How many numbers the game drew to get from one state of its generator to
// another. No short run of draws leads to a generator that was seeded again.
unsigned draws_between(unsigned from, unsigned to);

// One way through the link. Of the events, the first starts on X in the bucket,
// the second asks for the next map and the third waits for it and follows the
// link. The last belongs to the map entered and gives control back.
struct Passage {
    unsigned short from, to, stage, exit;
    unsigned lower, ask, follow, receive;
    float x, z; // where to push once the player is through
};
constexpr Passage down{0, 1, 90, 1, 395, 396, 397, 2, -9.2F, 15.2F};
constexpr Passage up{1, 0, 27, 1, 5, 6, 7, 398, 24.3F, -20};

// No screen, movie or scene may come between the two maps, and nothing may hold
// play.
void check_quiet();
// The turn on which the next map takes the place of the old one.
void check_change(const Passage &way, unsigned draws);
// Press X in the bucket and ride it through the link. Return the move that the
// player stood in until the game gave control back.
unsigned short ride(const Passage &way);
// The player has to follow a stick that was pushed before that.
void check_control(const Passage &way, unsigned short idle);
// Leave the well and come back to its edge, so that the files of map 0 go.
void visit();
// From the valley of map 0, follow the link down, take a look around and follow
// it back, with three pictures.
void follow_link();
} // namespace link_test
