// effects triggered during specific scenes
#ifndef EFFECT_SCENE_H
#define EFFECT_SCENE_H

// screen shade multiplier for EFFECT_S_DOK_AURA. the level is 1 except when
// scene 43 lowers it to 0.1. a bug in the shipped game makes each draw scale
// the shade left by the previous draw. setting the level back to 1 doesn't
// restore the original shade
extern float scene_43_light_level;

// step the effects of scene_current while it plays, if it has any
void scene_effects_step(void);

#endif
