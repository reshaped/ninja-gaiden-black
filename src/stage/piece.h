// stage pieces are the placed meshes of the stage model. each step, the handler
// for the kind of a piece sets the matrix and alpha for drawing that piece
#ifndef STAGE_PIECE_H
#define STAGE_PIECE_H
#include "file/address.h"
#include "math/matrix.h"
#include "math/vector.h"

struct AxisQuad;
struct BblRequest;
struct Beam;
struct Bend;
struct Bob;
struct CameraBoxes;
struct CameraFall;
struct CameraSway;
struct ChapterRange;
struct DistanceLevel;
struct FacingFlare;
struct FallSet;
struct FixedGlow;
struct FlakeSet;
struct Flare;
struct FlockState;
struct FogChanger;
struct Fs01Request;
struct Glare;
struct Glow;
struct GlowSized;
struct HeightFade;
struct LevelPoints;
struct LineFade;
struct MeshWatch;
struct ModelNode;
struct Ocp2Request;
struct PieceGroup;
struct PieceKindSwitch;
struct PieceStart;
struct Pulse;
struct Ribbon;
struct SceneSpan;
struct ScrollSources;
struct SignalDrift;
struct SignalGate;
struct Slide;
struct Spin;
struct StreakArea;
struct StreakBox;
struct SwayState;
struct TextureCycle;
struct TimedTurn;
struct Watch;
struct Wave;
struct WeatherSettings;
struct WobbleState;

#define STAGES 5 // the most loaded at once
#define STAGE_PIECES 256 // the most a stage has

// most piece kinds have a startup handler at kind - 1. after initialization
// it switches the piece to the corresponding kind below
enum PieceKind {
    // store the piece's matrix in piece_matrices, then become PIECE_STILL. a
    // piece is of this kind unless its commands give another
    PIECE_STORE = 0x00,
    PIECE_STILL = 0x01, // do nothing
    PIECE_BEND = 0x12,
    PIECE_FLARE = 0x3e,
    PIECE_BEAM = 0x43,
    PIECE_BEAM_SIDE = 0x45,
    PIECE_BEAM_GLOW = 0x47,
    PIECE_FLOCK = 0x4a,
    PIECE_FLAKES = 0x4d,
    PIECE_BILLBOARD_UPRIGHT = 0x4f,
    PIECE_BILLBOARD = 0x51,
    PIECE_RIPPLES = 0x57,
    PIECE_TURNING_START = 0x5b,
    PIECE_TURNING = 0x5c,
    PIECE_TURNING_RESET = 0x5d,
    PIECE_WATER = 0x67,
    PIECE_STREAK_BOX = 0x6b,
    PIECE_STREAKS = 0x6d,
    PIECE_FALL_SET = 0x6f,
    PIECE_CAMERA_FALL = 0x71,
    PIECE_LIGHTNING = 0x77,
    PIECE_BOXES = 0x83,
    PIECE_GLARE = 0x86,
    PIECE_TABLE_FOG = 0x88,
    PIECE_CAMERA_SWAY = 0x8a,
    PIECE_FS01 = 0x8d,
    PIECE_SCALED_STILL = 0x91, // do nothing
    PIECE_CAMERA_FOG = 0x93,
    PIECE_WATCH = 0x95,
    PIECE_BUBBLES = 0x97,
    PIECE_STORE_HIDDEN_ONCE = 0x9a,
    PIECE_FADE_OUT = 0x9c,
    PIECE_SCROLL = 0xa0,
    PIECE_SPANS = 0xa2,
    PIECE_FLARE_UNLESS_ARUMA = 0xa4,
    PIECE_HEIGHT_FADE = 0xa7,
    PIECE_SLIDE = 0xaa,
    PIECE_GLOW_MODE = 0xad,
    PIECE_GLOW = 0xaf,
    PIECE_OCP2 = 0xb3,
    PIECE_WATER_UNTIL_EITHER = 0xb7,
    PIECE_WATER_UNTIL_SECOND = 0xb9,
    PIECE_WATER_WHILE_EITHER = 0xbb,
    PIECE_WATER_WHILE_SECOND = 0xbd,
    PIECE_WATER_MOVED = 0xbf,
    PIECE_WATER_MOVED_SECOND = 0xc1,
    PIECE_SCROLL_BY_PYRAMID = 0xc3,
    PIECE_CHAPTER_RANGE = 0xca,
    PIECE_WOBBLE = 0xcd,
    PIECE_SWAY = 0xd0,
    PIECE_TURN = 0xd2,
    PIECE_LINE_FADE = 0xd4,
    PIECE_FOG_CHANGE = 0xd6,
    PIECE_GROUP = 0xd7, // run as several kinds in turn
    PIECE_KINDS = 0xd8
};

