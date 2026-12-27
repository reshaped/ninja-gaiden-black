// pieces whose mesh a vertex shader waves, and the shader for each
// stage's pieces
#ifndef STAGE_PIECE_WAVE_H
#define STAGE_PIECE_WAVE_H

struct ShaderPair;
struct StagePiece;

// one of a wave's two bands: three constants for the vertex shader. the draw
// divides over_rate by the wave's rate, and multiplies by_phase by its phase
struct WaveBand {
    float over_rate[3];
    float by_phase[3];
    float unscaled[3];
};

// a wave piece's data. its rate eases toward a target that changes at random
struct Wave {
    WaveBand bands[2];
    // each step picks a new target at a chance of 1 in period. the rate takes
    // period steps to reach it. period must not be 0
    unsigned int period;
    float low; // a target's range
    float high;
    float phase; // in radians. rate is added to it each step
    float rate;
    float target;
    unsigned int steps; // the steps left until the rate reaches target
};

// the vertex shader of each stage's wave pieces, by stage index, or null.
// STG_YASIK_99's handlers take and release its shader (stage/set/yasiki.h).
// nothing uses the sixth
extern ShaderPair *stage_shader_pairs[6];

// store the active piece and queue its wave shader. pausing freezes the wave.
// the device must provide lights 0 through 7. the shader accepts enabled
// directional lights in slots 0 through 2 and point lights in 3 and 4
void piece_wave_step(StagePiece *pieces, int stage_index, int index);

#endif
