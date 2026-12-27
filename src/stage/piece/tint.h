// STG_YASIK_99's tint, and the pieces that follow it: some are drawn in its
// colour, and some crossfade between textures as it blends
#ifndef STAGE_PIECE_TINT_H
#define STAGE_PIECE_TINT_H

struct Stage;
struct StagePiece;

// PieceTint.state's values: the tint holds one of its colours, or blends from
// one to the next
enum PieceTintState {
    PIECE_TINT_FIRST,
    PIECE_TINT_FIRST_TO_SECOND,
    PIECE_TINT_SECOND, // the tint never leaves this for those below
    PIECE_TINT_SECOND_TO_THIRD,
    PIECE_TINT_THIRD,
    PIECE_TINT_THIRD_TO_FIRST
};

// PieceTint.texture_factor before a blend shows: white, with an alpha of 0
#define PIECE_TINT_WHITE 0xffffff

struct PieceTint {
    int state; // a PieceTintState
    unsigned int step; // how far a blend has run, from 0 to steps
    unsigned int steps;
    // white, with how far the blend has gone as its alpha
    unsigned int texture_factor;
    unsigned int color; // the tint's colour now, a D3DCOLOR
    char unk_14[8];
    // three colours, each as alpha, red, green and blue, from 0 to 1
    float colors[3][4];
};

// STG_YASIK_99's start resets it, and its step steps it (stage/set/yasiki.h).
// the pieces only read it
extern PieceTint piece_tint;

// both handlers store active pieces and assume a valid node. if the state pools
// fill, the piece draws without its tint or blend

// crossfade between the meshes assigned to two tint colors. for each part,
// take the first texture of the matching part in both meshes. stage 0 gets
// the outgoing texture, stage 1 the incoming texture.
//
// missing meshes skip the blend. matching parts, source textures and two
// destination texture stages per material are all assumed
void piece_texture_cycle_step(Stage *stage, int stage_index, int index);
// draw the piece multiplied by the tint's colour, with the fog off. its
// materials must have two texture stages or fewer, unchecked
void piece_store_tinted(StagePiece *pieces, int stage_index, int index);

#endif
