// each fade multiplies the node's alpha by an interpolated value. the game
// never allocates a fade, so these lists stay empty
#ifndef MODEL_ALPHA_FADE_H
#define MODEL_ALPHA_FADE_H

#define ALPHA_FADES 128

// its value eases from `from` to `to` as left counts down from total to 0
struct AlphaFade {
    unsigned char active; // nonzero while taken from the pool
    unsigned char unk_1; // set to 0. nothing reads it
    unsigned short total; // in frames
    unsigned short left; // in frames
    unsigned short unk_6; // set to 0. nothing reads it
    float from;
    float to;
    AlphaFade *next; // in its node's list
};

extern int alpha_fades_running; // 0 while the world is paused

// free every fade, and set alpha_fades_running
void alpha_fades_reset(void);
// count a frame off every fade, unless alpha_fades_running is 0
void alpha_fades_step(void);
// return *level multiplied by all active fades. finished fades fold into *level
// before release. two consecutive completions can lose the rest of the list and
// send alpha_fades_step beyond the pool
float alpha_fades_apply(AlphaFade **list, float *level);
// scale *level by the value of each fade in the list, then free them all. it
// returns how many it freed
int alpha_fades_release(AlphaFade **list, float *level);

#endif
