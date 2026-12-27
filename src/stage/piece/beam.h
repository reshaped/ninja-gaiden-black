// three pieces share each Beam. PIECE_BEAM uses the camera position to set
// brightness and the alphas for PIECE_BEAM_SIDE and PIECE_BEAM_GLOW
#ifndef STAGE_PIECE_BEAM_H
#define STAGE_PIECE_BEAM_H
#include "math/vector.h"

struct StagePiece;

struct Beam {
    // the line's ends, in the world. w is half the beam's width there
    Vector start;
    Vector end;
    Vector direction; // from start toward end, level. the start sets it
    // the near side's alpha is zero at this distance from the line, measured
    // from the camera's position moved to height 1
    float radius;
    // side 1 faces increasing z, or increasing x for a line parallel to z. the
    // far side stays opaque. the camera side fades from full at the line to
    // zero at radius and back to full at twice radius
    float side_alphas[2];
    // the alpha of the glow, from 0.6 to 1. it rises as the camera, near start,
    // looks back along the line
    float glow;
};

// none of these touches a piece that isn't in use. each start stores the piece,
// then runs the step below it once

// light the beam, and take side_alphas[0] as the piece's alpha
void piece_beam_start(StagePiece *pieces, int stage_index, int index);
void piece_beam_step(StagePiece *pieces, int stage_index, int index);
// take side_alphas[1]
void piece_beam_side_start(StagePiece *pieces, int stage_index, int index);
void piece_beam_side_step(StagePiece *pieces, int stage_index, int index);
// take glow
void piece_beam_glow_start(StagePiece *pieces, int stage_index, int index);
void piece_beam_glow_step(StagePiece *pieces, int stage_index, int index);
// hide the piece while neither edge of its beam is on the screen. a beam that
// runs along the view stays shown
void piece_beam_cull(StagePiece *pieces, int stage_index, int index);

#endif
