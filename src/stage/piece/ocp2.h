// the OCP2 pieces. each runs the particles of one entry of the stage model's
// OCP2 file, all of one Ocp2Kind. an entry's particles move once a frame at
// most, and not while the world is paused
#ifndef STAGE_PIECE_OCP2_H
#define STAGE_PIECE_OCP2_H
#include <stdlib.h>

#include "math/vector.h"

struct CameraBoxes;
struct PieceParticleEntry;
struct PieceParticleKind;
struct SceneSpan;
struct Stage;

// particle kinds and their corresponding source files
enum Ocp2Kind {
    OCP2_SPRITES, // sprites that rise and fade
    OCP2_JETS, // sprites thrown from a point in bursts
    OCP2_FLECKS, // sprites that drift and flicker in a box before the camera
    OCP2_SWIRLS, // sprites that wander in a box about the camera
    OCP2_KINDS
};

// a fleck or a swirl
struct Fleck {
    // world position for flecks. swirls use camera space relative to the low
    // corner of a box centered on the camera
    Vector position;
    Vector velocity; // added to position each step
    Vector turns; // added to velocity each step
    int countdown; // the steps until turns is picked again
    float size;
    float strength; // the alpha, from 0 to 1
    // swirl rotation about camera z in radians. flecks pick a fresh angle at
    // draw time
    float turn;
    float spin; // added to turn each step
    char pad_44[0xc];
};

// a sprite that a JetSource throws
struct Jet {
    Vector position; // in the world
    Vector velocity; // added to position each step
    float sizes[2]; // its size as it is thrown, and as its life ends
    float size; // as it was last drawn
    float alpha; // the same, from 0 to 1
    // the steps since it was thrown. once this reaches its source's life, the
    // jet is spent, and waits to be thrown again
    unsigned int age;
    float turn; // about the camera's z, in radians
    float spin; // added to turn each step
    char pad_3c[4];
};

// how an OCP2_JETS piece is drawn while the camera is above water, and while it
// is under. a mode is one of glow.h's. each part of the piece's mesh takes the
// sort key
struct JetModes {
    int mode_above;
    int sort_key_above;
    int mode_under;
    int sort_key_under;
};

// what throws a piece's jets. a value with a _spread beside it varies from jet
// to jet, by up to the spread either way
struct JetSource {
    int relocated; // set once modes is an address
    unsigned short period; // the steps between bursts. it must not be 0
    unsigned short burst; // the most spent jets that a burst throws
    // each step takes this, times PARTICLE_FALL_RATE, off a jet's y velocity
    float fall;
    float keep; // the part of its velocity a jet keeps each step
    unsigned int life; // the steps a jet lasts
    char pad_14[0xc];
    // jet origin and launch direction with two perpendicular axes
    Vector point;
    Vector direction;
    Vector across;
    Vector along;
    // start up to length either side of point along direction. spread_ease
    // controls lateral spread from the back (0) to the front (1)
    int spread_ease;
    float length;
    float speed; // along direction
    float speed_spread;
    // a jet's sideways speed, for each unit it starts to that side: first on
    // the axis across, then on the axis along
    float swerve[2];
    float swerve_spread[2]; // variation in sideways speed
    char pad_80[8];
    float turn; // a jet's first turn
    char pad_8c[0xc];
    float turn_spread;
    char pad_9c[0xc];
    float spin;
    char pad_ac[0xc];
    float spin_spread;
    char pad_bc[4];
    // a jet fades in over its first fade_in steps, and out over its last
    // fade_out. that alpha is held from alpha_low to alpha_high, then faded by
    // near and far
    unsigned short fade_in;
    unsigned short fade_out;
    float alpha_low;
    float alpha_high;
    // near and far are squared distances from the camera. a jet fades as it
    // comes closer, from whole at far to nothing at near
    float near;
    float far;
    // the ranges that Jet.sizes[0] and Jet.sizes[1] are picked from
    float start_sizes[2];
    float end_sizes[2];
    int size_ease; // the curve a jet grows by over its life (math/ease.h)
    union {
        // an offset in the map file's data until relocated is set. every source
        // must have modes: by a shipped bug, an offset of 0 isn't taken for
        // none
        int modes_address;
        JetModes *modes;
    };
    unsigned int frames; // the frames stepped while the piece was shown
};

// flecks and swirls resume from their state in the OCP2 file. the paired
// ranges describe initial values for unreachable default entries
struct FleckSource {
    int relocated; // set once spans is an address
    char unk_4[0xc];
    // the box's size along each axis. flecks wrap in it on all three, and
    // swirls on x and y. each must be a whole number, 1 or more
    float extent[3];
    char unk_1c[4];
    // how far ahead of the camera the flecks' box begins. a swirl lies this far
    // ahead, less half of extent[2]
    float depth;
    // a new turn that would take a velocity past this along an axis in one
    // step is turned back
    float speed;
    float turn; // the most that an axis of Fleck.turns is, either way
    int period; // the steps between picks of turns
    Vector drift; // added to every position each step. its w must be 0
    float size_range[2];
    // each draw takes up to this part off a fleck's size, at random. swirls
    // don't read it
    float size_flicker;
    float strength_range[2];
    float strength_flicker; // the same, for its strength
    float angle_range[2]; // for a swirl's turn
    float spin_range[2]; // for a swirl's spin
    union {
        // the spans that hide the piece while a scene plays, or null. an offset
        // in the map file's data, or 0, until relocated is set
        int spans_address;
        SceneSpan *spans;
    };
    char pad_6c[4];
};

