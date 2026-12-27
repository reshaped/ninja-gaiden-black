// the scripted sprites: the scripts, their interpreter and a sprite's draw

#include <d3d8types.h>
#include "math/scalar.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/quad.h"
#include "ui/sprite.h"
#include "ui/sprite_script.h"
#include "ui/script/values.inc"

extern const SpriteCommand sprite_script_00[10] = {
#include "ui/script/sprite_script_00.inc"
};

extern const SpriteCommand sprite_script_01[9] = {
#include "ui/script/sprite_script_01.inc"
};

extern const SpriteCommand sprite_script_02[7] = {
#include "ui/script/sprite_script_02.inc"
};

extern const SpriteCommand sprite_script_03[9] = {
#include "ui/script/sprite_script_03.inc"
};

extern const SpriteCommand sprite_script_04[10] = {
#include "ui/script/sprite_script_04.inc"
};

extern const SpriteCommand sprite_script_05[11] = {
#include "ui/script/sprite_script_05.inc"
};

extern const SpriteCommand sprite_script_06[10] = {
#include "ui/script/sprite_script_06.inc"
};

extern const SpriteCommand sprite_script_07[9] = {
#include "ui/script/sprite_script_07.inc"
};

extern const SpriteCommand sprite_script_08[11] = {
#include "ui/script/sprite_script_08.inc"
};

extern const SpriteCommand sprite_script_09[9] = {
#include "ui/script/sprite_script_09.inc"
};

extern const SpriteCommand sprite_script_10[11] = {
#include "ui/script/sprite_script_10.inc"
};

extern const SpriteCommand sprite_script_11[9] = {
#include "ui/script/sprite_script_11.inc"
};

extern const SpriteCommand sprite_script_12[6] = {
#include "ui/script/sprite_script_12.inc"
};

extern const SpriteCommand sprite_script_13[11] = {
#include "ui/script/sprite_script_13.inc"
};

extern const SpriteCommand sprite_script_14[6] = {
#include "ui/script/sprite_script_14.inc"
};

extern const SpriteCommand sprite_script_15[6] = {
#include "ui/script/sprite_script_15.inc"
};

extern const SpriteCommand sprite_script_16[10] = {
#include "ui/script/sprite_script_16.inc"
};

extern const SpriteCommand sprite_script_17[10] = {
#include "ui/script/sprite_script_17.inc"
};

extern const SpriteCommand sprite_script_18[9] = {
#include "ui/script/sprite_script_18.inc"
};

extern const SpriteCommand sprite_script_19[9] = {
#include "ui/script/sprite_script_19.inc"
};

extern const SpriteCommand sprite_script_20[11] = {
#include "ui/script/sprite_script_20.inc"
};

extern const SpriteCommand sprite_script_21[11] = {
#include "ui/script/sprite_script_21.inc"
};

extern const SpriteCommand sprite_script_22[11] = {
#include "ui/script/sprite_script_22.inc"
};

extern const SpriteCommand sprite_script_23[11] = {
#include "ui/script/sprite_script_23.inc"
};

extern const SpriteCommand sprite_script_24[11] = {
#include "ui/script/sprite_script_24.inc"
};

extern const SpriteCommand sprite_script_25[12] = {
#include "ui/script/sprite_script_25.inc"
};

extern const SpriteCommand sprite_script_26[12] = {
#include "ui/script/sprite_script_26.inc"
};

extern const SpriteCommand sprite_script_27[13] = {
#include "ui/script/sprite_script_27.inc"
};

extern const SpriteCommand sprite_script_28[11] = {
#include "ui/script/sprite_script_28.inc"
};

extern const SpriteCommand sprite_script_29[11] = {
#include "ui/script/sprite_script_29.inc"
};

extern const SpriteCommand sprite_script_30[11] = {
#include "ui/script/sprite_script_30.inc"
};

extern const SpriteCommand sprite_script_31[6] = {
#include "ui/script/sprite_script_31.inc"
};

