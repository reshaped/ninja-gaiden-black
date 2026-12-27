#ifndef ITEM_SCRIPT_TURN_H
#define ITEM_SCRIPT_TURN_H
#include "item/script/script.h"

// apply angles in y, x, z order. ITEM_COMMAND_TURN_PART requires explicit
// angles. TURN, SPIN and ORIENT_PART also accept ITEM_DEGREES_RANDOM
struct ItemAnglesCommand {
    unsigned short code;
    char pad_2[2];
    float x;
    float y;
    float z;
};

// ITEM_COMMAND_REVERSE_TURN_RATES
struct ItemTurnReverseCommand {
    unsigned short code;
    unsigned short skip; // nonzero to do nothing
    float scale;
};

// ITEM_COMMAND_SPIN_FIRST_PART and ITEM_COMMAND_SPIN_PART
struct ItemPartSpinCommand {
    unsigned short code;
    unsigned short part; // for ITEM_COMMAND_SPIN_PART alone
};

// spin angles and rates use y, x, z order
struct ItemPartSpinSetCommand {
    unsigned short code;
    char pad_2[2];
    float degrees[3]; // angles at or above 360 stay unchanged
    float rates[3];
    float degrees_most;
    float degrees_least;
};

// rotate the item and replace its stored angles
void item_command_turn(struct ItemAnglesCommand **at);
// rotate the item and add the angles to its stored rotation
void item_command_spin(struct ItemAnglesCommand **at);
// apply the angular rates once and update the stored angles
void item_command_apply_turn_rates(struct ItemBareCommand **at);
// reverse the angular rates and multiply by scale
void item_command_reverse_turn_rates(struct ItemTurnReverseCommand **at);

// part commands update the pose in ItemState.parts before copying it to the
// unit

// orient part 0 using the command angles
void item_command_orient_part(struct ItemAnglesCommand **at);
// rotate the first visible part, falling back to part 0
void item_command_turn_part(struct ItemAnglesCommand **at);
// align the item with velocity and normalize velocity in place
void item_command_face_velocity(struct ItemBareCommand **at);
// rotate part 0 by part_degrees, then add part_rates to part_degrees
void item_command_spin_first_part(struct ItemPartSpinCommand **at);
// set spin angles, rates and limits from the command
void item_command_set_part_spin(struct ItemPartSpinSetCommand **at);
// apply the same spin to the selected part
void item_command_spin_part(struct ItemPartSpinCommand **at);

#endif
