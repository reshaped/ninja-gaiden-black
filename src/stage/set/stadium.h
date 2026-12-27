// the handlers that STG_STDIM_01, STG_RM_BOF01 and STG_RM_CHR01 share
#ifndef STAGE_SET_STADIUM_H
#define STAGE_SET_STADIUM_H

struct Stage;
struct StageMessage;

// STG_STDIM_01 sets up receiver rules, a shadow, a light and two nodes. the
// next stage in the same slot inherits the rules. scene 0x15 releases
// SOBJ_BOX_EU_U, SOBJ_BF_STAND and SOBJ_SM_SW01 on entry, leaving carried units
// in play.
//
// STG_RM_BOF01 draws billboards and a SegmentStrip with sparks and flashes at
// both ends. STG_RM_CHR01 animates three nodes by scene_clock. failed node
// allocations can lead to null dereferences during draw or cleanup
int stadium_start(Stage *stage, StageMessage *message);
int stadium_step(Stage *stage, StageMessage *message);
int stadium_draw(Stage *stage, StageMessage *message);
int stadium_end(Stage *stage, StageMessage *message);

#endif