// pick a turn for one axis, bounded by source->turn in either direction.
// reverse it if it would accelerate the fleck past source->speed
//
// @hack spelling: inline the random fraction and absolute value. multiply
// by -1 to reverse the turn
inline float fleck_turn(const FleckSource *source, float velocity)
{
    float turn = (rand() / (RAND_MAX + 1.0F) - 0.5F) * source->turn * 2.0F;
    float sum = turn + velocity;
    float size = sum >= 0.0F ? sum : -sum;
    if (size > source->speed && turn * velocity > 0.0F) {
        turn *= -1.0F;
    }
    return turn;
}

// an OCP2 piece's data
struct Ocp2Request {
    // the piece's position, with a w of 1. sprites are drawn about it
    Vector position;
    int relocated; // set once the source and the boxes are addresses
    int random; // nonzero to pick int_index and float_index at random
    unsigned int count; // its particles. an entry with fewer isn't used
    // the entry, by index in the OCP2 file. an index below 0 finds none. one
    // past the file's last entry isn't caught
    int index;
    float sphere_radius; // target radius of the scaled mesh sphere
    int kind; // an Ocp2Kind
    union {
        // particle source data. a map data offset until relocated
        int source_address;
        PieceParticleKind *kinds; // for OCP2_SPRITES, just one
        JetSource *jet; // for OCP2_JETS
        FleckSource *source; // for OCP2_FLECKS and OCP2_SWIRLS
    };
    PieceParticleEntry *entry; // last entry run by this request
    // the piece runs only while these show it, or always where null. an offset
    // in the map file's data, or 0, until relocated is set
    CameraBoxes *boxes;
    // the stage model's random tables (model/file.h). a table that isn't
    // RANDOM_TABLE_MASK + 1 long is null here. nothing reads their numbers, or
    // the two indices
    int *ints;
    float *floats;
    int int_index;
    int float_index;
};

// store a piece in use, and make it PIECE_OCP2. if the entry its data asks for
// is found, start and step its particles. with boxes of CAMERA_BOXES_OUTSIDE,
// the piece starts hidden
void piece_ocp2_start(Stage *stage, int stage_index, int index);
// update and draw the particles when the piece passes the box and sphere
// visibility tests. pausing freezes motion. requires a node, mesh and per-part
// index buffers.
//
// models with both random tables suppress sprites. with no particles to draw,
// the mesh draws once at the node
void piece_ocp2_step(Stage *stage, int stage_index, int index);

// entries for a request whose index is below 0. none is ever used: -1 asks for
// entry 1, and there is only entry 0
#define OCP2_DEFAULTS 1
// initialize a default entry with a single particle and draw record
void ocp2_default_sprites_fill(PieceParticleEntry *entry, int index);
void ocp2_default_jets_fill(PieceParticleEntry *entry, int index);
void ocp2_default_flecks_fill(PieceParticleEntry *entry, int index);

// ocp2.cpp initializes a source on first use. each step moves the particles and
// builds the draw list. queue the node only on the final step of the frame
void ocp2_sprites_start(PieceParticleEntry *entry, Ocp2Request *request,
                        Stage *stage, int stage_index, int index);
void ocp2_sprites_step(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index);
void ocp2_sprites_queue(PieceParticleEntry *entry, Ocp2Request *request,
                        Stage *stage, int stage_index, int index);
// the start and the step also show or hide the piece by the camera's side of
// the water. a hidden piece throws no jets, and those in the air neither move
// nor draw
void ocp2_jets_start(PieceParticleEntry *entry, Ocp2Request *request,
                     Stage *stage, int stage_index, int index);
void ocp2_jets_step(PieceParticleEntry *entry, Ocp2Request *request,
                    Stage *stage, int stage_index, int index);
void ocp2_jets_queue(PieceParticleEntry *entry, Ocp2Request *request,
                     Stage *stage, int stage_index, int index);
// flecks and swirls move and draw only while a scene plays, and not in the
// source's spans
void ocp2_flecks_start(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index);
void ocp2_flecks_step(PieceParticleEntry *entry, Ocp2Request *request,
                      Stage *stage, int stage_index, int index);
void ocp2_flecks_queue(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index);
void ocp2_swirls_start(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index);
void ocp2_swirls_step(PieceParticleEntry *entry, Ocp2Request *request,
                      Stage *stage, int stage_index, int index);
void ocp2_swirls_queue(PieceParticleEntry *entry, Ocp2Request *request,
                       Stage *stage, int stage_index, int index);

#endif
