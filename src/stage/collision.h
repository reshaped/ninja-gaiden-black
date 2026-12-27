// collision for the pieces of loaded stages. the collision queries read it
// (collision/stage.h)
#ifndef STAGE_COLLISION_H
#define STAGE_COLLISION_H

// unplace the collision of every piece of the stage at index, and drop its
// edges. a stage without collision is left alone
void stage_collision_reset(unsigned char index);
// place any missing piece collision on an active stage. assumes collision data
// exists and the edges fit in STAGE_EDGES. changes the current matrix.
//
// without a collision mesh the box includes a leftover point from the previous
// piece and can be too large
void stage_collision_place(unsigned char index);
// reset and place the collision of the stage of id, if it is loaded
void stage_collision_rebuild(unsigned short id);

#endif