extern const SpriteCommand sprite_script_32[9] = {
#include "ui/script/sprite_script_32.inc"
};

extern const SpriteCommand sprite_script_33[6] = {
#include "ui/script/sprite_script_33.inc"
};

extern const SpriteCommand sprite_script_34[12] = {
#include "ui/script/sprite_script_34.inc"
};

extern const SpriteCommand sprite_script_35[6] = {
#include "ui/script/sprite_script_35.inc"
};

extern const SpriteCommand sprite_script_36[11] = {
#include "ui/script/sprite_script_36.inc"
};

extern const SpriteCommand sprite_script_37[11] = {
#include "ui/script/sprite_script_37.inc"
};

extern const SpriteCommand sprite_script_38[6] = {
#include "ui/script/sprite_script_38.inc"
};

extern const SpriteCommand sprite_script_39[6] = {
#include "ui/script/sprite_script_39.inc"
};

extern const SpriteCommand sprite_script_40[6] = {
#include "ui/script/sprite_script_40.inc"
};

extern const SpriteCommand sprite_script_41[11] = {
#include "ui/script/sprite_script_41.inc"
};

extern const SpriteCommand sprite_script_42[11] = {
#include "ui/script/sprite_script_42.inc"
};

extern const SpriteCommand sprite_script_43[6] = {
#include "ui/script/sprite_script_43.inc"
};

extern const SpriteCommand sprite_script_44[11] = {
#include "ui/script/sprite_script_44.inc"
};

extern const SpriteCommand sprite_script_45[11] = {
#include "ui/script/sprite_script_45.inc"
};

extern const SpriteCommand sprite_script_46[6] = {
#include "ui/script/sprite_script_46.inc"
};

extern const SpriteCommand sprite_script_47[11] = {
#include "ui/script/sprite_script_47.inc"
};

extern const SpriteCommand sprite_script_48[9] = {
#include "ui/script/sprite_script_48.inc"
};

extern const SpriteCommand sprite_script_49[11] = {
#include "ui/script/sprite_script_49.inc"
};

extern const SpriteCommand sprite_script_50[6] = {
#include "ui/script/sprite_script_50.inc"
};

extern const SpriteCommand sprite_script_51[11] = {
#include "ui/script/sprite_script_51.inc"
};

extern const SpriteCommand *const sprite_scripts[SPRITE_SCRIPTS] = {
#include "ui/script/sprite_scripts.inc"
};

extern const float unread_3ec060 = UNREAD_FLOAT;

struct ScriptedSprite scripted_sprites[SCRIPTED_SPRITES];

#define OPERAND_FLOAT(operand) ((operand) * (1.0F / 65536.0F))

void scripted_sprite_step(ScriptedSprite *sprite)
{
    while (sprite->wait <= 0 && sprite->running) {
        const SpriteCommand *command = sprite->next;
        switch (command->op) {
        case SPRITE_OP_END:
            sprite->running = 0;
            break;
        case SPRITE_OP_WAIT:
            sprite->wait = command->a;
            break;
        case SPRITE_OP_IMAGE:
            sprite->image = command->a;
            break;
        case SPRITE_OP_PLACE:
            sprite->x = OPERAND_FLOAT(command->a);
            sprite->y = OPERAND_FLOAT(command->b);
            break;
        case SPRITE_OP_SPEED:
            sprite->dx = OPERAND_FLOAT(command->a);
            sprite->dy = OPERAND_FLOAT(command->b);
            break;
        case SPRITE_OP_ALPHA:
            sprite->alpha = OPERAND_FLOAT(command->a);
            sprite->alpha_from = sprite->alpha;
            sprite->alpha_to = sprite->alpha;
            sprite->fade_step = 0;
            sprite->fade_steps = 0;
            break;
        case SPRITE_OP_SCALE:
            sprite->scale = OPERAND_FLOAT(command->a);
            break;
        case SPRITE_OP_SCALE_RATE:
            sprite->scale_rate = OPERAND_FLOAT(command->a);
            break;
        case SPRITE_OP_FADE:
            // @hack spelling: set fade_step first and alpha_from last, out of
            // field order
            sprite->fade_step = 0;
            sprite->alpha_to = OPERAND_FLOAT(command->a);
            sprite->fade_steps = command->b;
            sprite->alpha_from = sprite->alpha;
            break;
        case SPRITE_OP_START:
            scripted_sprite_start(command->a);
            break;
        case SPRITE_OP_ORDER:
            sprite->order = command->a;
            break;
        default:
            sprite->running = 0;
            break;
        }
        sprite->next++;
    }
    sprite->x += sprite->dx;
    sprite->y += sprite->dy;
    sprite->scale += sprite->scale_rate;
    if (sprite->fade_step < sprite->fade_steps) {
        float from = sprite->alpha_from;
        float to = sprite->alpha_to;
        const float &fraction = (float)sprite->fade_step / sprite->fade_steps;
        sprite->alpha = lerp(from, to, fraction);
        sprite->fade_step++;
    } else if (sprite->fade_step == sprite->fade_steps) {
        sprite->alpha = sprite->alpha_to;
    }
    if (sprite->wait > 0) {
        sprite->wait--;
    }
}

