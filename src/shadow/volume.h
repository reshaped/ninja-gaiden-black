// the stencil darkens pixels inside the unit's shadow volumes
#ifndef SHADOW_VOLUME_H
#define SHADOW_VOLUME_H

struct ModelNode;
struct Unit;

// shadow opacity, from 0 (clear) to 1 (black)
extern float shadow_volume_darkness;
#define SHADOW_VOLUME_DARKNESS_RESET 0.19F
// 0.08 times shadow_load_level above level 2. lower levels keep the last scale
extern float player_volume_darkness_scale;
// enabled above shadow load level 0
extern int player_shadow_volumes_on;

// scale the next volumes by the unit's alpha. a unit that casts no shadow
// leaves the previous light in place
void shadow_volume_light_set(struct Unit *unit);
// use the last shadow light. skip characters inside shadow boxes, the player
// when volumes are off, and all nodes until the first light is set. queueing
// clears node->states and shares the alpha field with volume_darkness
void shadow_volume_queue(struct Unit *unit, struct ModelNode *node, int parent);
// shadow_step brackets the volumes with these stencil passes
void shadow_volume_passes_queue(void);

#endif
