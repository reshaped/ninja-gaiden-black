#pragma once
#include "numbers.h"
#include <cstddef>
#include <optional>
#include <vector>

// Chooses where Flash Step lands, and decides whether he could have walked or
// jumped there. It knows no game. landing.cpp answers from the live world.
namespace ngb::flash
{
struct Place {
    float x, y, z;
};
// Level and of length one.
struct Way {
    float x, z;
};

// Charge each collision call before it runs. The last answer is usable. A
// request after it invalidates the whole plan, even a way out of a wall.
struct ProbeBudget {
    int limit;
    int used = 0;
    bool exhausted = false;

    bool take()
    {
        if (used >= limit) {
            exhausted = true;
            return false;
        }
        ++used;
        return true;
    }
    // Whether what is left is for walks alone.
    bool jumps_spent() const
    {
        return float(used) > float(limit) * jumps_part;
    }
};

// The world as the planner may ask about it. No answer changes anything.
class Ground
{
  public:
    // Where he would stand on the stage at this place, or none within a step
    // up or down, or none that is gentle enough.
    virtual std::optional<float> floor(const Place &at) = 0;
    // Whether the stage is right under this one point.
    virtual bool footing(const Place &at) = 0;
    // Whether nothing solid touches his body. Fighters do not count.
    virtual bool open(const Place &feet) = 0;
    // Whether something as thin as a sheet stands between two bodies. From
    // inside something solid, only what he would enter counts.
    virtual bool wall(const Place &from, const Place &to, bool inside) = 0;
    // Water, a way out of the map, a room that is not ready or one of another
    // stage.
    virtual bool forbidden(const Place &feet) = 0;
    // How many areas the events watch, or none if that is not known. With more
    // than areas_most he crosses nothing.
    virtual std::optional<int> areas() = 0;
    virtual bool in_area(int area, const Place &feet) = 0;
    // How far the nearest fighter's shapes are.
    virtual float clearance(const Place &feet) = 0;
    // Whether the world had to refuse a question.
    virtual bool spent() = 0;
    // Whether to ask nothing more about jumps, so that they never use up what a
    // walk needs. It is true at the latest when it is spent.
    virtual bool jumps_spent() = 0;

    // The rest is for a jump, which can begin above the floor under him.
    // The height of his feet as he leaves.
    virtual float feet() = 0;
    // The floors over and under a place that are gentle enough, between two
    // heights and the highest first. Return how many.
    virtual int floors(const Place &at, float low, float high,
                       float (&found)[floors_most]) = 0;
    // As floor, for one that he need not have walked to.
    virtual std::optional<float> floor_after_jump(const Place &at) = 0;
    // As open and wall, for his body alone, with nothing of what is under it.
    virtual bool open_in_air(const Place &feet) = 0;
    virtual bool wall_in_air(const Place &from, const Place &to) = 0;
    // Whether his body can go straight up from here until his feet are at a
    // height, or down from there.
    virtual bool shaft(const Place &feet, float top) = 0;
    virtual bool wet(const Place &at) = 0;

  protected:
    ~Ground() = default;
};

// An opponent, and how far his shapes reach out behind him and to the sides.
struct Target {
    Place at; // his feet
    Way back;
    float reach;
    bool airborne = false;
};

// Why he lands there, and how he could have got there himself.
enum class LandingKind {
    in_place, // back where he left, since nowhere was free
    below, // straight down from a wall flip
    ahead_on_foot, // where the player wants to go, or close by
    ahead_by_jump,
    at_foe_on_foot, // behind an opponent, or beside him or in front of him
    at_foe_by_jump,
};

struct Landing {
    Place at; // where the game keeps him, which off the ground is his middle
    Way facing;
    LandingKind kind = LandingKind::ahead_on_foot;
    bool grounded = true; // or he ends in the air, over the floor
    float floor = 0; // the floor's height under `at`
    std::size_t target = 0; // which of the opponents

    bool in_place() const
    {
        return kind == LandingKind::in_place;
    }
    bool at_foe() const
    {
        return kind == LandingKind::at_foe_on_foot ||
               kind == LandingKind::at_foe_by_jump;
    }
    bool by_jump() const
    {
        return kind == LandingKind::ahead_by_jump ||
               kind == LandingKind::at_foe_by_jump;
    }
};

// What a search may give when no way leads to what the player wants.
enum class Fallback {
    none,
    nearby, // any place close around him
};

// For tests, which ask about one place at a time. The game asks way_find.
// Whether he could cross to a place in a straight line on foot, and stay there.
// Fighters do not stop him on the way. Correct the height to the floor's there.
bool way_crosses(Ground &ground, const Place &from, Place &to);
// Whether his own jump could carry him from a floor to another, this far across
// and this much higher.
bool jump_reaches(float across, float rise);
// Only the floor under him, with room for the whole descent.
std::optional<Landing> way_below(Ground &ground, Place at, Way facing);
// Where he lands, which is on a floor. way.cpp gives the order of the places.
// If he stays, landing_stay says whom he looks at. There is no answer at all if
// it is not known what the events watch.
std::optional<Landing> way_find(Ground &ground, const Place &from, Way ahead,
                                const std::vector<Target> &targets,
                                Fallback fallback);
} // namespace ngb::flash
