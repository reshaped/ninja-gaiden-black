// crossing the water surface changes fog, lighting, reverb and channel filters
#ifndef CAMERA_WATER_H
#define CAMERA_WATER_H

#include "lighting/fog.h"

// camera_water_state's bits
#define CAMERA_WATER_NOW 0x1 // the camera is in water
#define CAMERA_WATER_BEFORE 0x2 // it was a frame ago
// combine the current and previous frames to detect a surface crossing
#define CAMERA_WATER_STAYED_ABOVE 0
#define CAMERA_WATER_ENTERED CAMERA_WATER_NOW
#define CAMERA_WATER_LEFT CAMERA_WATER_BEFORE
#define CAMERA_WATER_STAYED_UNDER (CAMERA_WATER_NOW | CAMERA_WATER_BEFORE)

// the sides of the surface the camera may be on
#define WATER_ABOVE 0
#define WATER_UNDER 1

// the slots of a side's three fogs: for what lies above the water, for what
// lies under it, and for the surface. with the camera above water, the fog in
// force is WATER_ABOVE's WATER_FOG_ABOVE. under water, it is WATER_UNDER's
// WATER_FOG_UNDER
#define WATER_FOG_ABOVE 0
#define WATER_FOG_UNDER 1
#define WATER_FOG_SURFACE 2
#define WATER_FOGS 3

// no fog or lighting set. keep the current setting if the camera's side of the
// surface has no replacement
#define WATER_NONE (-1)

#define WATER_REVERB_UNDER 3 // the reverb preset under water

// each side's fogs by slot: indices in the map's FogFile, or WATER_NONE
extern int water_fog_indices[2][WATER_FOGS];
// a blend takes the three fogs of the camera's side to new ones
extern int water_fogs_blending; // 1 while a blend runs
extern unsigned int water_fogs_blend_frame; // how many frames it has run
extern unsigned int water_fogs_blend_frames; // how many frames it lasts
extern Fog water_fogs_from[WATER_FOGS]; // what it started from, by slot
extern Fog water_fogs_blended[WATER_FOGS]; // how far it has come, by slot
extern int water_fogs_frame; // the frame camera_water_fogs_step last ran
extern int water_lighting_above; // a lighting set, or WATER_NONE
extern int water_lighting_under;
// the frame camera_water_lighting_step last ran
extern int water_lighting_frame;
// restore this reverb on surfacing. events update it with every preset
// except WATER_REVERB_UNDER
extern int water_reverb_above;

// CAMERA_WATER_NOW and CAMERA_WATER_BEFORE as they stand this frame. a paused
// world keeps them as they were
int camera_water_state(void);
int camera_is_underwater(void); // 1 while the camera is in water

// set three fog slots above water and three below in water_fog_indices order.
// blend the slots on the camera's side over length frames. a WATER_NONE slot
// blends in bytes from before the fog table. interrupting the blend can carry
// those values into the next one. maps without a fog file ignore this call
void camera_water_fogs_set(int length, int above_0, int above_1, int above_2,
                           int under_0, int under_1, int under_2);
// the fog in slot for the camera's side, as far as it has blended. it is null
// for the slot in force, for WATER_NONE and on a map with no fog file
Fog *camera_water_fog(int slot);
// set the lighting set of each side, or WATER_NONE. a new one for the camera's
// side moves in over steps
void camera_water_lighting_set(int steps, int above, int under);

// call each once a frame. on a frame the camera goes in or out of water, each
// changes at once to what is set for the side it comes to. the fogs and the
// lighting do nothing while a scene plays
void camera_water_fogs_step(void); // it also runs the fogs' blend
void camera_water_lighting_step(void);
void camera_water_sound_step(void); // the reverb and the channels' filter

#endif
