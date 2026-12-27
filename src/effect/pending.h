// queue of delayed effects for units
#ifndef EFFECT_PENDING_H
#define EFFECT_PENDING_H

struct Unit;

#define PENDING_EFFECTS 50

struct PendingEffect {
    Unit *unit;
    void *data; // original pointer passed to pending_effect_add
    int words[2]; // a copy of the two ints at data
    int used; // 1 while queued
    unsigned short kind;
    unsigned short on; // nothing reads it
    unsigned short delay; // in steps
    unsigned short waited; // steps since the request was queued
};

extern PendingEffect pending_effects[PENDING_EFFECTS];

// steps until the next EFFECT_HEAVY_HIT. callers reset this to HEAVY_HIT_WAIT
extern int heavy_hit_wait;
#define HEAVY_HIT_WAIT 30

// run the effect after delay + 1 calls to pending_effects_run. return false
// if the queue is full
//
// non-null data copies two ints into the slot. surface sprays, splashes, Furau
// ice and UFO effects read those words. null data leaves the previous words
// intact. velocity-aligned effects and parries read the original Unit pointer
// when the request runs
bool pending_effect_add(unsigned char kind, Unit *unit, unsigned char on,
                        int delay, void *data);
// advance the queue one step. free every slot that comes due, even if its
// kind has no handler
void pending_effects_run(void);

#endif
