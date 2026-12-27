// the 256 puffs: meshes of the effects' file that drift, slow and fade, each
// facing the camera
#ifndef EFFECT_PUFF_H
#define EFFECT_PUFF_H

#include "math/vector.h"

// a puff's colour is texture_factor_fade_color, which also scales its alpha
struct Puff {
    Vector position;
    Vector velocity; // per step
    Vector scale; // its mesh's, in x and y. z is not read
    int used; // 1 while in use
    int age; // in steps
    int life; // the age at which a step frees it
    int fade_from; // the age after which it fades out
    int animation_step; // the steps of its mesh's animation so far
    float alpha; // between its fade in and its fade out
    float drag; // the share of its velocity it loses each step
    float rise; // added to its velocity's y each step
};

// start at position. each step reduces velocity by the fraction drag, adds rise
// to y velocity and moves the puff. size scales the mesh. fade in to alpha over
// two steps, fade out after fade_from and expire at life. skip the puff if all
// 256 slots are in use
void puff_add(const float *position, const float *velocity, float alpha,
              float size, float drag, float rise, int life, int fade_from);
// start a large faint puff and a small one near position, while any is free
void puffs_add_pair(const float *position);
// free all 256
void puffs_reset(void);
// move and age every puff, and free each that has reached its life, unless
// world_paused is 1
void puffs_step(void);
// queue the puff meshes and restore the current matrix. running out of pass
// states or state commands skips the remaining puffs and leaves the base matrix
// current
void puff_meshes_queue(void);

#endif
