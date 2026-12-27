// cave stage handlers and shared effects
#ifndef STAGE_SET_CAVE_H
#define STAGE_SET_CAVE_H

#include "particle/particle.h"

struct Stage;
struct StageMessage;

// the key of STG_CAVE_02's signal for its reveals. STG_CAVE_99's unit sprays
// follow it too
#define CAVE_02_REVEAL_KEY 8

// dispatch by stage ID and return 0. STG_CAVE_01 uses a dock, water surface and
// reflector. _02 has reveals, a burst and a shadow. _03 and _05 run jets. _05
// also casts a shadow. _04 stretches nodes and _06 does nothing. _99 runs
// sprays, tremor and screen distortion.
//
// _02, _04 and _05 start in SHADOW_MODE_IDLE. _04 stops shadows from other
// stages. ending _03 clears signal 10
int cave_start(Stage *stage, StageMessage *message);
int cave_step(Stage *stage, StageMessage *message);
int cave_draw(Stage *stage, StageMessage *message);
int cave_end(Stage *stage, StageMessage *message);

// STG_CAVE_05 runs three jets in room 18. STG_CAVE_03 runs five in room 17.
// each jet fades in on its signal, emits puffs and loops a sound. fade-out
// plays a closing sound. cleanup stops the loops and clears the signals.
//
// step and draw return 1 outside MAP_CAVE or when the room is unavailable. step
// also skips while paused. _03 requires the player in room 14 or 17 to step.
// otherwise return 0
int cave_05_jets_start(Stage *stage);
int cave_05_jets_step(Stage *stage);
int cave_05_jets_draw(Stage *stage);
int cave_05_jets_end(Stage *stage);
int cave_03_jets_start(Stage *stage);
int cave_03_jets_step(Stage *stage);
int cave_03_jets_draw(Stage *stage);
int cave_03_jets_end(Stage *stage);

// below, a step or an emitter does nothing and returns 1 while the world is
// paused. the burst's step and the scene sprays do the same outside their
// scene. every other call returns 0

// STG_CAVE_02 draws six nodes at staggered delays while CAVE_02_REVEAL_KEY is
// raised. their sound never starts. cleanup clears the signal
int cave_02_reveals_start(Stage *stage);
int cave_02_reveals_step(void);
int cave_02_reveals_draw(Stage *stage);
int cave_02_reveals_end(Stage *stage);
// 32 particles at scene_clock 0x21 of scene 0x47, and 32 more at 0x78
int cave_02_burst_start(Stage *stage);
int cave_02_burst_step(Stage *stage);
int cave_02_burst_end(void);

// STG_CAVE_04 stretches three nodes per object kind. track part 0 on the
// first object of each kind. height above the object's origin sets the y
// scale. missing objects leave the nodes flat. moves 2 and 3 drop a puff
// from part 0 each step
int cave_04_stretch_start(Stage *stage);
int cave_04_stretch_step(Stage *stage);
int cave_04_stretch_draw(Stage *stage);
int cave_04_stretch_end(Stage *stage);

// STG_CAVE_99's sprays all go in the list that cave_99_sprays_start takes.
// nothing is emitted into the large list or the last list
int cave_99_sprays_start(Stage *stage);
int cave_99_sprays_end(void);
int cave_99_large_list_start(Stage *stage);
int cave_99_large_list_end(void);
int cave_99_last_list_start(Stage *stage);
int cave_99_last_list_end(void);
// each sprays by scene_clock, in the scene it names
int cave_99_scene_4b_sprays_emit(Stage *stage);
int cave_99_scene_4c_sprays_emit(Stage *stage);
// room 14 with fewer than two CHAR_GOBU gives the first spray a 1 in 4 chance
// per step. room 20 with SOBJ_CV_DOOR7 in move 3 gives the second a 1 in 6
// chance. both require the room to be ready.
//
// the third follows the STG_CAVE_02 reveal signal every eight steps from 60 to
// 240 and every four from 260 to 340
int cave_99_unit_sprays_emit(Stage *stage);

// fade the particle in over the first tenth of its life and out over the last
// fifth. cap alpha at maximum_alpha
//
// @hack link: __forceinline in place of inline expands this call in all four
// particle steps
static __forceinline void cave_particle_fade(Particle *particle,
                                             float maximum_alpha)
{
    int life = particle->life;
    float alpha;
    if (life / 10 > particle->signed_age) {
        alpha = particle->age * (1.0F / life) * 10.0F;
    } else if (life * 4 / 5 < particle->signed_age) {
        alpha = (1.0F - particle->age * (1.0F / life)) * 5.0F;
    } else {
        alpha = 1.0F;
    }
    if (alpha > maximum_alpha) {
        alpha = maximum_alpha;
    } else if (alpha < 0.0F) {
        alpha = 0.0F;
    }
    particle->alpha = alpha;
}

#endif
