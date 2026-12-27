// each channel contributes one factor to a unit's alpha. factors multiply and
// pass to attached units unless the carrier is SOBJ_TM_MICHI
#ifndef UNIT_FADE_H
#define UNIT_FADE_H

struct Unit;

#define UNIT_FADES 64

// channels identify the source of a fade
#define UNIT_FADE_SCRIPT 0x08 // item script
#define UNIT_FADE_ROUTINE 0x0d
#define UNIT_FADE_SKINNED 0x0e // EFFECT_SKINNED_PASS
// fade units blocking the camera's view
#define UNIT_FADE_CAMERA 0x10

#define UNIT_FADE_FREE 0
#define UNIT_FADE_ONCE 1 // release after the last step
// hold the final factor until the unit leaves play
#define UNIT_FADE_HOLD 2

// interpolate linearly from the initial to the final factor. with zero steps
// the final factor applies immediately
struct UnitFade {
    signed char unit; // the unit's index, -1 for a free fade
    unsigned char mode; // a UNIT_FADE_ mode
    unsigned char channel;
    unsigned char hold; // 1 for UNIT_FADE_HOLD
    unsigned short steps_left;
    unsigned short steps;
    float from;
    float to;
    // inherited fades end when the unit detaches
    int passed;
};

// free every fade
void unit_fades_reset(void);
// propagate fades, multiply each unit's alpha and advance one step. pausing
// freezes timers and prevents expiry. new units discard fades already in
// progress at the same index. propagation can write through null if the pool is
// full
void unit_fades_step(void);
// replace this channel's fade, starting from the current alpha. use
// UNIT_FADE_ONCE or UNIT_FADE_HOLD. return null if no slot is available
UnitFade *unit_fade_start(Unit *unit, unsigned char mode, float to,
                          unsigned char channel, unsigned short steps);
// stop the fade on this channel if present
void unit_fade_stop(Unit *unit, unsigned char channel);
// stop the fade on the unit and its descendants. skip entire branches rooted at
// a unit with no fade on this channel
void unit_fade_stop_carried(Unit *unit, unsigned char channel);
// stop inherited fades too, across all channels active on this unit
void unit_fades_stop_all(unsigned char index);
// remaining steps on this channel, or 0 if absent
int unit_fade_steps_left(Unit *unit, unsigned char channel);
// multiply the current alpha by all fade factors. calling this after
// unit_fades_step applies them twice until the next alpha reset
float unit_faded_alpha(Unit *unit);

#endif
