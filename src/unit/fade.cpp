#include "effect/effect.h"
#include "game/play.h"
#include "unit/fade.h"
#include "unit/kinds.h"
#include "unit/unit.h"

// limit on inherited fades per step, both per source and in total
#define PASSED_PER_FADE 32
#define PASSED_IN_ALL 64
// marks a cleared channel slot
#define CHANNEL_NONE 0xff
#define FREE_FADE_UNIT -1

struct UnitFadeNode {
    UnitFade *fade;
    UnitFadeNode *next;
};

void unit_fade_step(UnitFade *fade);
int unit_fade_apply(UnitFade *fade, Unit *unit);
void unit_fades_pass_on(void);
int unit_carried_list(unsigned char parent, unsigned char *out, int limit);

// read and write cursor for pending removals
unsigned char *unit_fades_ending_at;

// active list head, or &unit_fades_end
UnitFadeNode *unit_fades_used;

UnitFade unit_fades[UNIT_FADES];

// defer removal until after stepping the active list. parallel arrays hold unit
// indices and channels. UNIT_NONE ends the index list
unsigned char unit_fades_ending[UNIT_FADES];

// same indices as unit_fades
UnitFadeNode unit_fade_nodes[UNIT_FADES];

unsigned char unit_fades_ending_channels[UNIT_FADES];

// active list sentinel
UnitFadeNode unit_fades_end;

// channel cursor paired with unit_fades_ending_at
unsigned char *unit_fades_ending_channel_at;

// slot index or -1
static inline int unit_fade_find(int index, unsigned char channel)
{
    // @hack spelling: count n alongside i instead of returning i
    int n = 0;
    for (unsigned int i = 0; i < UNIT_FADES; i++) {
        if (unit_fades[i].unit == index && unit_fades[i].channel == channel) {
            return n;
        }
        n++;
    }
    return -1;
}

static inline void ending_fades_rewind(void)
{
    unit_fades_ending_at = unit_fades_ending;
    unit_fades_ending_channel_at = unit_fades_ending_channels;
}

void unit_fades_reset(void)
{
    // @hack spelling: advance two pointers instead of indexing both arrays
    UnitFade *fade = unit_fades;
    UnitFadeNode *node = unit_fade_nodes;
    for (int i = 0; i < UNIT_FADES; i++, fade++, node++) {
        fade->unit = FREE_FADE_UNIT;
        fade->mode = UNIT_FADE_FREE;
        fade->steps = 0;
        fade->steps_left = 0;
        fade->channel = 0;
        fade->to = 1.0F;
        fade->from = 1.0F;
        fade->hold = 0;
        fade->passed = 0;
        node->fade = 0;
        node->next = 0;
        unit_fades_ending[i] = UNIT_NONE;
    }
    unit_fades_used = &unit_fades_end;
}

void unit_fades_step(void)
{
    ending_fades_rewind();
    unit_fades_pass_on();
    for (UnitFadeNode *node = unit_fades_used; node != &unit_fades_end;
         node = node->next) {
        unit_fade_step(node->fade);
    }
    ending_fades_rewind();
    // @bug memory: duplicate removals can fill the list. entry 64 overwrites
    // the UNIT_NONE sentinel, so this loop reads and clears unrelated memory as
    // unit and channel pairs. further appends also write past both arrays
    while (*unit_fades_ending_at != UNIT_NONE) {
        if (!world_paused) {
            unit_fade_stop(&units[*unit_fades_ending_at],
                           *unit_fades_ending_channel_at);
        }
        *unit_fades_ending_at++ = UNIT_NONE;
        *unit_fades_ending_channel_at++ = CHANNEL_NONE;
    }
}

// collect descendants in depth-first order. skip the entire branch when a child
// has no fade on this channel
void unit_fades_collect(int parent, unsigned char channel)
{
    for (unsigned char i = 0; i < UNITS; i++) {
        // @hack spelling: guard a do loop instead of using a for loop
        if (units[i].carrier == parent && unit_fades_used != &unit_fades_end) {
            UnitFadeNode *node = unit_fades_used;
            do {
                if (node->fade->unit == i && node->fade->channel == channel) {
                    *unit_fades_ending_at++ = i;
                    *unit_fades_ending_channel_at++ = channel;
                    unit_fades_collect(i, channel);
                    break;
                }
                node = node->next;
            } while (node != &unit_fades_end);
        }
    }
}

