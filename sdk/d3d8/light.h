// each enabled light occupies a hardware slot
#ifndef D3D8_LIGHT_H
#define D3D8_LIGHT_H
#include <d3d8types.h>

// a light, with the terms the chip is sent for it
typedef struct LightEntry {
    D3DLIGHT8 light;
    // LIGHT_SET once the light is set. 0x2 and 0x4 are set in it too, and
    // nothing reads them
    unsigned int flags;
    // negated unit direction, unused for point lights
    D3DVECTOR direction;
    // for a spot light. falloff_third is falloff_first + 1 - falloff_second
    float falloff_first;
    float falloff_second;
    float falloff_third;
    // the spotlight cone uses cos(angle from axis) * cone_scale + cone_offset.
    // the result is zero at the outer angle and one at the inner angle
    float cone_scale;
    float cone_offset;
    unsigned int slot; // LIGHT_NO_SLOT while the light is off
} LightEntry;

#define LIGHT_SET 0x1

#define LIGHT_SLOTS 8
#define LIGHT_NO_SLOT 0xffffffff

#endif
