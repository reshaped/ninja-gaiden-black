// scripted sprites: eight sprites, each moved by a script of commands. the
// title screen runs them
#ifndef UI_SPRITE_SCRIPT_H
#define UI_SPRITE_SCRIPT_H

#define SCRIPTED_SPRITES 8
#define SPRITE_SCRIPTS 52

// SpriteCommand operands a and b depend on the opcode. positions, speeds, alpha
// and scale use 16 fractional bits
enum SpriteOp {
    SPRITE_OP_END, // end the script
    SPRITE_OP_WAIT, // wait for the number of steps in a
    SPRITE_OP_IMAGE, // set the image to a
    SPRITE_OP_PLACE, // set the place to (a, b)
    SPRITE_OP_SPEED, // move by (a, b) each step
    SPRITE_OP_ALPHA, // set the alpha to a, which ends a fade
    SPRITE_OP_SCALE, // set the scale to a
    SPRITE_OP_SCALE_RATE, // add a to the scale each step
    SPRITE_OP_FADE, // fade the alpha to a over b steps
    SPRITE_OP_START, // start script a in another sprite
    SPRITE_OP_ORDER // set the order to a
};

struct SpriteCommand {
    int op; // a SpriteOp
    int a;
    int b;
    int unk_c; // nothing reads it
};

#define SCRIPTED_SPRITE_ORDER 0x1cc
// multiplies every scripted sprite's width as it is drawn
#define SCRIPTED_SPRITE_WIDTH_SCALE (10.0F / 9.0F)

struct ScriptedSprite {
    unsigned char running;
    const struct SpriteCommand *next; // the command it runs next
    int wait; // the steps left of a SPRITE_OP_WAIT
    int image;
    float x;
    float y;
    float dx; // added to x each step
    float dy;
    float alpha;
    // the alphas a fade runs from and to, over fade_steps
    float alpha_from;
    float alpha_to;
    float scale; // scales its width and its height alike
    float scale_rate; // added to scale each step
    int fade_step; // the steps the fade has run
    int fade_steps;
    unsigned short order; // added to SCRIPTED_SPRITE_ORDER
};

extern struct ScriptedSprite scripted_sprites[SCRIPTED_SPRITES];

// stop every sprite
void scripted_sprites_reset(void);
// start script index in a sprite that isn't running, at (0, 0), still, opaque
// and at a scale of 1. it keeps the image it last had until the script sets
// one. nothing starts while all eight run. index is below SPRITE_SCRIPTS,
// unchecked
void scripted_sprite_start(int index);
// run a running sprite's commands up to a wait, then move, scale and fade it
void scripted_sprite_step(struct ScriptedSprite *sprite);
// queue sprite, centred on its place, at its alpha times level. at 0 or less it
// queues nothing
void __stdcall scripted_sprite_draw(struct ScriptedSprite *sprite, float level);
// draw every running sprite
void scripted_sprites_draw(float level);

#endif