void __stdcall scripted_sprite_draw(ScriptedSprite *sprite, float level)
{
    float alpha = sprite->alpha * level;
    if (alpha <= 0.0F) {
        return;
    }
    // @hack spelling: anchor, scale_y and scale_x go in last, against
    // field order
    SubpixelSprite drawn;
    drawn.image = sprite->image;
    drawn.x = sprite->x;
    drawn.y = sprite->y;
    drawn.order = sprite->order + SCRIPTED_SPRITE_ORDER;
    drawn.flip_x = SPRITE_UNFLIPPED;
    drawn.flip_y = SPRITE_UNFLIPPED;
    drawn.blend = QUAD_BLEND_ALPHA;
    drawn.shade = 1.0F;
    drawn.alpha = alpha;
    drawn.angle = 0.0F;
    drawn.color = OPAQUE_WHITE;
    drawn.anchor = ANCHOR(ANCHOR_MIDDLE, ANCHOR_MIDDLE);
    drawn.scale_y = sprite->scale;
    drawn.scale_x = sprite->scale *
                    ((present_parameters.Flags & D3DPRESENTFLAG_WIDESCREEN)
                         ? WIDE_BUFFER_WIDTH_SCALE
                         : 1.0F) *
                    SCRIPTED_SPRITE_WIDTH_SCALE;
    subpixel_sprite_queue(&drawn);
}

void scripted_sprites_reset(void)
{
    for (int i = 0; i < SCRIPTED_SPRITES; i++) {
        ScriptedSprite *sprite = &scripted_sprites[i];
        sprite->running = 0;
        sprite->next = 0;
        sprite->wait = 0;
        sprite->x = 0.0F;
        sprite->y = 0.0F;
        sprite->alpha = 1.0F;
        sprite->scale = 1.0F;
        sprite->scale_rate = 0.0F;
        sprite->alpha_from = 1.0F;
        sprite->alpha_to = 1.0F;
        sprite->fade_step = 0;
        sprite->fade_steps = 0;
        sprite->order = 0;
    }
}

void scripted_sprite_start(int index)
{
    for (int i = 0; i < SCRIPTED_SPRITES; i++) {
        if (!scripted_sprites[i].running) {
            ScriptedSprite *sprite = &scripted_sprites[i];
            sprite->running = 1;
            sprite->next = sprite_scripts[index];
            sprite->wait = 0;
            sprite->x = 0.0F;
            sprite->y = 0.0F;
            sprite->dx = 0.0F;
            sprite->dy = 0.0F;
            sprite->alpha = 1.0F;
            sprite->scale = 1.0F;
            sprite->scale_rate = 0.0F;
            sprite->alpha_from = 1.0F;
            sprite->alpha_to = 1.0F;
            sprite->fade_step = 0;
            sprite->fade_steps = 0;
            sprite->order = 0;
            return;
        }
    }
}
