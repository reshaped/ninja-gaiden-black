// the linker places these C common symbols after the other zeroed data

#include "input/pad.h"

struct Pad pads[PADS];

// @hack type: only one of the two bytes is needed
unsigned char player_pads[2];
