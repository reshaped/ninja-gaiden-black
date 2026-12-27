// a mark is a collision shape attached to a unit or one of its parts. the
// current move selects a run of marks from each of four lists
#ifndef CONTACT_MARK_H
#define CONTACT_MARK_H
#include "math/vector.h"
#include "unit/unit.h"

struct ContactSection {
    unsigned short weight; // base weight
    char pad_2[2];
    // offset to a table of list offsets. all offsets are relative to the start
    // of this section. zero means absent
    //
    // @hack link: changing this offset to an int changes the code wherever
    // unit_contact_ops is inlined
#ifdef NGB_ARM64
    unsigned int lists_offset;
#else
    int *lists;
#endif
};

#define CONTACT_LIST_SETTLE 0 // stage and object collision
#define CONTACT_LIST_PUSH 1 // separation between units
#define CONTACT_LIST_STRIKE 2 // attack shapes
#define CONTACT_LIST_STRUCK 3 // hitboxes
#define CONTACT_LISTS 4

// each op selects a run of marks or, in the push list, sets the unit's weight
#define CONTACT_OP_END 0x9000000d

// each mark starts with a type word followed by one word per value
#define MARK_SPHERE 0x91000001
#define MARK_CAPSULE 0x91000002
#define MARK_SEGMENT 0x91000003
#define MARK_BOX 0x91000004

// coordinates are relative to the part, or to the unit for UNIT_WHOLE. the
// readers set used to 1
struct MarkSphere {
    float centre[3];
    float radius_from;
    float radius_to;
    unsigned short ramp_steps;
    unsigned char used;
    unsigned char part;
};

struct MarkCapsule {
    float start[3];
    float end[3];
    float radius_from;
    float radius_to;
    unsigned short ramp_steps;
    unsigned char used;
    unsigned char part;
};

struct MarkSegment {
    Vector start;
    Vector end;
    unsigned char used;
    unsigned char part;
    // when set, trace from position - velocity to position. only the box test
    // still uses start and end
    unsigned char is_travel;
};

struct MarkBox {
    float corner[3];
    float size[3];
    // degrees about x, y and z. rotate around the origin in local y, x, z order
    float angles[3];
    unsigned char used;
    unsigned char part;
    char pad_26[2];
};

struct MarkListAge {
    int *run; // null for none
    unsigned int steps; // 0 in the step that selects the run
};
extern MarkListAge mark_list_ages[UNITS][CONTACT_LISTS];

// null if the unit has no file or the file omits this list
int *unit_contact_ops(Unit *unit, unsigned char list);
// select marks for the unit's move or its carrier's move. if no op matches,
// return null and leave *count unchanged
int *unit_contact_marks(Unit *unit, int *ops, unsigned char *count);
// choose the reader by type. each returns the next word after the mark
int *mark_sphere_read(int *p, MarkSphere *out);
int *mark_capsule_read(int *p, MarkCapsule *out);
int *mark_segment_read(int *p, MarkSegment *out);
int *mark_box_read(int *p, MarkBox *out);

// a new unit or a change of run resets the list's age to zero
void mark_lists_age(void);
// interpolate by list age over ramp_steps. use radius_to after the ramp or
// immediately for zero ramp_steps. clamp negative radii to zero
float mark_radius(unsigned char index, unsigned char list, float radius_from,
                  float radius_to, unsigned short ramp_steps);

// mark queries use the current pose and can change the current matrix

// both lists must be present. two boxes never collide. a strike requires an
// item with a nonzero move_subclass as the first unit
//
// all outputs are optional. the last hit supplies the point and part IDs. if
// push is null, test each mark on the second unit only until it hits a mark on
// the first unit
//
// with push, add each displacement in turn and rescale to the deepest overlap
// so far. boxes add no push. a miss sets push to (0, 0, 0, 1) and leaves the
// other outputs alone
bool contact_marks_meet(unsigned char first_list, unsigned char first_index,
                        Unit *first, int *first_ops, unsigned char *first_part,
                        unsigned char second_list, unsigned char second_index,
                        Unit *second, int *second_ops,
                        unsigned char *second_part, Vector *meet, Vector *push);
// record the contact on both units, skipping duplicates and full lists.
// direction points along the push on other. pass null to leave it untouched
void contact_pairs_add(Unit *unit, unsigned char unit_index,
                       unsigned char unit_part, unsigned char other_index,
                       Unit *other, unsigned char other_part,
                       const Vector *direction);

// return the number of points written, up to max (255 at most). parts can be
// null. spheres and boxes supply their centres before any box rotation.
// capsules and segments supply both ends and the midpoint. travel segments
// repeat the starting point three times
//
// w holds radius_to for spheres and capsules, 0 for segments and 1 for boxes
unsigned char unit_mark_points(unsigned char list, Unit *unit, int max,
                               Vector *points, unsigned char *parts);

// each shape starts with a type word followed by floats
#define MARK_SHAPE_SPHERE 0 // the centre and the radius
#define MARK_SHAPE_CAPSULE 1 // the start, the end and the radius
#define MARK_SHAPE_SEGMENT 2 // the start and the end
// part origin and eight unrotated corners, first and last diagonally opposite
#define MARK_SHAPE_BOX 3
#define MARK_SHAPES_END 0xff
// reserve at least one word for MARK_SHAPES_END. return 0 if any shape had to
// be skipped for lack of space, 1 otherwise
unsigned char unit_mark_shapes(unsigned char index, unsigned char list,
                               unsigned int capacity, int *out);

// test a segment with the given radius. a box in the run makes the result
// unreliable
unsigned char unit_marks_hit_by_segment(int index, Unit *unit, int list,
                                        const Vector *from, const Vector *to,
                                        float radius);
// unit_marks_hit_by_segment for CONTACT_LIST_PUSH
unsigned char unit_push_marks_hit_by_segment(int index, Unit *unit,
                                             const Vector *from,
                                             const Vector *to, float radius);

// check one active foe per call, resuming after the last foe tested. return 1
// if any settle mark is visible or the foe has none. return 0 if all are hidden
// or no foes are active
//
// capsules test only their ends. the segment test is inverted, so either end
// being obscured counts as visible. a box stops the scan before that mark
unsigned char foe_next_is_seen(void);

#endif
