// scenes can disable push, settle and strike independently for each unit
#ifndef CONTACT_TASK_H
#define CONTACT_TASK_H
#include "math/vector.h"
#include "unit/unit.h"

#define CONTACT_TASK 9 // contact_task's index in tasks

// new units inherit unit_contact_off during scenes. outside scenes all bits are
// clear. defeated characters skip push and strike. non-solid characters skip
// push and settle, but not the ground check that ends settle
#define CONTACT_OFF_PUSH 0x1
#define CONTACT_OFF_SETTLE 0x2
#define CONTACT_OFF_STRIKE 0x4
extern unsigned char contact_off[UNITS];

// positions and displacement during separation and settling
struct ContactShift {
    Vector pushed;
    Vector settled;
    Vector unk_20; // always (0, 0, 0, 1), unread
    Vector after_push; // position after separation
    Vector start; // initial position
};
extern ContactShift contact_shifts[UNITS];

// reset once, then run all three passes every step. a movable item with a lower
// index than its carrier misses the carrier's settle movement
void contact_task(void);
// reset stage collision and contact history. units 5 and up still need
// mark_trail_clear
void contact_task_reset(void);
// clear contacts, enable all passes and discard pending scene switches.
// re-enable stage collision next step. units 5 and up still need
// mark_trail_clear
void contact_clear(void);

#define CONTACT_SWITCHES 64
#define CONTACT_SWITCH_UNSET 0xff
// queue a change for the next step of a scene. zero disables the pass and
// CONTACT_SWITCH_UNSET leaves it alone. ignore requests outside scenes or when
// the queue is full
void contact_switch_set_push(unsigned char family, unsigned short kind,
                             unsigned char number, unsigned char value);
void contact_switch_set_settle(unsigned char family, unsigned short kind,
                               unsigned char number, unsigned char value);
void contact_switch_set_strike(unsigned char family, unsigned short kind,
                               unsigned char number, unsigned char value);

#endif
