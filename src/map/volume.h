// volumes are oriented boxes in world coordinates
#ifndef MAP_VOLUME_H
#define MAP_VOLUME_H
#include "math/matrix.h"
#include "math/vector.h"

#define VOLUMES 128

// volume kinds stored in the map file
#define VOLUME_PLAIN 0
#define VOLUME_WATER 1
#define VOLUME_SPLASH 2 // water to point_in_water, but not to every test
#define VOLUME_CAMERA_FLOOR 3 // only the camera tests for it
#define VOLUME_ITEM_SCRIPT 4 // only the item scripts look for it
#define VOLUME_KINDS 5 // a volume of this kind or above holds no point
#define VOLUME_FREE 0xff // ends the volumes

#define VOLUME_NONE 0xff // the volume of a unit or a point that is in none

// each MAP_SECTION_VOLUMES command and operand takes one word.
// VOLUME_COMMAND_NEXT takes three floats each for position, size and rotation
// about x, y and z in degrees
#define VOLUME_COMMAND_NEXT 0x83000001
#define VOLUME_COMMAND_KIND 0x83000002 // kind of the newest volume
// two operands: a chapter, and the last volume's kind in that chapter
#define VOLUME_COMMAND_CHAPTER_KIND 0x83000003
#define VOLUME_COMMAND_END 0x83000004

// subtract position from the world point and apply inverse. the volume includes
// local coordinates from 0 through size on each axis
struct Volume {
    union {
        // the turns about y, x and z by angles, in the current frame
        Matrix rotation;
        // rotation's first three rows, the volume's axes
        struct {
            Vector axes[3];
            char pad_30[0x10];
        };
    };
    Matrix inverse; // rotation's inverse
    Vector position; // in the world
    Vector size;
    Vector angles; // in degrees, in the map
    Vector up; // the volume's y axis in the world
    unsigned char kind; // a VOLUME_ kind
};

// the map's volumes come first, then one of VOLUME_FREE
extern Volume volumes[VOLUMES];

// fill volumes from the map file's MAP_SECTION_VOLUMES, in the current frame.
// they must be free, as map_space_reset leaves them. commands must not be
// null
void volumes_load(const unsigned int *commands);
// return the first volume kind containing point, or VOLUME_PLAIN with all
// outputs unchanged if no volume contains it. up receives the volume's up axis.
// x, y and z give the vectors from point to the far faces along the local axes,
// so y reaches the top. all outputs are optional
unsigned char volumes_kind_at(const float *point, Vector *up, Vector *x,
                              Vector *y, Vector *z);
inline unsigned char volumes_kind_at_up_y(const float *point, Vector *up,
                                          Vector *y)
{
    return volumes_kind_at(point, up, 0, y, 0);
}
// whether point lies in VOLUME_WATER or VOLUME_SPLASH
//
// @hack redundant: the second test calls volumes_kind_at again. a local could
// keep one result for both tests
//
// @hack type: point_in_water returns int for an answer that fits bool
inline int point_in_water(const float *point)
{
    return volumes_kind_at(point, 0, 0, 0, 0) == VOLUME_WATER ||
           volumes_kind_at(point, 0, 0, 0, 0) == VOLUME_SPLASH;
}
// volumes_kind_at, with no vector set
unsigned char volume_kind(const float *point);
// return true when exactly one endpoint is inside the volume. VOLUME_NONE
// returns false. all outputs are optional and use world coordinates
//
// outer moves the original outside endpoint toward the box by 1.1 times the
// gap on each axis. for hit, try the same displacement along the segment
// for each axis in turn. accept the first candidate within the other two
// bounds. requesting hit also allows the inward normal to be written
//
// near an edge all candidates can miss. the call still returns true with
// invalid hit and normal outputs
bool volume_segment_cross(unsigned char index, const Vector *from,
                          const Vector *to, Vector *hit, Vector *outer,
                          Vector *normal);
// set *out to the point of kind's volumes nearest to point, and return how far
// it lies. with no volume of the kind it returns -1, and *out is unchanged
float volumes_nearest(unsigned char kind, const Vector *point, Vector *out);
// move every volume by the current frame's place, for map_frame_rebase
// (map/frame.h). call it before to_world and from_world take the move
void volumes_rebase(void);

#endif
