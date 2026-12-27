#pragma once

struct QuadVertex;

// The afterimages in the world and the mark beside the life meter.
namespace ngb::flash
{
enum class Phase;

// Copy the pose that he leaves in, before anything of him changes.
void ink_leave();
// He is back where he now stands.
void ink_return();
// Queue what belongs to this phase of the step, at this age, behind every item
// that the game has queued.
void ink_queue(Phase phase, int age);
// The right end of the bar and the number of steps since departure.
void ink_meter(const QuadVertex *cap, int steps, bool active);
} // namespace ngb::flash
