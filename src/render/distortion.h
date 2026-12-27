// model_node_distortion_queue distorts the background behind a node
#ifndef RENDER_DISTORTION_H
#define RENDER_DISTORTION_H

#define DISTORTIONS 100
// the count at which distortion_new returns null, far past the pool's end
#define DISTORTION_COUNT_LIMIT 0x800

struct Distortion {
    float alpha; // from 0 to 1
    float bump[4]; // stage 1's bump environment matrix: 00, 01, 10 and 11
    // stage 2 normally multiplies alpha by the texture alpha. set this flag to
    // disable that stage and use vertex alpha
    int two_stages;
};

// the distortions taken this frame
//
// @hack link: the eight-byte wrapper around the unsigned short affects
// effect_80_whirl_mist_mimic_draw
struct DistortionCount {
    unsigned short count;
    unsigned char pad_2[6];
};
extern DistortionCount distortion_count;

// clear the pool and create any missing shaders
void distortions_init(void);
// initial alpha is 1 and the diagonal bump scale is 0.2. the pool holds
// DISTORTIONS entries but allocation continues out of bounds until
// DISTORTION_COUNT_LIMIT
Distortion *distortion_new(void);

// the two calls model_node_distortion_queue queues

// set the states of a distorted part as it draws. state_cache must hold the
// part's world matrix
void distortion_draw(Distortion *distortion);
// turn the pixel shader off, wrap stages 0 and 1, and give stages 0 to 2
// coordinate set 0. stage 1's texture transform becomes matrix_base. the other
// states stay
void distortion_end(void *unused);

#endif
