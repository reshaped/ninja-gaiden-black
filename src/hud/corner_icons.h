// the corner icons: five pictures made to fade in, hold and fade out at the
// screen's top right. nothing starts one, so none is ever drawn
#ifndef HUD_CORNER_ICONS_H
#define HUD_CORNER_ICONS_H

// clear the icons
void corner_icons_reset(void);
// draw the icons, first advancing them by a step unless the world is paused
void corner_icons_draw(void);

#endif
