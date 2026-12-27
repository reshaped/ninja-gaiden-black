// after-images draw fading copies of a unit along its recent path. frozen
// copies all use the starting pose. posed copies use the pose recorded at each
// position. a part after-image follows one body part
#ifndef EFFECT_AFTERIMAGE_H
#define EFFECT_AFTERIMAGE_H

#include "math/matrix.h"

struct Unit;

#define AFTERIMAGE_NONE 0xff // what a start returns where it starts none

// the commands of afterimage_command, each with the arguments it reads
#define AFTERIMAGE_PART_START 0 // value: the part. a: count. b: copies
#define AFTERIMAGE_PART_FADE 1 // value: the part. a: steps
#define AFTERIMAGE_FROZEN_START 2 // value: count. a: each_step. b: mode
#define AFTERIMAGE_FROZEN_RECORD 3
#define AFTERIMAGE_FROZEN_FADE 4 // value: steps
#define AFTERIMAGE_POSED_START 5 // value: count. a: each_step. b: mode
#define AFTERIMAGE_POSED_RECORD 6
#define AFTERIMAGE_POSED_FADE 7 // value: steps
#define AFTERIMAGE_PART_SKIP_FADE 8 // value: the part
#define AFTERIMAGE_FROZEN_SKIP_FADE 9
#define AFTERIMAGE_POSED_SKIP_FADE 10
#define AFTERIMAGE_PART_SET_EASE 11 // value: the part. b: ease
#define AFTERIMAGE_FROZEN_SET_EASE 12 // a: ease
#define AFTERIMAGE_POSED_SET_EASE 13 // a: ease
#define AFTERIMAGE_EVERY_PART 0xffff // the part that stands for every part

// these modes control automatic recording during the fade. explicit record
// calls still capture a sample in either mode
#define AFTERIMAGE_RECORD_UNTIL_FADE 0
#define AFTERIMAGE_RECORD_THROUGH_FADE 1

// the curves of a fade, for a t from 0 to 1. any other ease is linear
#define AFTERIMAGE_EASE_LINEAR 1
#define AFTERIMAGE_EASE_SINE_OUT 2 // sin(t * pi / 2)
#define AFTERIMAGE_EASE_SINE_IN 3 // 1 + sin((t - 1) * pi / 2)
#define AFTERIMAGE_EASE_SQUARE 4
#define AFTERIMAGE_EASE_ABS 5 // sqrt(t * t), which is t
#define AFTERIMAGE_EASE_FOURTH 6
#define AFTERIMAGE_EASE_SIXTH 7
#define AFTERIMAGE_EASE_EIGHTH 8

// the most places an after-image keeps
#define AFTERIMAGE_PLACES 8 // a frozen or posed one
#define PART_AFTERIMAGE_PLACES 16 // a part one

// by unit, the index of the frozen or posed after-image that afterimages_queue
// draws, or AFTERIMAGE_NONE
extern unsigned char unit_afterimage_slot[64];

// a unit can have one frozen and one posed after-image. only the most recently
// started one draws. each stores the last count positions. callers must keep
// count within AFTERIMAGE_PLACES. set each_step to record automatically, or
// call the record function for each sample.
//
// while paused, starts return AFTERIMAGE_NONE and fades return 0 without
// changing the after-image

// free every frozen and posed after-image
void unit_afterimages_reset(void);
// replace the unit's frozen after-image using an AFTERIMAGE_RECORD_ mode.
// return its index or AFTERIMAGE_NONE if the pool is full or count is zero. a
// single sample never draws. the model must have a PART_TREE_FOCUS entry
int frozen_afterimage_start(Unit *unit, unsigned char count, int each_step,
                            unsigned char mode);
// fade unit's after-image out over steps, then free it. it returns 1 when the
// fade starts. it returns 0 when unit has none, when it fades already, or when
// frozen_afterimage_skip_fade was called to skip it
int frozen_afterimage_fade(Unit *unit, char steps);
// have unit's after-image keep a place now. it returns whether unit has one
int frozen_afterimage_record(Unit *unit);
// skip the next fade and return whether the unit has an after-image. freeing it
// before the fade leaves the flag set for the next occupant of the slot
int frozen_afterimage_skip_fade(Unit *unit);
// advance all frozen after-images. free one immediately if its unit loses its
// model or takes a hit, or if the unit is an item whose carrier takes a hit
void frozen_afterimages_step(void);
// queue mesh at each place of after-image index. older places are fainter. part
// is as for afterimages_queue. it returns 0 when the after-image isn't unit's
int frozen_afterimage_queue(int part, int index, Unit *unit, int mesh);
// give the fade of unit's after-image the curve ease. the argument unused does
// nothing. it returns whether unit has one
int frozen_afterimage_set_ease(Unit *unit, int unused, int ease);

// posed after-images need no PART_TREE_FOCUS entry. automatic and explicit
// recording store different transforms for the same mesh. see
// posed_afterimage_record
int posed_afterimage_start(Unit *unit, unsigned char count, int each_step,
                           unsigned char mode);
int posed_afterimage_fade(Unit *unit, char steps);
int posed_afterimage_record(Unit *unit);
int posed_afterimage_skip_fade(Unit *unit);
void posed_afterimages_step(void);
int posed_afterimage_queue(Unit *unit, int mesh, int part, int index);
int posed_afterimage_set_ease(Unit *unit, int unused, int ease);
// return a scale by how far matrix's x axis is turned from camera.angle_y. it
// is 1 up to 3/8 of a turn, then rises evenly to 1 + scale at half a turn.
// matrix must be aligned
float matrix_turned_from_camera_scale(const Matrix *matrix, float scale);

// free every after-image
void afterimages_reset(void);
// run an AFTERIMAGE_ command on the unit at index. AFTERIMAGE_EVERY_PART
// requires a model. for ITEM_FU_SYURI, ITEM_FU_SYU2 and ITEM_E_FU_SYU,
// AFTERIMAGE_POSED_START ignores value, a and b. these items keep four
// positions and record one every step, even while fading.
//
// a failed frozen or posed start hides the current after-image. this also
// happens when paused
void afterimage_command(unsigned char index, unsigned short command,
                        unsigned short value, unsigned short a,
                        unsigned short b);
// queue mesh at each copy of the after-images that afterimage_command started
// for unit. part is the variant of the mesh's MESH_COMMAND_AFTERIMAGES
void afterimages_queue(Unit *unit, int mesh, int part);
// return the curve ease at step / total, or 1 minus it where reverse is set
float afterimage_ease(int ease, int reverse, int total, int step);

// the part after-images. each keeps a place each step until it fades. they
// start and fade even while world_paused is set

// free every part after-image
void part_afterimages_reset(void);
// step them all, unless world_paused is set. one is freed at once when its unit
// loses its model, or is a character and takes a blow
void part_afterimages_step(void);
// keep the last count positions of a part, up to PART_AFTERIMAGE_PLACES. draw
// copies along that path. a full ring puts the last copy at the newest sample.
// copies between samples snap to the older position
//
// return the slot index or AFTERIMAGE_NONE if no slot is free or either count
// is zero. one part can have multiple slots. the functions below find only the
// first
int part_afterimage_start(Unit *unit, int copies, unsigned int count, int part);
// as the frozen functions, for unit's after-image of part
int part_afterimage_fade(Unit *unit, int part, int steps);
int part_afterimage_skip_fade(Unit *unit, int part);
int part_afterimage_set_ease(Unit *unit, int part, int unused, int ease);
// queue mesh at each copy. copies further back are fainter. it returns 0 when
// unit has none of part
int part_afterimage_queue(int part, Unit *unit, int mesh);

#endif
