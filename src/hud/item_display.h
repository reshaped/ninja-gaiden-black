// top-right display for the projectile in the player's second slot
#ifndef HUD_ITEM_DISPLAY_H
#define HUD_ITEM_DISPLAY_H

void item_display_reset(void);
// entering water fades the icon out. leaving water fades it back in.
// ACTION_STEER_EARLY skips both transitions, but reaching the ground
// always starts a fade in if the icon is hidden or fading out
void item_display_step(void);
// show ITEM_EX_SYURI, ITEM_SMOKEBOM or the first ammo type on a bow's list.
// hide fixed counts. for INVENTORY_LIST_SLOT_1, show a count only when the
// displayed item uses stock
void item_display_draw(void);

#endif
