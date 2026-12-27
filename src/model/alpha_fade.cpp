#include "model/alpha_fade.h"
#include "model/alpha_fade/values.inc"

int alpha_fades_running = ALPHA_FADES_RUNNING_INITIAL;

AlphaFade alpha_fades[ALPHA_FADES];

int alpha_fade_count = 0;

// free the fade. alpha_fade_count is the caller's to lower
static inline void alpha_fade_free(AlphaFade *fade)
{
    fade->active = 0;
    fade->unk_1 = 0;
    fade->left = 0;
    fade->unk_6 = 0;
    fade->next = 0;
}

static inline float alpha_fade_value(const AlphaFade *fade)
{
    if (fade->left == 0) {
        return fade->to;
    }
    if (fade->left > fade->total) {
        return fade->from;
    }
    return (fade->from - fade->to) * fade->left / fade->total + fade->to;
}

void alpha_fades_reset(void)
{
    alpha_fade_count = 0;
    alpha_fades_running = 1;
    AlphaFade *fade = alpha_fades;
    for (int i = 0; i < ALPHA_FADES; i++, fade++) {
        alpha_fade_free(fade);
    }
}

void alpha_fades_step(void)
{
    if (!alpha_fades_running) {
        return;
    }
    int ahead = alpha_fade_count;
    // @hack redundant: the loop already tests the count
    if (!alpha_fade_count) {
        return;
    }
    for (AlphaFade *fade = alpha_fades; ahead; fade++) {
        if (fade->active) {
            if (fade->left) {
                fade->left--;
            }
            ahead--;
        }
    }
}

float alpha_fades_apply(AlphaFade **list, float *level)
{
    float result = *level;
    AlphaFade *previous = 0;
    AlphaFade *next = *list;
    while (next) {
        AlphaFade *fade = next;
        next = fade->next;
        float value = alpha_fade_value(fade);
        result *= value;
        if (!fade->active || fade->left == 0) {
            *level *= value;
            if (previous) {
                previous->next = fade->next;
            } else {
                *list = next;
            }
            alpha_fade_free(fade);
            alpha_fade_count--;
        }
        // @bug logic: previous can still point to a freed fade. every second
        // expired fade then stays linked for a second release. an even run
        // loses the rest of the list. alpha_fade_count can fall below zero and
        // send alpha_fades_step past the pool
        previous = fade;
    }
    return result;
}

int alpha_fades_release(AlphaFade **list, float *level)
{
    int count = 0;
    AlphaFade *next = *list;
    while (next) {
        AlphaFade *fade = next;
        next = fade->next;
        *level *= alpha_fade_value(fade);
        count++;
        alpha_fade_free(fade);
    }
    alpha_fade_count -= count;
    *list = 0;
    return count;
}
