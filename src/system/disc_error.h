#ifndef SYSTEM_DISC_ERROR_H
#define SYSTEM_DISC_ERROR_H

struct D3DResource;
struct D3DTexture;

// a negative language value defers to console region. Japan selects Japanese
// and all other regions select English. after initialization only
// LANGUAGE_JAPANESE selects Japanese
extern int disc_error_language;
// null until disc_error_load copies the image and registers its texture
extern void *disc_error_memory;
extern D3DTexture *disc_error_texture;
extern D3DResource *disc_error_palette; // unused

// load the message and clear any screen effects. return 0 on success, 1 for an
// invalid XPR or missing texture
int disc_error_load(void);
// draw the message and return 1 to keep frames_run going
int disc_error_draw(int frame);
// display the disc error indefinitely. never returns
void disc_error_show(void);

#endif
