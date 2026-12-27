#pragma once
#include "way.h"

// The one place that writes the player. While he is away he stands where he was
// with no move, as a scene can leave a character. The game picks the shapes
// that can be hit, pushed or grabbed by the move, so he has none, and it gives
// him no turn to act. It owns his position throughout. A move that goes on
// after the step is laid aside for as long, and all that would run on in it is
// held.
namespace ngb::flash
{
// Why a step may not leave, or why one ended before its time.
enum class Refusal {
    none,
    scene, // one is on, or an event asked for one
    map, // it is not running, or is about to change
    request, // a puzzle, a save, a movie, a screen or other files
    control, // the player is not his own
    life, // dead, defeated or about to be revived
    held, // by a hold, an edge, a blow or a move that he is about to start
    staggered,
    casts, // a Ninpo, or one is still at work
    state, // hidden, or in the middle of another change
    support, // neither on the ground of the stage nor in a jump
    spent, // already stepped during this jump
    way_back, // no resting move, or one that is not allowed here
    solid, // he or somebody he carries could be hit without a move
    no_place, // nowhere to land
};

// What is left of a jump in which a step broke off an attack or a throw. The
// game gives him its own fall for it.
struct Flight {
    unsigned short rest; // that fall
    unsigned short launch; // the jump, or none if he only fell
    // How fast he goes on falling. Upward, so never above 0.
    float fall;
};

// Whether unit 0 is the player's character, and not one made this step.
bool body_is_player();
// Why he is not free to be away. Nothing here changes anything.
Refusal body_interruption_reason();
// Why he may not leave from here.
Refusal body_departure_refusal();
bool body_is_aloft();
bool body_wall_flip();
// Whether he has his feet on a floor.
bool body_stands();
// His speed upward if he falls, or else 0.
float body_fall();
// How far the jump that he is in still takes him up, or 0.
float body_climb();

// Whether a step takes his move along: a charge of the sword, a jump or a fall.
// It breaks off any other. Ask before he leaves.
bool body_move_goes_on();
// He is hidden from here on. A press of this step is kept as below.
void body_leave();
// Ask every step until he is seen, which is on the next one after the last.
// Carried items copy from him one step late. The game finds no press of these
// steps, and the newest one is kept for body_show.
void body_keep_hidden(bool last);
// Whether he still has no move, as body_leave left him.
bool body_is_away();
// Whether the move that he left in still waits for him.
bool body_keeps_move();
// Stand him somewhere else, still unseen. The game must find nothing of the way
// there, or it would sweep him along it and stretch his limbs. If he is to
// stand there he is no longer aloft, unless he has no move to stand in. His
// jump ends with that. A move that goes on turns with him.
void body_put(const Landing &landing);
// Nothing can hit him for a while, unless he charges on.
void body_protect();
// Give him his resting move where he is, still unseen. In the air it is a fall
// that goes on from this speed upward.
unsigned short body_rest(float fall);
// Show him, in the move that he left in if it still waits for him. A press that
// was kept becomes one of this step, unless there is a newer one.
void body_show();
// The player has gone. Release surviving attachments without touching slot 0.
// The next one's presses are his own.
void body_lost();
// Read the stick as let go this step, also in a press that comes with it.
void body_let_go_of_stick();
// Something else has taken over, so make him whole at once. Keep a move that
// the game has given him since, or else the one that he left in. Without either
// he gets a resting move with this speed upward. Return that one, or none.
unsigned short body_restore(float fall);
} // namespace ngb::flash
