#pragma once
struct Vector;
struct QuadVertex;

namespace ngb
{
// Flash Step is an addition by the port. The original game does not have it.
// The simulation thread installs and removes the hooks between frames.
// They stay installed until the current move has finished.
// The game calls each without a look, so a table must have them all. One that
// leaves any out does not build.
struct FlashStepHooks {
    // Each step of play in slot 4, once its pads are read and before any unit
    // senses or acts.
    void (*turn)();
    // Each step of the map in slot 1, once its events have run and before it
    // does anything that they asked for.
    void (*guard)();
    // The places that an event asks about unit 0, as it asks, in slot 1. Points
    // and boxes are in the map's coordinates.
    void (*near_point)(const Vector &centre, float range_squared);
    void (*in_box)(const float (&box)[9]); // corner, size, degrees
    void (*in_volume)(unsigned char volume);
    void (*in_room)(unsigned char room);
    void (*on_line)(const float (&line)[7]); // both ends, radius
    // Whether a list of moves that does not hold the one of the unit whose turn
    // it is should count as if it did. In slot 4.
    int (*stands_for)(int list);
    // May move the point that the camera follows on a unit. In slot 10, and
    // while the game is paused.
    void (*lead)(Vector *point, int subject);
    // Each step in slot 14, after the camera and once the game has queued all
    // that it will draw.
    void (*draw)();
    // Just after the right end of the life meter in the play HUD.
    void (*meter)(const QuadVertex *cap);
};
inline thread_local const FlashStepHooks *flash_step;

// The General page edits a copy until the player leaves Options. The
// session applies the choice between frames and saves it with the profile.
inline thread_local bool flash_step_enabled;
inline thread_local bool flash_step_edited;
} // namespace ngb
