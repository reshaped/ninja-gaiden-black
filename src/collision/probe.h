// probe stage pieces and object parts with a segment or sphere
#ifndef COLLISION_PROBE_H
#define COLLISION_PROBE_H
#include "math/matrix.h"
#include "math/vector.h"

struct Unit;

// zero means no hit. check for PROBE_STAGE before decoding an object's unit
// index with PROBE_OBJECT_INDEX
#define PROBE_STAGE 0xff
#define PROBE_OBJECT(index) ((index) + 1)
#define PROBE_OBJECT_INDEX(result) ((result) - 1)
// any-hit probes return PROBE_MET or zero
#define PROBE_MET 0xff

// segments use two xyz points. spheres use xyz and radius. surface packs the
// mesh and group kinds (collision/mesh.h). only unit_ground_below requires
// outputs
//
// probes test front faces by default. the _both_sides and _triangles variants
// and probe_sphere_facing test both sides. sight probes skip passable meshes
// and include the sight-only kinds
//
// unit affects mesh filtering and may be null. skip has no effect, so an object
// can hit its own parts
//
// the _any probes accept every mesh kind. so do probe_segment_stage,
// probe_segment_stage_piece and sphere probes when all outputs are null

// unit used for filtering the current query, or null
extern Unit *probe_unit;
extern unsigned char probe_result; // last query result

// nearest hit from the start of the segment
unsigned char probe_segment(Unit *unit, const float *from, const float *to,
                            Vector *point, Vector *normal, float *distance,
                            unsigned short *surface);
unsigned char probe_segment_both_sides(Unit *unit, const float *from,
                                       const float *to, Vector *point,
                                       Vector *normal, float *distance,
                                       unsigned short *surface);
unsigned char probe_segment_sight(const float *from, const float *to,
                                  Vector *point, Vector *normal,
                                  float *distance, unsigned short *surface);
// skip passable meshes and mesh kinds 8 through 13
unsigned char probe_segment_pass_8_to_13(const float *from, const float *to,
                                         Vector *point, Vector *normal,
                                         float *distance,
                                         unsigned short *surface);
// first stage hit. stage and piece are indices into stages and that stage's
// pieces
unsigned char probe_segment_stage(Unit *unit, const float *from,
                                  const float *to, Vector *point,
                                  Vector *normal, float *distance,
                                  unsigned short *surface);
unsigned char probe_segment_stage_piece(Unit *unit, const float *from,
                                        const float *to, unsigned char *stage,
                                        unsigned char *piece, Vector *point,
                                        Vector *normal, float *distance,
                                        unsigned short *surface);
// first object hit
unsigned char probe_segment_objects(Unit *unit, const float *from,
                                    const float *to);
unsigned char probe_segment_objects_hit(Unit *unit, unsigned char skip,
                                        const float *from, const float *to,
                                        Vector *point, Vector *normal,
                                        float *distance,
                                        unsigned short *surface);
unsigned char probe_segment_object_part(Unit *unit, unsigned char skip,
                                        const float *from, const float *to,
                                        unsigned char *part, Vector *point,
                                        Vector *normal, float *distance,
                                        unsigned short *surface);
// trace length units on each side of the centre, starting on the positive side
// of direction. the default centre is the origin and the default direction is
// +y
int probe_segment_centred(Vector *point, const Vector *direction,
                          const Vector *at, Vector *normal, float *distance,
                          unsigned short *surface, float length, Unit *unit);
// probe from height above to height below a character. offset shifts both
// endpoints. offset, ground height and the three normal components use
// character coordinates. supply both outputs
//
// return 0 without writing for an invalid character, a disabled ground probe or
// a miss. if the first hit has GROUP_KIND_PASSED_OVER or MESH_KIND_NOT_GROUND,
// ignore any ground beyond it
int unit_ground_below(unsigned short index, float height, const Vector *offset,
                      float *ground_height, float *normal_out);
unsigned char probe_segment_any(const float *from, const float *to);
unsigned char probe_segment_any_sight(const float *from, const float *to);

// nearest stage hit
unsigned char probe_sphere_stage(Unit *unit, const float *sphere, Vector *point,
                                 Vector *normal, float *depth,
                                 unsigned short *surface);

// the following sphere probes through probe_sphere_facing return up to
// QUERY_HITS triangles, nearest first. allow that many entries per output
// array. with no outputs, return 1 on any hit
//
// depth is the radius minus the distance to the hit. probe_sphere_facing adds
// the distance for centres behind the triangle. corners stores each triangle in
// the first three rows of an aligned matrix

unsigned char probe_sphere_stage_all(Unit *unit, const float *sphere,
                                     Vector *points, Vector *normals,
                                     float *depths, unsigned short *surfaces);
unsigned char probe_sphere_stage_both_sides(Unit *unit, const float *sphere,
                                            Vector *points, Vector *normals,
                                            float *depths,
                                            unsigned short *surfaces);
unsigned char probe_sphere_stage_triangles(Unit *unit, const float *sphere,
                                           Vector *points, Vector *normals,
                                           float *depths,
                                           unsigned short *surfaces,
                                           Matrix *corners);
// object hits report the unit index and part
unsigned char probe_sphere_objects_all(Unit *unit, unsigned char skip,
                                       const float *sphere,
                                       unsigned char *indexes,
                                       unsigned char *parts, Vector *points,
                                       Vector *normals, float *depths,
                                       unsigned short *surfaces);
unsigned char probe_sphere_objects_both_sides(
    Unit *unit, unsigned char skip, const float *sphere, unsigned char *indexes,
    Vector *points, Vector *normals, float *depths, unsigned short *surfaces);
unsigned char probe_sphere_objects_triangles(
    Unit *unit, unsigned char skip, const float *sphere, unsigned char *indexes,
    unsigned char *parts, Vector *points, Vector *normals, float *depths,
    unsigned short *surfaces, Matrix *corners);
// sight probes mix stage and unit indices without a tag to distinguish them.
// probe_sphere_facing also requires the normal to oppose direction
unsigned char probe_sphere_sight_all(const float *sphere,
                                     unsigned char *indexes, Vector *points,
                                     Vector *normals, float *depths,
                                     unsigned short *surfaces);
unsigned char probe_sphere_facing(const float *sphere, unsigned char *indexes,
                                  Vector *points, Vector *normals,
                                  float *depths, unsigned short *surfaces,
                                  const float *direction);
unsigned char probe_sphere_any(const float *sphere);
unsigned char probe_sphere_any_sight(const float *sphere);

// find open stage edges inside the sphere with one side of the given kind. side
// selects the opposite group kind or an EDGE_OTHER_SIDE_ filter. returns up to
// QUERY_HITS in no particular order. a full result can omit closer edges
//
// nearest and distances measure from the sphere centre. ends_a and ends_b give
// the endpoints. normals and across give the matching triangle's normal and
// opposite vertex. for a missing second triangle, set other_kinds to zero and
// leave other_normals and other_across untouched
unsigned char probe_sphere_edges(const Vector *sphere, unsigned char kind,
                                 Vector *nearest, float *distances,
                                 unsigned char side, Vector *ends_a,
                                 Vector *ends_b, Vector *normals,
                                 Vector *across, unsigned char *other_kinds,
                                 Vector *other_normals, Vector *other_across);

#endif
