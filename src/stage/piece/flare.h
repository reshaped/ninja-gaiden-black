// flares: quads that face the camera, pulse in size, and fade into the fog. a
// handler does nothing to a piece not in use, unless it says otherwise
#ifndef STAGE_PIECE_FLARE_H
#define STAGE_PIECE_FLARE_H

struct StagePiece;

// a flare piece's data
struct Flare {
    float width; // its size, which the pulse scales
    float height;
    float fade; // 1 up to the fog's start, falling to 0 at its end
    float flicker; // piece_flare_facing scales the alpha by it
    float to_camera[3]; // from the piece toward the camera, 0.01 long
    unsigned int step; // the pulse's, from 0 to 99 and round again
};

// store the flare, start its pulse at random, and make it a PIECE_FLARE
void piece_flare_start(StagePiece *pieces, int stage_index, int index);
// place the flare at half its size, turned to the camera's heading. its pulse
// goes on unless the world is paused
void piece_flare_step(StagePiece *pieces, int stage_index, int index);
// reuse the last pulse and fade at full size. each variant sits higher and
// closer to the camera. piece_flare_facing also scales by 1.7 and follows
// camera pitch
void piece_flare_place(StagePiece *pieces, int stage_index, int index);
void piece_flare_place_raised(StagePiece *pieces, int stage_index, int index);
void piece_flare_facing(StagePiece *pieces, int stage_index, int index);

// flares that go out while CHAR_ARUMA is in play. the last two then give the
// piece an alpha of 0, in use or not
void piece_flare_unless_aruma_start(StagePiece *pieces, int stage_index,
                                    int index);
void piece_flare_unless_aruma(StagePiece *pieces, int stage_index, int index);
void piece_flare_facing_unless_aruma(StagePiece *pieces, int stage_index,
                                     int index);

#endif
