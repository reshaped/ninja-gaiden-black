// each track interpolates one value between keys. time is in frames
#ifndef MOTION_TRACK_H
#define MOTION_TRACK_H

#include "math/angle.h"

#define TRACK_ENDED 0 // past the list's end, holding its last value
#define TRACK_KEYED 1
// three tracks share a list of x, y and z angles stored directly as three words
// per frame
#define TRACK_FRAMES 2

#define TRACK_FIRST_FRAME 1 // the frame every list starts at

struct Track {
    short state; // a TRACK_ value
    // first frame of the key, final frame for TRACK_ENDED or cursor frame for
    // TRACK_FRAMES
    short start;
    short end; // final frame of this key
    short duration; // frames
    unsigned short *cursor; // next key or current frame
    // cubic coefficients in ascending powers of frames since start
    float value;
    float linear;
    float quadratic;
    float cubic;
};

// same conversion as RADIANS_TO_ANGLE with pi rounded to six digits
#define TRACK_RADIANS_TO_ANGLE (ANGLE_HALF_TURN / 3.14159F)

// seek before sampling. outside the current key this extrapolates the cubic
inline float track_value(const Track *track, float time)
{
    float t = time - track->start;
    return ((track->cubic * t + track->quadratic) * t + track->linear) * t +
           track->value;
}

// seek forward to the key containing time. earlier times leave the current key
// unchanged
void track_seek(Track *track, int time);
// initialize x, y and z tracks. matching pointers at keys[0] and keys[1] signal
// one shared TRACK_FRAMES list
void tracks_start(Track *tracks, unsigned short **keys);
// sample three tracks at time. TRACK_FRAMES is invalid here
void tracks_values(Track *tracks, int time, float *values);
// convert radians to math/angle.h units. a TRACK_FRAMES list must reach time.
// there is no bounds check
void tracks_angles(Track *tracks, int time, int *angles);

#endif
