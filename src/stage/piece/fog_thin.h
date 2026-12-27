// the piece uses the player's x coordinate in map space to adjust the fog end
// distance as it draws
#ifndef STAGE_PIECE_FOG_THIN_H
#define STAGE_PIECE_FOG_THIN_H

struct StagePiece;

// 1 while the player's x in the map is below 2.5, falling to 0 at 17.5.
// piece_fog_thin sets it. the tomb's stages fade units by it too
extern float fog_thin_level;

// place the piece without changing alpha. fog_thin_level moves the fog end
// toward 27.5 and hides mesh 0 at full strength. room 0x17 requires the camera
// heading past a half-turn for the fog override.
//
// requires a node. with one command slot left, the second write overruns the
// pool
void piece_fog_thin(StagePiece *pieces, int stage_index, int index);

#endif
