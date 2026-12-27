// Synthetic starts of play. A run that needs a stage which no route reaches
// begins play there. The title, the menus and New Game come first, from the
// controller. Then play_begin resets play and asks for the first map, and
// before map_change has read that request the test writes another over it. The
// write is the whole start. map_change loads the map and builds the stage, and
// the test stops at the chapter's prompt, where play is held.
//
// Such a run is not a route, and shows nothing about how play reaches a stage.
#pragma once
#include <stdexcept>

// What a run may write over the game's own choices. The option for the run
// declares it. Each writer refuses every other run, so that no route can take a
// synthetic step on its way.
enum class Synthetic { None, Difficulty, Start, Story };
void declare_synthetic(Synthetic writes);
struct UndeclaredWrite : std::logic_error {
    using logic_error::logic_error;
};
// Call this first in a function that writes, before it changes anything.
void require_synthetic(Synthetic write);
// Try the writers that this run has not declared, on the turn that a synthetic
// start would write in. Each must refuse and leave the game's start alone.
void check_writes_refused();
// Give play the synthetic difficulty in place of the one New Game chose.
void write_synthetic_difficulty();

// What such a run does at its first start, and from its first prompt on.
struct SyntheticStarts {
    void (*choose)();
    void (*check)();
};
extern const SyntheticStarts *synthetic_starts;

// Write the map and the stage over the ones that play_begin asked for. The
// caller stands on the turn that ended play_begin.
void write_start(unsigned short map, unsigned short stage);
// Begin play again for the next start, and stop at its prompt. The caller
// stands at the prompt of the last one. The test gives the answer that the
// prompt after a defeat calls Retry, and the game ends play and begins it anew.
void start_again(unsigned short map, unsigned short stage);

// Synthetic. Ask for a scene in play, as an event would, and look at the maps
// in the game's two frames when it gives the player's map back. With evict, a
// third map takes the frame that is not in play during the scene.
void check_borrowed_map(unsigned short scene, bool evict);
