// units fade as they cross the camera's line of sight and reappear once clear
#ifndef CAMERA_FADE_H
#define CAMERA_FADE_H

#include "unit/unit.h"

// a unit's flags in unit_camera_fade_flags
#define CAMERA_FADE_OUT 0x01 // it is fading out, or faded out
#define CAMERA_FADE_RUNNING 0x02 // its fade has steps left, out or back
#define CAMERA_FADE_NEVER 0x08 // it is never faded. nothing sets this
// it fades because the sight met a character that hangs from it
#define CAMERA_FADE_HOLDER 0x10
// cancel a running fade next step. a fully faded unit reappears as soon as
// it clears the sight line, without fading back in
#define CAMERA_FADE_DROP 0x20

extern char unit_camera_fade_flags[UNITS];

// attached characters normally fade with their holders. FADE_MODE_APART
// keeps the fades separate. FADE_MODE_EXEMPT never initiates a fade.
// attached items and objects follow the holder's fade
//
// when the player rides a hold target within one unit of the camera, all
// units count as obstructions. during scenes, clear units reappear at once
// and no new fade-out starts
void units_camera_fade(void);
// return 1 if the camera has faded the unit out or a fade is running. attached
// objects and items use the carrier's result. a character also counts as faded
// while its carrier fades out or stays hidden. CAMERA_FADE_HOLDER excludes the
// holder's own fade back in
int unit_is_camera_faded(struct Unit *unit);

#endif
