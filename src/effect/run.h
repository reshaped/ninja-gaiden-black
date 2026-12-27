// the effect systems, run together: the effects, their particles, and all that
// steps and draws beside them
#ifndef EFFECT_RUN_H
#define EFFECT_RUN_H

// 1 once a frame has been queued since unit_kind_effects_restart last ran
extern int effects_queued_late;
// map_state as the last frame was queued
extern unsigned char map_state_late;
// set if CPU or GPU time exceeded 95 percent of the previous frame. some
// emitters and updates skip work while this is set
extern int effects_frame_slow;

// end every effect but an EFFECT_ITEM_GLOW, and every particle, unit fade,
// decal, puff and arc. it sets buffer_pass_on
void effect_systems_end(void);
void effect_systems_step(void);
// queue the frame's draws
void effect_systems_queue(void);
// queue point sprites and the buffer pass last. this resets distortion_count,
// so finish all distortion allocations for the current frame before calling
void effect_systems_queue_late(void);
// clear effects, trails, particles, unit effect records and actors. stop screen
// spin, grid and freeze, then allocate fresh particle lists. the first call
// also sets up shaders, ripples, docks and drops
void effect_systems_reset(void);
// put back what each map starts with: the sound settings and decals_age on, no
// arc, after-image, unit fade, drop, pending effect or slot, and every unit's
// held effect done
void effect_systems_map_start(void);

#endif
