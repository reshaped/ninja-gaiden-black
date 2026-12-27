#pragma once
#include "body.h"
#include "landing.h"

// Flash Step. One press of its button takes the player out of the world for
// shown_at steps and brings him back behind an opponent, or where the stick
// points. It is an addition by the port. The original game does not have it.
namespace ngb::flash
{
enum class Phase {
    idle,
    gone, // no move, unseen
    placed, // his own again, still unseen
    back, // whole. He may leave again as soon as this is over.
};

// The step that is under way, or the last one.
struct Departure {
    Phase phase = Phase::idle;
    int age = 0; // steps since he left, unless idle
    std::optional<Foe> foe; // the one he went for
    // Where he goes, and from placed_at on where he came back.
    std::optional<Landing> landing;
};

// What came of the presses so far.
struct Counts {
    unsigned left = 0, returned = 0, interrupted = 0;
    unsigned refused = 0; // expired, blocked or already spent
    Refusal why = Refusal::none; // for the last one refused or interrupted
};

// He looks for a place as he leaves, and again as he is put down.
enum class Search { departure, arrival };
using SearchObserver = void (*)(Search, const SearchCost &);

// switch on the simulation thread between frames
void turn_on();
// stop accepting presses and retry each frame until the hooks are gone
void turn_off();
// Whether its button is down, at each poll of the pads. It is not one of the
// game's.
void button(bool down);

// For tests and tools. Nothing in the game asks for these.
const Departure &departure();
const Counts &counts();
// Have each search on this thread measured from here on.
void observe_searches(SearchObserver observer);
} // namespace ngb::flash
