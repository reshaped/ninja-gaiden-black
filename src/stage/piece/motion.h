// pieces that wobble, turn, bob and spin
#ifndef STAGE_PIECE_MOTION_H
#define STAGE_PIECE_MOTION_H
#include "math/matrix.h"
#include "math/vector.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif

struct Stage;
struct StagePiece;

// turns about x, y and z that wander at random, in radians. each has a speed,
// added to it once a frame, and a rate, added to the speed
struct Wobble {
    float periods[3]; // a rate is drawn again every period + 1 frames
    char pad_c[4];
    float strengths[3]; // a rate is drawn from -strength to strength
    char pad_1c[4];
    float limits[3]; // a speed is held from -limit to limit
    char pad_2c[4];
    float reaches[3]; // past its reach, a turn's outward rate is reversed
    char pad_3c[4];
    int frame; // system_state.frame_count when it last stepped
    unsigned int counts[3]; // the frames since each rate was drawn
    float rates[3];
    char pad_5c[4];
    float speeds[3];
    char pad_6c[4];
    float turns[3];
};

// a PIECE_WOBBLE piece's data
struct WobbleState {
    int relocated;
    char pad_4[0xc];
    Vector spin; // added to angles once a frame, in radians
    int frame; // system_state.frame_count when angles last turned
    char pad_24[0xc];
    float angles[3]; // the spin so far, about x, y and z
    char pad_3c[4];
    // an offset in the map file until relocated is set. pieces may share one
    Wobble *wobble;
    char pad_44[0xc];
    Matrix matrix; // the piece's as stored. each step turns a copy
};
#ifdef NGB_ARM64
inline constexpr ngb::PackedRecord<WobbleState, 1> wobble_state_record = {
    144, {{64, offsetof(WobbleState, wobble), sizeof(Wobble)}}};
#endif

// the next two starts store a piece in use. the piece's new kind runs the step
// of the same name. a step does nothing while the world is paused

void piece_wobble_start(StagePiece *pieces, int stage_index, int index);
// turn the piece by its spin and its wobble, each stepped once a frame
void piece_wobble_step(StagePiece *pieces, int stage_index, int index);
void piece_turn_start(StagePiece *pieces, int stage_index, int index);
// turn the piece at one scene_clock of the scene its data names, and turn it
// back at another
void piece_turn_step(StagePiece *pieces, int stage_index, int index);

// both handlers require data but ignore the used flag. pausing holds the
// current position

// stretch the piece up and down, and set its alpha by the same wave. it isn't
// moved to its position
void piece_bob_step(StagePiece *pieces, int stage_index, int index);
// turn the moving piece in the stage's MapFrame and preserve its alpha.
// the frame translation is applied twice
void piece_spin_step(Stage *stage, int stage_index, int index);

// turn 120 degrees about y over 60 steps. all pieces share the count.
// the stage must switch the piece from the start handler to the step handler

// place the piece at the current angle. unless paused, advance the shared
// count until the turn ends. the first increment starts controller rumble
void piece_turning_step(StagePiece *pieces, int stage_index, int index);
// start the count again, and run the step
void piece_turning_start(StagePiece *pieces, int stage_index, int index);
// start the count again, and place a piece in use unturned
void piece_turning_reset(StagePiece *pieces, int stage_index, int index);

#endif
