#ifndef STAGE_SET_HELL_H
#define STAGE_SET_HELL_H

struct Stage;
struct StageMessage;

// install receiver rules, idle the shadow projector and disable buffer passes
int hell_start(Stage *stage);
// a selected event owns the shadow. without one, only Ayane casts a shadow
// in SCENE_HELL_AYANE. that scene skips the screen shade and raises signal
// 0x1a on entry
//
// signal 0x18 repeats a sound every 150 unpaused steps. SOBJ_HE_SW01 and
// SOBJ_HE_REI each use a different fog preset
int hell_step(Stage *stage, StageMessage *message);
// stop the projector, clear receiver rules and restore shadow intensity
int hell_end(Stage *stage);

#endif