struct StagePiece {
    Matrix matrix;
    // world position with w = 1
    union {
        Vector position;
        float point[4];
    };
    // the record in the map file that its kind reads, or null. each member is
    // the type that one kind, or a few, read it as
    union {
        FileAddress data_address; // data, as an address
        void *data;
        int *args;
        int *water_key; // the key of a water piece's WaterSurface
        float *values;
        SceneSpan *spans;
        Flare *flare;
        Glow *glow;
        GlowSized *glow_sized;
        FixedGlow *fixed_glow;
        Beam *beam;
        Glare *glare;
        SignalDrift *drift;
        Ribbon *ribbon;
        FacingFlare *facing_flare;
        AxisQuad *quad;
        LineFade *line_fade;
        Bend *bend;
        Bob *bob;
        Spin *spin;
        TextureCycle *cycle;
        DistanceLevel *level;
        LevelPoints *points;
        TimedTurn *turn;
        Wave *wave;
        WobbleState *wobble;
        Watch *watch;
        MeshWatch *mesh_watch;
        FlockState *flock;
        SwayState *sway;
        FlakeSet *flakes;
        BblRequest *bubbles;
        Fs01Request *fs01;
        Ocp2Request *ocp2;
        ScrollSources *scroll_sources;
        CameraBoxes *boxes;
        SignalGate *gate;
        ChapterRange *chapters;
        HeightFade *heights;
        FogChanger *fog_changer;
        Slide *slide;
        PieceStart *start;
        PieceKindSwitch *kind_switch;
        Pulse *pulse;
        PieceGroup *group;
        WeatherSettings *weather;
        FallSet *fall_set;
        StreakArea *streaks;
        StreakBox *streak_box;
        CameraFall *camera_fall;
        CameraSway *camera_sway;
    };
    // mesh draw node. null for unused pieces, missing meshes or a full node
    // pool
    ModelNode *node;
    unsigned short mesh; // index in the stage model's table of meshes
    // stage_piece_use sets it. most kinds do nothing while it is 0
    unsigned char used;
    unsigned char shown; // 1 while drawn. a kind may change it each step
    // 1 if the piece stands in for the stage of its room while that stage
    // isn't loaded
    unsigned char room_stand_in;
    unsigned char room; // the room it lies in, or ROOM_NONE (map/room.h)
    // for a piece that SPACE_COMMAND_LINKED_PIECES placed, its room on the
    // other MapFrame's map. ROOM_NONE for any other piece
    unsigned char other_room;
    unsigned char kind; // a PieceKind
};

// a kind's step, for piece index of the stage at stage_index. pieces is the
// first member of its Stage, so a handler may cast it to one
typedef void (*PieceHandler)(StagePiece *pieces, int stage_index, int index);

extern PieceHandler piece_handlers[PIECE_KINDS];
// what each piece is drawn with, at stage_index * STAGE_PIECES + index
extern Matrix piece_matrices[STAGES * STAGE_PIECES];
// from 0 to 1. each multiplies the alpha of the piece's node
extern float piece_alphas[STAGES * STAGE_PIECES];

// set every piece's matrix to matrix_base and its alpha to 1
void piece_matrices_reset(void);
// run the handler of every piece of every stage in use. a piece runs even while
// its used is 0
void pieces_run(void);

// set *to to the turn that makes a mesh face the camera: matrix_base, turned
// about y by camera.angle_y, then about x by -camera.angle_x. it is left as the
// current matrix too
void camera_facing_matrix(Matrix *to);
// set *to to matrix_base turned about x, then about y by camera.angle_y + turn.
// the turn about x is camera.angle_x, or tilt where that is greater. it is left
// as the current matrix too. tilt and turn are in math/angle.h's units
void camera_facing_matrix_tilted(Matrix *to, int tilt, int turn);

#endif
