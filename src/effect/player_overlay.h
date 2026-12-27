// the screen overlay that shows as the player spends a charge
#ifndef EFFECT_PLAYER_OVERLAY_H
#define EFFECT_PLAYER_OVERLAY_H

// accumulate up to 240 steps of charge across both charge moves. switching from
// CHARGE_SLOT to RELEASE_SLOT spends at least 60 steps of stored charge and
// starts an overlay. longer charges increase zoom and alpha. unspent charge
// carries over. the fade starts after six steps outside the charge and release
// branches
//
// SCREEN_CAPTURED still consumes the charge. any existing overlay receives the
// zoom and fade instead
void player_overlay_step(void);

#endif