void unit_fade_step(UnitFade *fade)
{
    unsigned char index = fade->unit;
    Unit *unit = &units[index];
    if (unit->fresh && fade->steps != fade->steps_left) {
        *unit_fades_ending_at++ = index;
        *unit_fades_ending_channel_at++ = fade->channel;
        return;
    }
    if (unit_fade_apply(fade, unit)) {
        *unit_fades_ending_at++ = index;
        *unit_fades_ending_channel_at++ = fade->channel;
        unit_fades_collect(index, fade->channel);
    } else if (fade->steps_left == 0) {
        // @hack spelling: enqueue in separate branches instead of testing
        // !fade->hold || unit->family == UNIT_NO_FAMILY once
        if (!fade->hold) {
            *unit_fades_ending_at++ = index;
            *unit_fades_ending_channel_at++ = fade->channel;
        } else if (units[fade->unit].family == UNIT_NO_FAMILY) {
            *unit_fades_ending_at++ = index;
            *unit_fades_ending_channel_at++ = fade->channel;
        }
    } else if (!world_paused) {
        fade->steps_left--;
    }
    unit_used_by_effects[index] = 1;
}

// return 1 to end an inherited fade after detachment. otherwise scale alpha and
// return 0
int unit_fade_apply(UnitFade *fade, Unit *unit)
{
    if (fade->passed && unit->carrier == UNIT_NONE) {
        return 1;
    }
    if (fade->mode > UNIT_FADE_FREE && fade->mode <= UNIT_FADE_HOLD) {
        if (fade->steps) {
            unit->alpha =
                ((fade->from - fade->to) * fade->steps_left / fade->steps +
                 fade->to) *
                unit->alpha;
        } else {
            unit->alpha = fade->to * unit->alpha;
        }
    }
    return 0;
}

void unit_fades_pass_on(void)
{
    UnitFade *passed_from[PASSED_IN_ALL];
    unsigned char carried[PASSED_PER_FADE];
    unsigned char passed_to[PASSED_IN_ALL];
    unsigned char count = 0;
    for (UnitFadeNode *node = unit_fades_used; node != &unit_fades_end;
         node = node->next) {
        UnitFade *fade = node->fade;
        unsigned int found =
            unit_carried_list(fade->unit, carried, PASSED_PER_FADE);
        for (unsigned int i = 0; i < found && count < PASSED_IN_ALL; i++) {
            passed_to[count] = carried[i];
            passed_from[count] = fade;
            count++;
        }
    }
    for (unsigned int i = 0; i < count; i++) {
        UnitFade *fade = passed_from[i];
        UnitFade *passed =
            unit_fade_start(&units[passed_to[i]], fade->mode, fade->to,
                            fade->channel, fade->steps_left);
        // @bug memory: if the channel needs a new slot and the pool is full,
        // unit_fade_start returns null and this store dereferences it
        passed->passed = 1;
    }
}

// write up to limit descendant indices in depth-first order. skip children of
// SOBJ_TM_MICHI objects. return the number written
int unit_carried_list(unsigned char parent, unsigned char *out, int limit)
{
    Unit *unit = &units[parent];
    unsigned char *at = out;
    // @hack spelling: switch on family instead of checking for SOBJ_TM_MICHI
    // directly
    switch (unit->family) {
    case UNIT_OBJECT:
        if (unit->kind == SOBJ_TM_MICHI) {
            break;
        }
    default:
        for (unsigned char i = 0; i < UNITS; i++) {
            if (units[i].family != UNIT_NO_FAMILY &&
                units[i].carrier == parent) {
                if (limit <= at - out) {
                    break;
                }
                *at++ = i;
                at += unit_carried_list(i, at, limit - (at - out));
            }
        }
    }
    return at - out;
}

