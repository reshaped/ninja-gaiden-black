// shared shadow casters. use the first node of each mesh in the range starting
// at _FIRST_MESH and spanning _MESHES
#ifndef STAGE_SET_CASTERS_H
#define STAGE_SET_CASTERS_H

#define AYANE_FIRST_MESH 26
#define AYANE_MESHES 24
#define REI_FIRST_MESH 26
#define REI_MESHES 21
#define DOKU_FIRST_MESH 38
#define DOKU_MESHES 15
#define GAMOF_FIRST_MESH 21
#define GAMOF_MESHES 15
#define HYUDO_FIRST_MESH 71
#define HYUDO_MESHES 10

// include CHAR_HYU_L and CHAR_HYU_R when present in CHAR_HYUDO's shadow.
// only placed parts and joints among their first HYU_MESHES meshes cast
#define HYU_MESHES 28
// the index in units of a CHAR_HYU_L or CHAR_HYU_R not in play
#define HYU_UNIT_NONE (-1)
// how far from CHAR_HYUDO its shadow's eye is, back along shadow_direction
#define HYUDO_SHADOW_EYE_DISTANCE 35.0F

#endif
