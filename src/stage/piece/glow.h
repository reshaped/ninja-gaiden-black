// camera-facing glows flicker and fade with fog and camera proximity. separate
// modes above and below water can hide the mesh or choose its draw pass
#ifndef STAGE_PIECE_GLOW_H
#define STAGE_PIECE_GLOW_H

struct Stage;
struct StagePiece;

// a Glow's modes
#define GLOW_HIDDEN 0
#define GLOW_FAR 1 // shown, its mesh drawn in MESH_PASS_FAR
#define GLOW_MIDDLE 2 // shown, its mesh drawn in MESH_PASS_MIDDLE

// a PIECE_GLOW_MODE or PIECE_GLOW piece's data
struct Glow {
    int mode_above; // the mode while the camera is above water
    int sort_key_above; // the sort_key the mesh's parts then take
    int mode_under; // the same while it is under water
    int sort_key_under;
    // the rest is the quad's. a PIECE_GLOW_MODE piece doesn't read it
    float width;
    float height;
    float length; // how far the quad stands toward the camera
    float weight; // scales its alpha
    float flicker; // scales its size and alpha. it is 1 or a little less
};

// store the active piece, select the mode for the camera's side of the surface
// and switch to PIECE_GLOW_MODE
void piece_glow_mode_start(Stage *stage, int stage_index, int index);
// the same, without storing the piece
void piece_glow_mode_start_unstored(Stage *stage, int stage_index, int index);
// give the mesh the other side's mode as the camera crosses the surface
void piece_glow_mode_step(Stage *stage, int stage_index, int index);
// the start and step of a PIECE_GLOW piece, which has the mode and the quad
void piece_glow_start(Stage *stage, int stage_index, int index);
void piece_glow_step(Stage *stage, int stage_index, int index);

// glows with no mode. the sized one's data has a length and a weight, and the
// others stand 0.3 toward the camera. the upright one turns to the camera's
// heading but not its pitch
void piece_glow_sized_step(StagePiece *pieces, int stage_index, int index);
void piece_glow_upright_step(StagePiece *pieces, int stage_index, int index);
void piece_glow_facing_step(StagePiece *pieces, int stage_index, int index);

#endif