UnitFade *unit_fade_start(Unit *unit, unsigned char mode, float to,
                          unsigned char channel, unsigned short steps)
{
    unsigned char index = unit - units;
    int slot = -1;
    // @hack spelling: track is_new instead of testing slot < 0 after the search
    int is_new = 1;
    for (unsigned int i = 0; i < UNIT_FADES; i++) {
        if (unit_fades[i].unit == index && unit_fades[i].channel == channel) {
            is_new = 0;
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        for (unsigned int i = 0; i < UNIT_FADES; i++) {
            if (unit_fades[i].mode == UNIT_FADE_FREE) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            return 0;
        }
    }
    UnitFade *fade = &unit_fades[slot];
    UnitFadeNode *node = &unit_fade_nodes[slot];
    // @hack spelling: repeat the stores in both branches instead of assigning
    // once from first after the search
    if (is_new) {
        fade->channel = channel;
        fade->mode = mode;
        fade->unit = index;
        fade->steps = steps;
        fade->steps_left = steps;
        fade->to = to;
        fade->from = unit_faded_alpha(unit);
        fade->hold = mode == UNIT_FADE_HOLD;
        fade->passed = 0;
        UnitFadeNode *head = unit_fades_used;
        node->fade = fade;
        unit_fades_used = node;
        // @hack redundant: node->next = head works for both cases
        if (head != &unit_fades_end) {
            node->next = head;
        } else {
            node->next = &unit_fades_end;
        }
        return fade;
    }
    // read the starting alpha before replacing the old fade so its current
    // factor still contributes
    fade->from = unit_faded_alpha(unit);
    fade->mode = mode;
    fade->steps = steps;
    fade->steps_left = steps;
    fade->to = to;
    fade->passed = 0;
    fade->hold = mode == UNIT_FADE_HOLD;
    return fade;
}

void unit_fade_stop_carried(Unit *unit, unsigned char channel)
{
    // @hack type: narrow unit - units to a byte
    int index = (unsigned char)(unit - units);
    ending_fades_rewind();
    // @hack spelling: guard a do loop instead of using a for loop
    if (unit_fades_used != &unit_fades_end) {
        UnitFadeNode *node = unit_fades_used;
        do {
            UnitFade *fade = node->fade;
            if (fade->unit == index && fade->channel == channel) {
                *unit_fades_ending_at++ = fade->unit;
                *unit_fades_ending_channel_at++ = fade->channel;
                unit_fades_collect(index, channel);
            }
            node = node->next;
        } while (node != &unit_fades_end);
    }
    ending_fades_rewind();
    while (*unit_fades_ending_at != UNIT_NONE) {
        unit_fade_stop(&units[*unit_fades_ending_at],
                       *unit_fades_ending_channel_at);
        *unit_fades_ending_at++ = UNIT_NONE;
        *unit_fades_ending_channel_at++ = CHANNEL_NONE;
    }
}

void unit_fade_stop(Unit *unit, unsigned char channel)
{
    int index = unit - units;
    int slot = unit_fade_find(index, channel);
    if (slot < 0) {
        return;
    }
    UnitFadeNode *node = &unit_fade_nodes[slot];
    unit_fades[slot].mode = UNIT_FADE_FREE;
    unit_fades[slot].unit = FREE_FADE_UNIT;
    unit_fades[slot].channel = 0;
    unit_fades[slot].steps_left = 0;
    unit_fades[slot].steps = 0;
    // @hack spelling: handle single-node removal separately instead of walking
    // pointers to links
    UnitFadeNode *at = unit_fades_used;
    if (at == &unit_fades_end) {
        return;
    }
    if (at->next != &unit_fades_end) {
        UnitFadeNode *previous = 0;
        while (at != node) {
            previous = at;
            if (at->next == &unit_fades_end) {
                break;
            }
            at = at->next;
        }
        if (previous) {
            previous->next = at->next;
        } else {
            unit_fades_used = at->next;
        }
    } else if (at == node) {
        at->fade = 0;
        at->next = 0;
        unit_fades_used = &unit_fades_end;
    }
}

int unit_fade_steps_left(Unit *unit, unsigned char channel)
{
    int index = unit - units;
    // @hack spelling: count n alongside i instead of using i
    int n = 0;
    for (unsigned int i = 0; i < UNIT_FADES; i++) {
        if (unit_fades[i].unit == index && unit_fades[i].channel == channel) {
            return unit_fades[n].steps_left;
        }
        n++;
    }
    return 0;
}

float unit_faded_alpha(Unit *unit)
{
    int index = unit - units;
    float alpha = unit->alpha;
    // @hack spelling: guard a do loop instead of using a for loop
    if (unit_fades_used != &unit_fades_end) {
        UnitFadeNode *node = unit_fades_used;
        do {
            UnitFade *fade = node->fade;
            if (fade->unit == index) {
                float factor = 1.0F;
                if (fade->mode > UNIT_FADE_FREE &&
                    fade->mode <= UNIT_FADE_HOLD) {
                    if (fade->steps) {
                        factor = (fade->from - fade->to) * fade->steps_left /
                                     fade->steps +
                                 fade->to;
                    } else {
                        factor = fade->to;
                    }
                }
                alpha = factor * alpha;
            }
            node = node->next;
        } while (node != &unit_fades_end);
    }
    return alpha;
}

void unit_fades_stop_all(unsigned char index)
{
    ending_fades_rewind();
    // @hack spelling: guard a do loop instead of using a for loop
    if (unit_fades_used != &unit_fades_end) {
        UnitFadeNode *node = unit_fades_used;
        do {
            UnitFade *fade = node->fade;
            if (fade->unit == index) {
                *unit_fades_ending_at++ = fade->unit;
                *unit_fades_ending_channel_at++ = fade->channel;
                unit_fades_collect(index, fade->channel);
            }
            node = node->next;
        } while (node != &unit_fades_end);
    }
    ending_fades_rewind();
    while (*unit_fades_ending_at != UNIT_NONE) {
        unit_fade_stop(&units[*unit_fades_ending_at],
                       *unit_fades_ending_channel_at);
        *unit_fades_ending_at++ = UNIT_NONE;
        *unit_fades_ending_channel_at++ = CHANNEL_NONE;
    }
}
