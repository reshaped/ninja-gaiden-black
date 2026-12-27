// the draw of every running scripted sprite

#include "ui/sprite_script.h"

// @hack link: this file builds with /Ob1 rather than just the directory
// options. the flag keeps scripted_sprites_draw out of line in
// title_screen_scripts_step_draw, its one caller
void scripted_sprites_draw(float level)
{
    for (int i = 0; i < SCRIPTED_SPRITES; i++) {
        ScriptedSprite *sprite = &scripted_sprites[i];
        if (sprite->running) {
            scripted_sprite_draw(sprite, level);
        }
    }
}
