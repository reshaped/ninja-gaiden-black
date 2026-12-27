// the weather (stage/piece/weather.h): falling meshes, streaks and lightning

#include <d3d8.h>
#include <d3d8types.h>
#include <math.h>
#include <stdlib.h>
#include "file/pointer_word.h"
#include "camera/view.h"
#include "d3d8/device.h"
#include "effect/wind.h"
#include "file/pack.h"
#include "game/frame.h"
#include "game/play.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/file.h"
#ifdef NGB_ARM64
#include "pack_bindings.h"
#endif
#include "map/ids.h"
#include "math/angle.h"
#include "math/ease.h"
#include "math/float.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/random.h"
#include "math/rotate.h"
#include "math/scalar.h"
#include "math/transform.h"
#include "math/vector.h"
#include "model/file.h"
#include "model/mesh.h"
#include "model/model.h"
#include "render/draw_queue.h"
#include "render/mesh_queue.h"
#include "render/pass_states.h"
#include "render/state_cache.h"
#include "scene/scene.h"
#include "screen/shade.h"
#include "sound/play.h"
#include "stage/piece.h"
#include "stage/piece/shown.h"
#include "stage/piece/store.h"
#include "stage/piece/weather.h"
#include "stage/stage.h"
#include "system/main.h"
#include "ui/chapter_screen.h"
#include "unit/kinds.h"
#include "unit/unit.h"
#include "stage/piece/weather/values.inc"

#define BOLTS 20

// the speed of most falling meshes along x and along z
#define FALL_SIDE_SPEED 0.02F
// weather_wind times this is added to a falling mesh's speed
#define FALL_WIND_SCALE 3.0F

// a PIECE_CAMERA_FALL's meshes have camera_fall_spread and falling_mesh_steps
// in place of MESH_SPREAD and MESH_STEPS

// a mesh starts up to this far from straight against the fall, in radians
#define MESH_SPREAD (TURN_RADIANS / 6)
// steps between mesh changes for a falling particle
#define MESH_STEPS 12
// the spin of any falling mesh is up to half of this a step, either way
#define MESH_SPIN (TURN_RADIANS / 120)

#define SWAY_RANGE 0.025F // a sway is up to half of it, either way
// a sway that would take the z speed further than this from FALL_SIDE_SPEED in
// one step is turned back
#define SWAY_MOST 0.015F

// the alpha of the falling meshes, before a flash's scale
#define FALL_ALPHA 0.5F

// in this scene the bolts are always drawn, and LightningBolt.sound never plays
#define BOLTS_DRAWN_SCENE 0x71

// choose one of two bolt meshes. some bolts also draw a second mesh
#define BOLT_FIRST_MESH 0x2a
#define BOLT_MESHES 2
#define BOLT_SECOND_MESH 0x29

#define BLINK_HALF_FRAMES 2 // a blink is off this long, and on as long

#define FLASH_SHADE_PRESET 0x27
#define FLASH_SHADE_RISE 2
#define FLASH_SHADE_HOLD 1
#define FLASH_SHADE_FALL 45
#define FLASH_SOUND (SOUND_BANK_MAP | SOUND_KEPT | MAP_ZEPPELIN_01 << 8 | 5)

// the squared length below which a vector is taken to have no direction
#define LENGTH_SQUARED_LEAST 0.00000001

// WeatherSettings.flags. this one draws the bolts, and gives a random flash
// bolt its shade and FLASH_SOUND. LightningBolt.sound plays without it
#define WEATHER_BOLTS 0x1
// a flash blends the map's lighting and fogs, and brightens what falls
#define WEATHER_BLEND 0x2

// how a flash's level goes over its frames, down to 0
enum FlashKind {
    FLASH_BLINK, // it blinks between 0 and 1, then falls
    FLASH_BLINK_DIM, // it blinks between 0 and FLASH_DIM_LEVEL, then falls
    FLASH_FADE // it falls from FLASH_FADE_LEVEL
};

struct FlashMode {
    int kind; // a FlashKind
    int frames;
};

// one flash shared by all weather effects
struct LightningFlash {
    FlashMode mode;
    int left; // the frames left
    float level; // from 0 to 1
    float scale; // 1 or more. it brightens the falling meshes and streaks
};

// a PIECE_LIGHTNING piece's data. the data of a piece that falls or streaks may
// lead to one too
struct WeatherSettings {
    int prepared; // set once lightning_prepare has run
    // the sets of the map's lighting file, and the fogs of its fog file, that a
    // flash blends: _to becomes _from moved toward _toward. a _to of
    // WEATHER_BLEND_NONE blends nothing
    int lighting_to;
    int lighting_from;
    int lighting_toward;
    int fog_to;
    int fog_from;
    int fog_toward;
    unsigned int flags; // WEATHER_ bits
    Vector bolt_drift; // added to each bolt's position each frame
};

// a capsule along x, which pushes the meshes that fall about the camera out
struct CapsuleX {
    float x_min;
    float x_max;
    float y;
    float z;
    float radius;
};

// a falling mesh, which is drawn as each of its piece's meshes in turn
struct FallingMesh {
    Vector position; // in the world
    float speed[3]; // for each frame_step, before the wind's drift is added
    char pad_1c[4];
    int mesh; // its mesh now, by index in its piece's meshes
    float scale; // from half to all of its piece's scale
    float turn; // about the camera's z, in radians
    float spin; // added to turn each step
    int mesh_countdown; // the steps before mesh moves on
    char pad_34[0xc];
};

// a FallingMesh that also sways
struct SwayingMesh {
    Vector position;
    float speed[3];
    char pad_1c[4];
    int mesh;
    float scale;
    float turn;
    float spin;
    int mesh_countdown;
    float tilt_x; // how far it is turned off facing the camera, in radians
    float tilt_y;
    float sway; // added to speed[2] each step
    int sway_steps; // the steps since sway was picked
    char pad_44[0xc];
};

// keep falling meshes in front of the plane through position perpendicular to
// normal
struct FallSource {
    float position[3];
    float radius; // how far from position a mesh starts
    float far_distance; // and how far away it starts again
    float angles[3]; // the plane's, in degrees about x, y and z
    float near_distance; // a mesh fades out from here to far_distance
    char pad_24[0xc];
    Vector normal; // the start works it out from angles, once
};

// _address fields begin as map data offsets. absent weather and box data leave
// those offsets unchanged

// a PIECE_FALL_SET piece's data
struct FallSet {
    int relocated;
    unsigned int count; // the meshes that fall, FALL_SET_MESHES at most
    int row; // of fall_set_meshes, below FALL_SET_ROWS
    char pad_c[4];
    FallSource source;
    int has_weather;
    union {
        int weather_address;
        WeatherSettings *weather;
    };
    unsigned int mesh_count;
    // the stage model's meshes to draw. the start scales each by scale, once
    union {
        int meshes_address;
        const int *meshes;
    };
    float scale;
    // how far a mesh turns to face the camera: the arcs of the camera's pitch
    // and of its heading, in 16-bit turns
    int x_low;
    int x_high;
    int y_low;
    int y_high;
    char pad_74[0xc];
    Vector sphere; // the set moves and draws only while this is in view
    int start; // 1 to start every mesh with the piece
    char pad_94[0xc];
};

// a streak: a line from its head to its tail, as two vertices
struct StreakPoint {
    float head[3];
    float head_color; // a D3DCOLOR, in a float's bits
    float tail[3];
    float tail_color;
};

// how a streak moves
struct StreakMotion {
    float step[3]; // added to its head each step, before the wind
    char unk_c[4];
    // the tail is this many of the head's steps behind where the head last was
    float trail;
    float speed; // what the wind is multiplied by
    char unk_18[8];
};

struct StreakSet {
    unsigned int count;
    StreakPoint *points;
    StreakMotion *motions;
    int line_width; // for D3DRS_LINEWIDTH, a float's bits
};

// initial and per-step settings for a streak set
struct StreakSettings {
    // a streak's step, with a y that varies from this to twice it
    float step[3];
    char unk_c[4];
    float wind_scale[3]; // what weather_wind is scaled by
    char unk_1c[4];
    float alpha; // input to streak_alpha for the streak head
    int line_width;
    // the ranges a streak's speed and trail are picked from
    float speed_range[2];
    float trail_range[2];
};

// a PIECE_STREAKS piece's data: streaks about the camera
struct StreakArea {
    int relocated;
    unsigned int count; // the streaks
    unsigned int box_count; // the boxes that hide the streaks in them
    union {
#ifdef NGB_ARM64
        FileAddress boxes_address;
#else
        int boxes_address;
#endif
        BoxPlacement *boxes;
    };
    int has_weather;
    union {
#ifdef NGB_ARM64
        FileAddress weather_address;
#else
        int weather_address;
#endif
        WeatherSettings *weather;
    };
    union {
#ifdef NGB_ARM64
        FileAddress settings_address;
#else
        int settings_address;
#endif
        StreakSettings *settings;
    };
    int start; // 1 to start every streak with the piece
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<StreakArea, 3> streak_area_record = {
    32,
    {{12, offsetof(StreakArea, boxes), sizeof(BoxPlacement), 8},
     {20, offsetof(StreakArea, weather), sizeof(WeatherSettings)},
     {24, offsetof(StreakArea, settings), sizeof(StreakSettings)}}};
#endif

// a PIECE_CAMERA_FALL piece's data: meshes that fall about the camera
struct CameraFall {
    int relocated;
    unsigned int count; // the meshes that fall, CAMERA_FALL_MESHES at most
    CapsuleX capsule;
    int has_weather;
    union {
        int weather_address;
        WeatherSettings *weather;
    };
    unsigned int mesh_count; // these three are as FallSet's
    union {
        int meshes_address;
        const int *meshes;
    };
    float scale;
    int start; // 1 to start every mesh with the piece
};

// PIECE_CAMERA_SWAY's data: meshes that sway as they fall about the camera
struct CameraSway {
    int relocated;
    unsigned int count; // the meshes that fall, CAMERA_SWAY_MESHES at most
    int has_weather;
    union {
#ifdef NGB_ARM64
        FileAddress weather_address;
#else
        int weather_address;
#endif
        WeatherSettings *weather;
    };
    unsigned int mesh_count; // these three are as FallSet's
    union {
#ifdef NGB_ARM64
        FileAddress meshes_address;
#else
        int meshes_address;
#endif
        const int *meshes;
    };
    float scale;
    float height; // added to the y a mesh starts at
    int start; // 1 to start every mesh with the piece
};
#ifdef NGB_ARM64
extern constexpr ngb::PackedRecord<CameraSway, 2> camera_sway_record = {
    36,
    {{12, offsetof(CameraSway, weather), sizeof(WeatherSettings)},
     {20, offsetof(CameraSway, meshes), 4, 16}}};
#endif

// streaks confined to a PIECE_STREAK_BOX
struct StreakBox {
    int relocated;
    unsigned int count; // the streaks
    int set; // of streak_boxes and the model's streak entries
    char pad_c[4];
    BoxPlacement placement; // the box they wrap in
    int has_weather;
    union {
        int weather_address;
        WeatherSettings *weather;
    };
    char pad_48[8];
    Vector sphere; // they move and draw only while this is in view
    union {
        int settings_address;
        StreakSettings *settings;
    };
    int start; // 1 to start every streak with the piece
};

struct LightningBolt {
    unsigned short mesh; // from BOLT_FIRST_MESH on
    char pad_2[0xe];
    Vector position; // in the world
    float scale_x; // below 0 for a mirrored bolt
    float scale_y;
    char pad_28[8];
    int draws_second; // 1 to draw BOLT_SECOND_MESH too
    short life; // the frames left, or 0 while free
    char pad_36[2];
    int wait; // the frames before its sound plays, or 0 for no sound
    // bank sound ID, stream ID plus SOUND_STREAM, or SOUND_NONE
    unsigned int sound;
    float alpha;
    float second_alpha; // BOLT_SECOND_MESH's
    float pull; // fraction from the camera to the bolt for audio
    char pad_4c[4];
    Vector point; // where its sound plays
};

// a bolt that strikes in BOLT_CUE_SCENE
struct BoltCue {
    unsigned int time; // the scene_clock it strikes at
    char pad_4[0xc];
    LightningBolt bolt;
    int mode; // its flash, by index in flash_modes
    char pad_74[0xc];
};

// what stands in for a PIECE_STREAKS piece's settings in STREAK_PRESET_SCENE.
// the piece's own wind_scale still scales the wind
struct StreakPreset {
    unsigned int first; // the scene_clock that starts the streaks again
    unsigned int last; // last scene_clock using this preset
    char pad_8[8];
    StreakSettings settings;
    char pad_48[8];
};

// the ranges a bolt is picked from
struct BoltRanges {
    float scale_x[2];
    float scale_y[2];
    float distance[2]; // from the camera
    float tilt[2]; // from level, in radians
    unsigned int wait[2];
    float pull;
};

void weather_wind_step(void);
void streaks_start(StreakSet *set, const StreakSettings *settings,
                   const float *size);
void streaks_queue(StreakSet *set);
void streaks_draw(StreakSet *set);
void streaks_move(StreakSettings *settings, StreakSet *set, const float *size,
                  const Matrix *into, const Matrix *back);
void box_placement_matrix(Matrix *matrix, const BoxPlacement *placement);
void streaks_move_about_camera(StreakSet *set, StreakSettings *settings,
                               StreakArea *area);
void lightning_prepare(Model *model, WeatherSettings *settings);
void lightning_run(Model *model, WeatherSettings *settings);
void bolts_reset(void);
void bolts_step(const Vector *drift);
void bolts_draw(Model *model);
void lightning_blend(LightningFlash *flash, WeatherSettings *settings);
void bolts_start_random(LightningFlash *flash, int flags);
void bolts_start_cued(LightningFlash *flash);
void flash_reset(void);
void flash_step(LightningFlash *flash);
void swaying_mesh_start(SwayingMesh *swaying, const Matrix *turn, float scale,
                        float height);
void swaying_mesh_step(SwayingMesh *swaying, unsigned int mesh_count);
void swaying_mesh_draw(Model *model, SwayingMesh *swaying, const int *meshes,
                       float alpha);
void falling_mesh_start(FallingMesh *falling, const Matrix *turn,
                        const FallSource *source, float scale);
void falling_mesh_step(FallSet *set, const Vector *drift, FallingMesh *falling,
                       const Matrix *turn);
void falling_mesh_draw(FallSet *set, FallingMesh *falling, Model *model,
                       float alpha);
void falling_mesh_start_about_camera(FallingMesh *falling, const Matrix *turn,
                                     CapsuleX *capsule, float scale);
void capsule_push_out(Vector *point, CapsuleX *capsule);
void falling_mesh_draw_about_camera(FallingMesh *falling, Model *model,
                                    const int *meshes, float alpha);
void bolt_point_pick(Vector *point, const BoltRanges *ranges);
PassStates *pass_states_cull_none(void);
void matrix_face_camera_held(int x_low, int x_high, int y_low, int y_high);
void matrix_turn_up_against_fall(Matrix *to, const Vector *drift);
void model_file_mesh_radius_set(ModelFile *file, int mesh_index, float radius);

// return a model file's streak entries, or null for a file without them
inline Pack *model_file_streaks(Pack *file)
{
    Pack *extras = pack_child(file, MODEL_SECTION_EXTRAS);
    if (!extras) {
        return 0;
    }
    return pack_child(extras, MODEL_EXTRA_STREAKS);
}

// look up a streak entry in the stage model. return null if the table is
// missing. the index has no upper bound check
inline void *streak_entry(Stage *stage, int index)
{
    Pack *entries = model_file_streaks(&stage->model->file->pack);
    if (!entries) {
        return 0;
    }
    return pack_child_at(entries, index);
}

// the streak entries: a pair for the streaks about the camera, then a pair for
// each StreakBox.set
#define STREAK_CAMERA_MOTIONS 0
#define STREAK_CAMERA_POINTS 1
#define STREAK_BOX_MOTIONS(set) (2 * (set) + 2)
#define STREAK_BOX_POINTS(set) (2 * (set) + 3)

// the box about the camera that streaks wrap in
extern const float streaks_about_camera_size[4] = {
#include "stage/piece/weather/streaks_about_camera_size.inc"
};

// nothing reads these
extern const float unread_sway_factors[6] = {
#include "stage/piece/weather/unread_sway_factors.inc"
};

// twice the 8-bit streak head alpha at full intensity
unsigned int streak_alpha_scale = STREAK_ALPHA_SCALE_INITIAL;

// the slowest speed falling_speed_pick gives most meshes
Vector falling_speed_slowest = {
#include "stage/piece/weather/falling_speed_slowest.inc"
};

// a mesh's speed as it falls about the camera. its x is half to all of this
float camera_fall_speed[3] = {
#include "stage/piece/weather/camera_fall_speed.inc"
};

#define STREAK_PRESETS 8
StreakPreset streak_presets[STREAK_PRESETS] = {
#include "stage/piece/weather/streak_presets.inc"
};

// spawn distance for falling meshes around the camera. distance calculations
// scale height by camera_fall_height_scale
float camera_fall_distance = CAMERA_FALL_DISTANCE_INITIAL;

// the furthest from straight against the fall that it starts, in radians
float camera_fall_spread = CAMERA_FALL_SPREAD_INITIAL;

float unread_42c428 = CAMERA_FALL_UNREAD_INITIAL;

// such a mesh starts again once it is farther from the camera than this
float camera_fall_reach = CAMERA_FALL_REACH_INITIAL;

// the distances such a mesh is gone at, starts to fade at, and is whole from
float camera_fall_fade_far = CAMERA_FALL_FADE_FAR_INITIAL;

float camera_fall_fade_start = CAMERA_FALL_FADE_START_INITIAL;

float camera_fall_fade_near = CAMERA_FALL_FADE_NEAR_INITIAL;

// nothing reads this
float unread_falling_mesh_spin = CAMERA_FALL_FADE_UNREAD_INITIAL;

// a mesh that falls about the camera is drawn as each of its piece's meshes for
// this many steps
int falling_mesh_steps = FALLING_MESH_STEPS_INITIAL;

float capsule_push_scale = CAPSULE_PUSH_SCALE_INITIAL;

float camera_fall_height_scale = CAMERA_FALL_HEIGHT_SCALE_INITIAL;

// a frame starts a flash bolt at a chance of 1 in flash_bolt_odds, and another
// bolt at 1 in bolt_odds
unsigned int flash_bolt_odds = FLASH_BOLT_ODDS_INITIAL;

unsigned int bolt_odds = BOLT_ODDS_INITIAL;

#define FLASH_MODES 5
FlashMode flash_modes[FLASH_MODES] = {
#include "stage/piece/weather/flash_modes.inc"
};

// the flash bolts strike near, and the others far off. the others are never
// heard, since their wait is always 0
BoltRanges flash_bolt_ranges = {
#include "stage/piece/weather/flash_bolt_ranges.inc"
};

BoltRanges bolt_ranges = {
#include "stage/piece/weather/bolt_ranges.inc"
};

#define BOLT_CUES 6
BoltCue bolt_cues[BOLT_CUES] = {
#include "stage/piece/weather/bolt_cues.inc"
};

float unread_42c7e0 = BOLT_UNREAD_INITIAL;

#define BOLT_SOUNDS 3U
unsigned int bolt_sounds[BOLT_SOUNDS] = {
#include "stage/piece/weather/bolt_sounds.inc"
};

// the squared radius of the cylinder that swaying meshes land on, and the
// squared distance from its axis within which they slow
float sway_cylinder_radius_squared = SWAY_CYLINDER_RADIUS_SQUARED_INITIAL;

float sway_cylinder_slowing_radius_squared =
    SWAY_CYLINDER_SLOWING_RADIUS_SQUARED_INITIAL;

// system_state.frame_count when lightning_run last ran
int lightning_frame;

// the wind of all the weather, as weather_wind_step took it this frame and the
// streak steps since have scaled it
Vector weather_wind;

#define CAMERA_FALL_MESHES 120
FallingMesh camera_fall_meshes[CAMERA_FALL_MESHES];

StreakSet streaks_about_camera;

LightningFlash lightning_flash;

// by StreakBox.set
#define STREAK_BOXES 4
StreakSet streak_boxes[STREAK_BOXES];

LightningBolt bolts[BOLTS];

// by FallSet.row
#define FALL_SET_ROWS 4
#define FALL_SET_MESHES 20
FallingMesh fall_set_meshes[FALL_SET_ROWS][FALL_SET_MESHES];

#define CAMERA_SWAY_MESHES 20
SwayingMesh camera_sway_meshes[CAMERA_SWAY_MESHES];

// the flags of the weather that last ran
int weather_flags = 0;

// system_state.frame_count when weather_wind_step last read the wind
int weather_wind_frame;

void piece_streak_box_start(Stage *stage, int stage_index, int index)
{
    StreakBox *box = stage->pieces[index].streak_box;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
#ifdef NGB_ARM64
    ngb::refuse_record((Pack *)map_file, box, "streak box");
#endif
    if (!box->relocated) {
        if (box->has_weather) {
            box->weather_address += map_file_base();
        }
        box->settings_address += map_file_base();
        box->relocated = 1;
    }
    piece_store(stage->pieces, stage_index, index);
    piece->kind = PIECE_STREAK_BOX;
    StreakSet *set = &streak_boxes[box->set];
    set->count = box->count;
    set->points =
        (StreakPoint *)streak_entry(stage, STREAK_BOX_POINTS(box->set));
    set->motions =
        (StreakMotion *)streak_entry(stage, STREAK_BOX_MOTIONS(box->set));
    if (set->points && set->motions && box->start == 1) {
        if (box->has_weather) {
            lightning_prepare(stage->model, box->weather);
        }
        flash_reset();
        streaks_start(set, box->settings, box->placement.extent);
    }
}

void piece_streak_box_step(Stage *stage, int stage_index, int index)
{
    StreakBox *box = stage->pieces[index].streak_box;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (box->has_weather) {
        lightning_run(stage->model, box->weather);
    }
    if (!camera_sphere_visible(&box->sphere)) {
        return;
    }
    weather_wind_step();
    // @bug logic: all the weather shares this wind, which is taken afresh only
    // once a frame. so a later streak step scales it again, and meshes stepped
    // after this one drift in the scaled wind
    weather_wind.x *= box->settings->wind_scale[0];
    weather_wind.y *= box->settings->wind_scale[1];
    weather_wind.z *= box->settings->wind_scale[2];
    StreakSet *set = &streak_boxes[box->set];
    if (!set->points || !set->motions) {
        return;
    }
    if (!world_paused) {
        __declspec(align(16)) Matrix into;
        __declspec(align(16)) Matrix back;
        box_placement_matrix(&into, &box->placement);
        matrix_inverse_rigid(&back, &into);
        streaks_move(box->settings, set, box->placement.extent, &into, &back);
    }
    set->line_width = box->settings->line_width;
    streaks_queue(set);
}

void piece_streaks_start(Stage *stage, int stage_index, int index)
{
    StreakArea *area = stage->pieces[index].streaks;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
#ifdef NGB_ARM64
    area = piece->streaks =
        ngb::bind_record<streak_area_record>((Pack *)map_file, area);
#endif
    if (!area->relocated) {
        if (area->box_count) {
            area->boxes_address += map_file_base();
        }
        if (area->has_weather) {
            area->weather_address += map_file_base();
        }
        area->settings_address += map_file_base();
        area->relocated = 1;
    }
    piece_store(stage->pieces, stage_index, index);
    piece->kind = PIECE_STREAKS;
    streaks_about_camera.count = area->count;
    streaks_about_camera.points =
        (StreakPoint *)streak_entry(stage, STREAK_CAMERA_POINTS);
    streaks_about_camera.motions =
        (StreakMotion *)streak_entry(stage, STREAK_CAMERA_MOTIONS);
    if (streaks_about_camera.points && streaks_about_camera.motions &&
        area->start == 1) {
        if (area->has_weather) {
            lightning_prepare(stage->model, area->weather);
        }
        flash_reset();
        streaks_start(&streaks_about_camera, area->settings,
                      streaks_about_camera_size);
    }
}

#define STREAK_PRESET_SCENE 4

void piece_streaks_step(Stage *stage, int stage_index, int index)
{
    StreakArea *area = stage->pieces[index].streaks;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (area->has_weather) {
        lightning_run(stage->model, area->weather);
    }
    weather_wind_step();
    // @bug logic: the shared wind scaled, as in piece_streak_box_step
    weather_wind.x *= area->settings->wind_scale[0];
    weather_wind.y *= area->settings->wind_scale[1];
    weather_wind.z *= area->settings->wind_scale[2];
    if (streaks_about_camera.points && streaks_about_camera.motions) {
        if (scene_current == STREAK_PRESET_SCENE) {
            // the first preset that isn't over stands in for the settings. once
            // all are, the streaks neither move nor draw
            for (unsigned int i = 0; i < STREAK_PRESETS; i++) {
                StreakPreset *preset = &streak_presets[i];
                if (scene_clock > preset->last) {
                    continue;
                }
                if (scene_clock == preset->first && !world_paused) {
                    streaks_start(&streaks_about_camera, &preset->settings,
                                  streaks_about_camera_size);
                }
                streaks_move_about_camera(&streaks_about_camera,
                                          &preset->settings, area);
                return;
            }
        } else {
            streaks_move_about_camera(&streaks_about_camera, area->settings,
                                      area);
        }
    }
}

void piece_fall_set_start(Stage *stage, int stage_index, int index)
{
    FallSet *set = stage->pieces[index].fall_set;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
#ifdef NGB_ARM64
    ngb::refuse_record((Pack *)map_file, set, "fall set");
#endif
    piece_store(stage->pieces, stage_index, index);
    piece->kind = PIECE_FALL_SET;
    if (!set->relocated) {
        if (set->has_weather) {
            set->weather_address += map_file_base();
        }
        set->meshes_address += map_file_base();
        for (unsigned int i = 0; i < set->mesh_count; i++) {
            model_file_mesh_sphere_scale(stage->model->file, set->meshes[i],
                                         set->scale);
        }
        matrix_push_base();
        matrix_rotate_y(
            angle_from_degrees_by_reciprocal(set->source.angles[1]));
        matrix_rotate_x(
            angle_from_degrees_by_reciprocal(set->source.angles[0]));
        matrix_rotate_z(
            angle_from_degrees_by_reciprocal(set->source.angles[2]));
        matrix_transform_direction(&matrix_current, &set->source.normal.x,
                                   &axis_y.x);
        matrix_stack_pop();
        set->relocated = 1;
    }
    if (set->start != 1) {
        return;
    }
    if (set->has_weather) {
        lightning_prepare(stage->model, set->weather);
    }
    flash_reset();
    weather_wind_step();
    FallingMesh *row = fall_set_meshes[set->row];
    Vector drift;
    vector_scale(&drift, &weather_wind, FALL_WIND_SCALE);
    __declspec(align(16)) Matrix turn;
    matrix_turn_up_against_fall(&turn, &drift);
    for (unsigned int i = 0; i < set->count; i++) {
        falling_mesh_start(&row[i], &turn, &set->source, set->scale);
    }
}

void piece_fall_set_step(Stage *stage, int stage_index, int index)
{
    FallSet *set = stage->pieces[index].fall_set;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (set->has_weather) {
        lightning_run(stage->model, set->weather);
    }
    if (!camera_sphere_visible(&set->sphere)) {
        return;
    }
    weather_wind_step();
    FallingMesh *row = fall_set_meshes[set->row];
    Vector drift;
    vector_scale(&drift, &weather_wind, FALL_WIND_SCALE);
    __declspec(align(16)) Matrix turn;
    matrix_turn_up_against_fall(&turn, &drift);
    if (!world_paused) {
        for (unsigned int i = 0; i < set->count; i++) {
            falling_mesh_step(set, &drift, &row[i], &turn);
        }
    }
    float alpha =
        ((weather_flags & WEATHER_BLEND) ? lightning_flash.scale : 1.0F) *
        FALL_ALPHA;
    for (unsigned int i = 0; i < set->count; i++) {
        falling_mesh_draw(set, &row[i], stage->model, alpha);
    }
}

void piece_camera_fall_start(Stage *stage, int stage_index, int index)
{
    CameraFall *fall = stage->pieces[index].camera_fall;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
#ifdef NGB_ARM64
    ngb::refuse_record((Pack *)map_file, fall, "camera fall");
#endif
    piece_store(stage->pieces, stage_index, index);
    piece->kind = PIECE_CAMERA_FALL;
    if (!fall->relocated) {
        if (fall->has_weather) {
            fall->weather_address += map_file_base();
        }
        fall->meshes_address += map_file_base();
        for (unsigned int i = 0; i < fall->mesh_count; i++) {
            model_file_mesh_sphere_scale(stage->model->file, fall->meshes[i],
                                         fall->scale);
        }
        fall->relocated = 1;
    }
    if (fall->start != 1) {
        return;
    }
    if (fall->has_weather) {
        lightning_prepare(stage->model, fall->weather);
    }
    flash_reset();
    weather_wind_step();
    Vector drift;
    __declspec(align(16)) Matrix turn;
    vector_scale(&drift, &weather_wind, FALL_WIND_SCALE);
    matrix_turn_up_against_fall(&turn, &drift);
    for (unsigned int i = 0; i < fall->count; i++) {
        falling_mesh_start_about_camera(&camera_fall_meshes[i], &turn,
                                        &fall->capsule, fall->scale);
    }
}

// advance the falling particle's mesh animation and rotation
static inline void falling_mesh_turn(FallingMesh *falling,
                                     unsigned int mesh_count)
{
    if (--falling->mesh_countdown == 0) {
        if (++falling->mesh >= mesh_count) {
            falling->mesh = 0;
        }
        falling->mesh_countdown = falling_mesh_steps;
    }
    falling->turn += falling->spin;
}

void piece_camera_fall_step(Stage *stage, int stage_index, int index)
{
    CameraFall *fall = stage->pieces[index].camera_fall;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (fall->has_weather) {
        lightning_run(stage->model, fall->weather);
    }
    weather_wind_step();
    Vector drift;
    __declspec(align(16)) Matrix turn;
    vector_scale(&drift, &weather_wind, FALL_WIND_SCALE);
    matrix_turn_up_against_fall(&turn, &drift);
    if (!world_paused) {
        for (unsigned int i = 0; i < fall->count; i++) {
            FallingMesh *falling = &camera_fall_meshes[i];
            falling->position.x += (falling->speed[0] + drift.x) * frame_step;
            falling->position.y += (falling->speed[1] + drift.y) * frame_step;
            falling->position.z += (falling->speed[2] + drift.z) * frame_step;
            Vector offset;
            vector_subtract(&offset, &falling->position, &camera.position);
            offset.y *= camera_fall_height_scale;
            if (vector_dot_inline(&offset, &offset) >
                camera_fall_reach * camera_fall_reach) {
                falling_mesh_start_about_camera(falling, &turn, &fall->capsule,
                                                fall->scale);
            } else {
                capsule_push_out(&falling->position, &fall->capsule);
                falling_mesh_turn(falling, fall->mesh_count);
            }
        }
    }
    FallingMesh *drawn = camera_fall_meshes;
    float alpha =
        ((weather_flags & WEATHER_BLEND) ? lightning_flash.scale : 1.0F) *
        FALL_ALPHA;
    for (unsigned int i = 0; i < fall->count; i++, drawn++) {
        falling_mesh_draw_about_camera(drawn, stage->model, fall->meshes,
                                       alpha);
    }
}

void piece_camera_sway_start(Stage *stage, int stage_index, int index)
{
    CameraSway *sway = stage->pieces[index].camera_sway;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(stage->pieces, stage_index, index);
    piece->kind = PIECE_CAMERA_SWAY;
#ifdef NGB_ARM64
    sway = piece->camera_sway =
        ngb::bind_record<camera_sway_record>((Pack *)map_file, sway);
#endif
    if (!sway->relocated) {
        if (sway->has_weather) {
            sway->weather_address += map_file_base();
        }
        sway->meshes_address += map_file_base();
        for (unsigned int i = 0; i < sway->mesh_count; i++) {
            model_file_mesh_sphere_scale(stage->model->file, sway->meshes[i],
                                         sway->scale);
        }
        sway->relocated = 1;
    }
    if (sway->start != 1) {
        return;
    }
    if (sway->has_weather) {
        lightning_prepare(stage->model, sway->weather);
    }
    flash_reset();
    weather_wind_step();
    Vector drift;
    __declspec(align(16)) Matrix turn;
    vector_scale(&drift, &weather_wind, FALL_WIND_SCALE);
    matrix_turn_up_against_fall(&turn, &drift);
    for (unsigned int i = 0; i < sway->count; i++) {
        swaying_mesh_start(&camera_sway_meshes[i], &turn, sway->scale,
                           sway->height);
    }
}

// a swaying mesh that falls onto a cylinder along x slows, then lies on its
// top. the cylinder's axis is at this y and at a z of 0
#define SWAY_CYLINDER_HEIGHT 10.0F
#define SWAY_CYLINDER_HALF_WIDTH 30.0F // the furthest z it holds a mesh at
#define SWAY_CYLINDER_SLOWING 0.9F
// a swaying mesh starts again once it is farther from the camera than this
#define SWAY_REACH 35.0F

void piece_camera_sway_step(Stage *stage, int stage_index, int index)
{
    CameraSway *sway = stage->pieces[index].camera_sway;
    StagePiece *piece = &stage->pieces[index];
    if (!piece->used) {
        return;
    }
    if (sway->has_weather) {
        lightning_run(stage->model, sway->weather);
    }
    weather_wind_step();
    Vector drift;
    __declspec(align(16)) Matrix turn;
    vector_scale(&drift, &weather_wind, FALL_WIND_SCALE);
    matrix_turn_up_against_fall(&turn, &drift);
    if (!world_paused) {
        for (unsigned int i = 0; i < sway->count; i++) {
            SwayingMesh *swaying = &camera_sway_meshes[i];
            swaying->position.x += (swaying->speed[0] + drift.x) * frame_step;
            swaying->position.y += (swaying->speed[1] + drift.y) * frame_step;
            swaying->position.z += (swaying->speed[2] + drift.z) * frame_step;
            swaying->speed[2] += swaying->sway;
            Vector axis_point;
            vector_set_xyz(&axis_point, swaying->position.x,
                           SWAY_CYLINDER_HEIGHT, 0.0F);
            // the first test always passes: a y speed stays below 0
            if (swaying->speed[1] < 0.0F &&
                float_abs(swaying->position.z) < SWAY_CYLINDER_HALF_WIDTH) {
                float distance =
                    vector_distance_squared(&swaying->position, &axis_point);
                if (distance < sway_cylinder_radius_squared) {
                    swaying->position.y =
                        sqrtf(sway_cylinder_radius_squared -
                              swaying->position.z * swaying->position.z) +
                        SWAY_CYLINDER_HEIGHT;
                } else if (distance < sway_cylinder_slowing_radius_squared) {
                    swaying->speed[1] *= SWAY_CYLINDER_SLOWING;
                }
            }
            Vector offset;
            vector_subtract(&offset, &swaying->position, &camera.position);
            if (vector_dot_inline(&offset, &offset) > SWAY_REACH * SWAY_REACH) {
                swaying_mesh_start(swaying, &turn, sway->scale, sway->height);
            } else {
                swaying_mesh_step(swaying, sway->mesh_count);
            }
        }
    }
    float alpha =
        ((weather_flags & WEATHER_BLEND) ? lightning_flash.scale : 1.0F) *
        FALL_ALPHA;
    for (unsigned int i = 0; i < sway->count; i++) {
        SwayingMesh *swaying = &camera_sway_meshes[i];
        // @hack redundant: recompute the same facing for each mesh
        Vector facing;
        vector_subtract(&facing, &camera.target, &camera.position);
        Vector offset;
        vector_subtract(&offset, &swaying->position, &camera.position);
        if (vector_dot_inline(&facing, &offset) > 0.0F) {
            swaying_mesh_draw(stage->model, swaying, sway->meshes, alpha);
        }
    }
}

void piece_lightning_start(StagePiece *pieces, int stage_index, int index)
{
    WeatherSettings *settings = pieces[index].weather;
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    piece_store(pieces, stage_index, index);
    piece->kind = PIECE_LIGHTNING;
    // pieces is its Stage's first member
    lightning_prepare(((Stage *)pieces)->model, settings);
}

void piece_lightning_step(StagePiece *pieces, int stage_index, int index)
{
    StagePiece *piece = &pieces[index];
    if (!piece->used) {
        return;
    }
    lightning_run(((Stage *)pieces)->model, piece->weather);
}

#define WEATHER_WIND_SCALE_X 10.0F
#define WEATHER_WIND_SCALE_YZ 5.0F

void weather_wind_step(void)
{
    if (weather_wind_frame == system_state.frame_count) {
        return;
    }
    weather_wind_frame = system_state.frame_count;
    Vector sample;
    wind_read_newest_inline(&sample);
    weather_wind.x = sample.x * WEATHER_WIND_SCALE_X;
    weather_wind.y = sample.y * WEATHER_WIND_SCALE_YZ;
    weather_wind.z = sample.z * WEATHER_WIND_SCALE_YZ;
}

#define FALL_SPEED 0.15F
#define FALL_SLOW_SIDE_ODDS 20

void falling_speed_pick(float *speed)
{
    if (rand() % FALL_SLOW_SIDE_ODDS == 0) {
        speed[0] =
            random_fraction() * (FALL_SIDE_SPEED / 2) + FALL_SIDE_SPEED / 4;
        speed[1] = -FALL_SPEED - random_fraction() * FALL_SPEED;
        speed[2] =
            random_fraction() * (FALL_SIDE_SPEED / 2) + FALL_SIDE_SPEED / 4;
    } else {
        speed[0] = FALL_SIDE_SPEED;
        speed[1] = -FALL_SPEED - random_fraction() * FALL_SPEED;
        speed[2] = FALL_SIDE_SPEED;
    }
}

// @hack spelling: random_up_to takes limit by address. random_fraction() *
// limit needs no pointer
static inline float random_up_to(const float *limit)
{
    float value = random_fraction();
    value *= *limit;
    return value;
}

void streak_start(const StreakSettings *settings, StreakPoint *point,
                  StreakMotion *motion, const float *size)
{
    point->head[0] = random_up_to(&size[0]);
    point->head[1] = random_up_to(&size[1]);
    point->head[2] = random_up_to(&size[2]);
    motion->step[0] = settings->step[0];
    motion->step[1] = random_up_to(&settings->step[1]) + settings->step[1];
    motion->step[2] = settings->step[2];
    motion->speed =
        RANDOM_RANGE(settings->speed_range[0], settings->speed_range[1]);
    motion->trail =
        RANDOM_RANGE(settings->trail_range[0], settings->trail_range[1]);
    floats3_copy(point->tail, point->head);
}

void streaks_start(StreakSet *set, const StreakSettings *settings,
                   const float *size)
{
    StreakPoint *point = set->points;
    StreakMotion *motion = set->motions;
    for (unsigned int i = 0; i < set->count; i++, point++, motion++) {
        streak_start(settings, point, motion, size);
    }
}

void point_wrap_in_box(float *point, const Matrix *into, const Matrix *back,
                       const float *size)
{
    matrix_transform_point(into, point, point);
    point[0] -= (float)((int)point[0] / (int)size[0]) * size[0];
    point[1] -= (float)((int)point[1] / (int)size[1]) * size[1];
    point[2] -= (float)((int)point[2] / (int)size[2]) * size[2];
    if (point[0] < 0.0F) {
        point[0] += size[0];
    }
    if (point[1] < 0.0F) {
        point[1] += size[1];
    }
    if (point[2] < 0.0F) {
        point[2] += size[2];
    }
    matrix_transform_point(back, point, point);
}

// hide each streak whose head is in a box, by putting its tail there too
void streaks_hide_in_boxes(unsigned int count, BoxPlacement *boxes,
                           unsigned int point_count, StreakPoint *points)
{
    BoxPlacement *box = boxes;
    for (unsigned int i = 0; i < count; i++, box++) {
        __declspec(align(16)) Matrix into;
        box_placement_matrix(&into, box);
        StreakPoint *point = points;
        for (unsigned int j = 0; j < point_count; j++, point++) {
            Vector at;
            point_transform_inline(&at.x, &point->head[0], &into);
            if (at.x >= 0.0F && at.x <= box->extent[0] && at.y >= 0.0F &&
                at.y <= box->extent[1] && at.z >= 0.0F &&
                at.z <= box->extent[2]) {
                floats3_copy(point->tail, &point->head[0]);
            }
        }
    }
}

// pack the streak head alpha into the high byte of a D3DCOLOR.
// a flash scale other than 1 overrides the supplied alpha during blending
int streak_alpha(float alpha)
{
    float scale =
        (weather_flags & WEATHER_BLEND) ? lightning_flash.scale : 1.0F;
    // @hack spelling: level takes scale, then scale * alpha when scale is 1.0F.
    // one assignment of scale == 1.0F ? alpha : scale covers both
    //
    // @bug logic: the flash's scale replaces alpha here, but it multiplies the
    // alpha of the falling meshes. a flash therefore dims a streak whose alpha
    // is above the scale
    float level = scale;
    if (scale == 1.0F) {
        level = scale * alpha;
    }
    return (int)(streak_alpha_scale * level * 0.5F) << 24;
}

#define STREAKS_ORDER 0x19

void streaks_queue(StreakSet *set)
{
    DrawItem item;
    item.argument = (DrawArgument)set;
    item.function = DRAW_CALLBACK(streaks_draw);
    item.key.order = STREAKS_ORDER;
    draw_queue_add(DRAW_GROUP_FRAME, &item, DRAW_MIDDLE);
}

// draw the streaks as untextured lines added to the screen by their alpha. it
// puts back the line width, the antialiasing and the vertex blend, and leaves
// lighting and fog on. z writes, blending and the texture stages are left
// off
void streaks_draw(StreakSet *set)
{
    unsigned int width = state_cache.render_states[D3DRS_LINEWIDTH];
    unsigned int antialias = state_cache.render_states[D3DRS_EDGEANTIALIAS];
    unsigned int blend = state_cache.render_states[D3DRS_VERTEXBLEND];
    render_state_set_cached_inline(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached_inline(D3DRS_DESTBLEND, D3DBLEND_ONE);
    // set the world even where state_cache holds matrix_current's address,
    // since its contents change
    matrix_push_base();
    state_cache.transforms[D3DTS_WORLD] = &matrix_current;
    D3DDevice::SetTransform(D3DTS_WORLD, (const D3DMATRIX *)&matrix_current);
    matrix_pop(1);
    for (unsigned int stage = 0; stage < D3DTSS_MAXSTAGES; stage++) {
        texture_set_cached(stage, 0);
        texture_stage_state_set_cached_inline(stage, D3DTSS_COLOROP,
                                              D3DTOP_DISABLE);
        texture_stage_state_set_cached_inline(stage, D3DTSS_ALPHAOP,
                                              D3DTOP_DISABLE);
    }
    render_state_set_cached_inline(D3DRS_ZENABLE, D3DZB_TRUE);
    render_state_set_cached_inline(D3DRS_ZWRITEENABLE, 0);
    render_state_set_cached_inline(D3DRS_LIGHTING, 0);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 1);
    render_state_set_cached_inline(D3DRS_LINEWIDTH, set->line_width);
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, 1);
    render_state_set_cached_inline(D3DRS_VERTEXBLEND, D3DVBF_DISABLE);
    vertex_shader_set_cached_inline(D3DFVF_XYZ | D3DFVF_DIFFUSE);
    D3DDevice_DrawVerticesUP(D3DPT_LINELIST, set->count * 2, set->points,
                             sizeof(StreakPoint) / 2);
    render_state_set_cached_inline(D3DRS_LIGHTING, 1);
    render_state_set_cached_inline(D3DRS_FOGENABLE, 1);
    render_state_set_cached_inline(D3DRS_ALPHABLENDENABLE, 0);
    render_state_set_cached_inline(D3DRS_LINEWIDTH, width);
    render_state_set_cached_inline(D3DRS_EDGEANTIALIAS, antialias);
    render_state_set_cached(D3DRS_VERTEXBLEND, blend);
    render_state_set_cached(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    render_state_set_cached(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
}

#define STREAK_WHITE 0xffffff

// step the set's streaks in the wind. into, back and size are as
// point_wrap_in_box takes them
void streaks_move(StreakSettings *settings, StreakSet *set, const float *size,
                  const Matrix *into, const Matrix *back)
{
    float head_color = bits_float(streak_alpha(settings->alpha) | STREAK_WHITE);
    float tail_color = bits_float(STREAK_WHITE);
    StreakPoint *point = set->points;
    StreakMotion *motion = set->motions;
    for (unsigned int i = 0; i < set->count; i++, point++, motion++) {
        point_wrap_in_box(&point->head[0], into, back, size);
        Vector last;
        last.x = point->head[0];
        last.y = point->head[1];
        last.z = point->head[2];
        point->head[0] =
            motion->speed * weather_wind.x + motion->step[0] + last.x;
        point->head[1] =
            motion->speed * weather_wind.y + motion->step[1] + last.y;
        point->head[2] =
            motion->speed * weather_wind.z + motion->step[2] + last.z;
        point->tail[0] = (last.x - point->head[0]) * motion->trail + last.x;
        point->tail[1] = (last.y - point->head[1]) * motion->trail + last.y;
        point->tail[2] = (last.z - point->head[2]) * motion->trail + last.z;
        point->head_color = head_color;
        point->tail_color = tail_color;
    }
}

// set *matrix to take a point of the world into the placement's box
void box_placement_matrix(Matrix *matrix, const BoxPlacement *placement)
{
    matrix_base_get(matrix);
    matrix_rotate_z_angle_in(matrix,
                             angle_from_degrees_negated(placement->angles[2]));
    matrix_rotate_x_angle_in(matrix,
                             angle_from_degrees_negated(placement->angles[0]));
    matrix_rotate_y_angle_in(matrix,
                             angle_from_degrees_negated(placement->angles[1]));
    float z = -placement->position[2];
    float y = -placement->position[1];
    float x = -placement->position[0];
    matrix_translate_xyz_in(x, y, z, matrix);
}

// how far left of the line of sight, and below it, the box about the camera
// begins
#define STREAKS_ABOUT_CAMERA_CORNER 15.0F

void streaks_move_about_camera(StreakSet *set, StreakSettings *settings,
                               StreakArea *area)
{
    if (!world_paused) {
        __declspec(align(16)) Matrix into;
        __declspec(align(16)) Matrix back;
        matrix_base_get(&into);
        into._41 = STREAKS_ABOUT_CAMERA_CORNER;
        into._42 = STREAKS_ABOUT_CAMERA_CORNER;
        matrix_product(&into, &camera_matrices.view, &into);
        matrix_inverse_rigid(&back, &into);
        streaks_move(settings, set, streaks_about_camera_size, &into, &back);
        streaks_hide_in_boxes(area->box_count, area->boxes, set->count,
                              set->points);
    }
    set->line_width = settings->line_width;
    streaks_queue(set);
}

// a bolt draws its meshes stretched, so their spheres are widened to this
#define BOLT_MESH_RADIUS 320.0F

void lightning_prepare(Model *model, WeatherSettings *settings)
{
    if (settings->prepared) {
        return;
    }
    model_file_mesh_radius_set(model->file, BOLT_SECOND_MESH, BOLT_MESH_RADIUS);
    model_file_mesh_radius_set(model->file, BOLT_FIRST_MESH, BOLT_MESH_RADIUS);
    model_file_mesh_radius_set(model->file, BOLT_FIRST_MESH + 1,
                               BOLT_MESH_RADIUS);
    settings->prepared = 1;
    flash_reset();
    bolts_reset();
}

#define BOLT_CUE_SCENE 0x42

void lightning_run(Model *model, WeatherSettings *settings)
{
    if (chapter_screen_state != CHAPTER_SCREEN_IDLE) {
        return;
    }
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_ITEM && unit->kind == ITEM_DA_STAMP) {
            return;
        }
    }
    if (lightning_frame == system_state.frame_count) {
        return;
    }
    lightning_frame = system_state.frame_count;
    if (!world_paused) {
        weather_flags = settings->flags;
        if (scene_current == BOLT_CUE_SCENE) {
            bolts_start_cued(&lightning_flash);
        } else {
            bolts_start_random(&lightning_flash, settings->flags);
        }
        flash_step(&lightning_flash);
        if ((settings->flags & WEATHER_BLEND) && !scene_is_playing()) {
            lightning_blend(&lightning_flash, settings);
        }
        bolts_step(&settings->bolt_drift);
    }
    if ((settings->flags & WEATHER_BOLTS) ||
        scene_current == BOLTS_DRAWN_SCENE) {
        bolts_draw(model);
    }
}

#define BOLT_LIFE 47 // the frames a bolt lasts

void bolt_start(const BoltRanges *ranges, LightningBolt *bolt)
{
    bolt_point_pick(&bolt->position, ranges);
    bolt->scale_x = (ranges->scale_x[1] - ranges->scale_x[0]) *
                        (rand() / (RAND_MAX + 1.0F)) +
                    ranges->scale_x[0];
    bolt->scale_y = RANDOM_RANGE(ranges->scale_y[0], ranges->scale_y[1]);
    if (rand() % 2 == 0) {
        bolt->scale_x *= -1.0F;
    }
    bolt->alpha = 1.0F;
    bolt->second_alpha = 1.0F;
    bolt->sound = bolt_sounds[rand() % BOLT_SOUNDS];
    bolt->wait = rand() % (ranges->wait[1] - ranges->wait[0]) + ranges->wait[0];
    bolt->life = BOLT_LIFE;
    bolt->mesh = rand() % BOLT_MESHES + BOLT_FIRST_MESH;
    bolt->pull = ranges->pull;
}

void bolts_reset(void)
{
    for (unsigned int i = 0; i < BOLTS; i++) {
        bolts[i].wait = 0;
        bolts[i].life = 0;
    }
}

// a bolt blinks until it has this long left, then fades
#define BOLT_FADE_FRAMES 39
#define BOLT_MESH_FADE_FRAMES 33 // fade time of the main bolt mesh

void bolts_step(const Vector *drift)
{
    LightningBolt *bolt = bolts;
    for (int i = 0; i < BOLTS; i++, bolt++) {
        if (bolt->wait > 0 && --bolt->wait == 0 &&
            scene_current != BOLTS_DRAWN_SCENE) {
            vector_subtract(&bolt->point, &bolt->position, &camera.position);
            vector_scale(&bolt->point, &bolt->point, bolt->pull);
            vector_add(&bolt->point, &camera.position, &bolt->point);
            unsigned int sound = bolt->sound;
            if (sound != SOUND_NONE) {
                if (sound >= SOUND_STREAM) {
                    stream_sound_play(sound - SOUND_STREAM, &bolt->point);
                } else {
                    bank_sound_start_at(sound, SOUND_NO_UNIT, 0, &bolt->point);
                }
            }
        }
        if (bolt->life <= 0) {
            continue;
        }
        bolt->life--;
        vector_add(&bolt->position, &bolt->position, drift);
        short life = bolt->life;
        if (life > BOLT_FADE_FRAMES) {
            if (life % (2 * BLINK_HALF_FRAMES) < BLINK_HALF_FRAMES) {
                bolt->alpha = 0.0F;
                bolt->second_alpha = 0.0F;
            } else {
                bolt->alpha = 1.0F;
                bolt->second_alpha = 1.0F;
            }
            continue;
        }
        const float fade[2] = {1.0F, 0.0F};
        // @hack type: the frames gone are cast to unsigned int before float for
        // both meshes. (float) alone skips the first cast
        float second_gone =
            (float)(unsigned int)(BOLT_FADE_FRAMES - bolt->life) *
            (1.0F / BOLT_FADE_FRAMES);
        bolt->second_alpha =
            ease_power(EASE_POWER_LINE, (((second_gone * second_gone))), fade);
        float mesh_gone = (float)(unsigned int)(BOLT_FADE_FRAMES - life) *
                          (1.0F / BOLT_MESH_FADE_FRAMES);
        if (mesh_gone > 1.0F) {
            mesh_gone = 1.0F;
        } else if (mesh_gone < 0.0F) {
            mesh_gone = 0.0F;
        }
        bolt->alpha = ease_power(EASE_POWER_LINE, sqrt(mesh_gone), fade);
    }
}

static inline void toward_camera_y_set(Vector *toward)
{
    toward->y = camera.position.y - matrix_current.m[13];
}

// limit the second bolt mesh to a cone around world y. above the cone, lower
// the mesh to the cone surface and move it toward the camera. greater excess
// height shrinks it further
#define BOLT_CONE_TOP 843.19F
// the cone's height for each unit from the axis
#define BOLT_CONE_SLOPE (-0.3153F)
#define BOLT_SECOND_NEARER 150.0F
#define BOLT_SECOND_FLATTENING 0.1F
#define BOLT_SECOND_FLAT_LEAST 0.05F // shrunk below this, it isn't drawn

void bolts_draw(Model *model)
{
    PassStates *states = pass_states_cull_none();
    if (!states) {
        return;
    }
    matrix_stack_push();
    for (LightningBolt *bolt = bolts; bolt < bolts + BOLTS; bolt++) {
        if (!bolt->life) {
            continue;
        }
        matrix_load_base();
        const float *offset = &bolt->position.x;
        float z = offset[2];
        float y = offset[1];
        float x = offset[0];
        float *m = matrix_current.m;
        float x0 = m[0] * x;
        float y0 = m[4] * y;
        float z0 = m[8] * z;
        m[12] = (x0 + z0) + y0 + m[12];
        m++;
        float x1 = m[0] * x;
        float y1 = m[4] * y;
        float z1 = m[8] * z;
        m[12] = (x1 + z1) + y1 + m[12];
        m++;
        float x2 = m[0] * x;
        float y2 = m[4] * y;
        float z2 = m[8] * z;
        m[12] = (x2 + z2) + y2 + m[12];
        matrix_rotate_y(camera.angle_y);
        matrix_scale_xy_in(&matrix_current, bolt->scale_x, bolt->scale_y);
        mesh_queue(model, states, bolt->mesh, &matrix_current, bolt->alpha,
                   DRAW_GROUP_FRAME);
        if (!bolt->draws_second) {
            continue;
        }
        float cone_height = (sqrt(bolt->position.x * bolt->position.x +
                                  bolt->position.z * bolt->position.z) *
                             BOLT_CONE_SLOPE) +
                            BOLT_CONE_TOP;
        if (bolt->position.y > cone_height) {
            matrix_current.m[13] = cone_height;
            Vector toward;
            toward.x = camera.position.x - matrix_current.m[12];
            toward_camera_y_set(&toward);
            toward.z = camera.position.z - matrix_current.m[14];
            vector_set_length(&toward, &toward, BOLT_SECOND_NEARER);
            matrix_move(&toward.x);
            float flat = 1.0F - (bolt->position.y - matrix_current.m[13]) /
                                    bolt->scale_y * BOLT_SECOND_FLATTENING;
            if (flat >= BOLT_SECOND_FLAT_LEAST) {
                matrix_scale(flat, flat, 1.0F);
                mesh_queue(model, states, BOLT_SECOND_MESH, &matrix_current,
                           bolt->second_alpha, DRAW_GROUP_FRAME);
            }
        } else {
            mesh_queue(model, states, BOLT_SECOND_MESH, &matrix_current,
                       bolt->second_alpha, DRAW_GROUP_FRAME);
        }
    }
    matrix_stack_pop();
}

#define WEATHER_BLEND_NONE (-1)

#define LIGHTNING_STAGE_PASS 0
#define LIGHTNING_UNIT_PASS 1
#define LIGHTNING_PASSES 2
#define LIGHTNING_DIRECTION_LIGHT 2

// blend lighting and fog at the flash level. FLASH_BLINK dims ambient light.
// only the third directional light changes orientation. if a requested
// lighting table is missing the early return also skips fog
void lightning_blend(LightningFlash *flash, WeatherSettings *settings)
{
    float level = flash->level;
    float rest = 1.0F - level;
    if (settings->lighting_to != WEATHER_BLEND_NONE) {
        LightingFile *file = (LightingFile *)map_sections[MAP_SECTION_LIGHTING];
        if (!file || !file->sets) {
            return;
        }
        LightingSet *to;
        LightingSet *from;
        LightingSet *toward;
        for (unsigned int pass = 0; pass < LIGHTNING_PASSES; pass++) {
            switch (pass) {
            case LIGHTNING_STAGE_PASS:
                to = &file->sets[settings->lighting_to];
                from = &file->sets[settings->lighting_from];
                toward = &file->sets[settings->lighting_toward];
                break;
            case LIGHTNING_UNIT_PASS:
                to = &file->unit_sets[settings->lighting_to];
                from = &file->unit_sets[settings->lighting_from];
                toward = &file->unit_sets[settings->lighting_toward];
                break;
            }
            if (flash->mode.kind == FLASH_BLINK) {
                to->ambient[0] = from->ambient[0] * rest;
                to->ambient[1] = from->ambient[1] * rest;
                to->ambient[2] = from->ambient[2] * rest;
            } else {
                to->ambient[0] =
                    from->ambient[0] * rest + toward->ambient[0] * level;
                to->ambient[1] =
                    from->ambient[1] * rest + toward->ambient[1] * level;
                to->ambient[2] =
                    from->ambient[2] * rest + toward->ambient[2] * level;
            }
            DirectionalLight *to_light = to->lights;
            DirectionalLight *from_light = from->lights;
            DirectionalLight *toward_light = toward->lights;
            for (int i = 0; i < LIGHTING_SET_LIGHTS;
                 i++, to_light++, from_light++, toward_light++) {
                to_light->color[0] = from_light->color[0] * rest +
                                     toward_light->color[0] * level;
                to_light->color[1] = from_light->color[1] * rest +
                                     toward_light->color[1] * level;
                to_light->color[2] = from_light->color[2] * rest +
                                     toward_light->color[2] * level;
                if (i == LIGHTNING_DIRECTION_LIGHT) {
                    to_light->tilt = toward_light->tilt;
                    to_light->turn = toward_light->turn;
                }
            }
        }
        lighting_move_start(settings->lighting_to, 0);
    }
    if (settings->fog_to == WEATHER_BLEND_NONE) {
        return;
    }
    FogFile *fog_file = (FogFile *)map_sections[MAP_SECTION_FOG];
    if (!fog_file || !fog_file->fogs) {
        return;
    }
    Fog *to = &fog_file->fogs[settings->fog_to];
    Fog *from = &fog_file->fogs[settings->fog_from];
    Fog *toward = &fog_file->fogs[settings->fog_toward];
    to->color[0] = from->color[0] * rest + toward->color[0] * level;
    to->color[1] = from->color[1] * rest + toward->color[1] * level;
    to->color[2] = from->color[2] * rest + toward->color[2] * level;
    to->start = from->start * rest + toward->start * level;
    to->end = from->end * rest + toward->end * level;
    fog_change_ask(settings->fog_to, 0);
}

// start the flash of flash_modes[index]
static inline void flash_mode_set(LightningFlash *flash, int index)
{
    flash->mode = flash_modes[index];
    flash->left = flash->mode.frames;
}

#define FLASH_BOLT_FLASH 4 // a flash bolt's flash, in flash_modes
// ordinary bolts have a 1 in BOLT_FLASH_ODDS chance to flash using one of
// the first BOLT_FLASHES modes
#define BOLT_FLASH_ODDS 5
#define BOLT_FLASHES 4
#define FLASH_KIND_KEPT 3 // not a FlashKind, so any flash can be replaced

void bolts_start_random(LightningFlash *flash, int flags)
{
    // @hack redundant: an ITEM_DA_STAMP looked for again, where lightning_run
    // has just found none
    Unit *unit = units;
    for (unsigned int i = 0; i < UNITS; i++, unit++) {
        if (unit->family == UNIT_ITEM && unit->kind == ITEM_DA_STAMP) {
            return;
        }
    }
    if (rand() % flash_bolt_odds == 0) {
        for (unsigned int k = 0; k < BOLTS; k++) {
            if (bolts[k].life) {
                continue;
            }
            bolt_start(&flash_bolt_ranges, &bolts[k]);
            bolts[k].draws_second = 1;
            flash_mode_set(flash, FLASH_BOLT_FLASH);
            if (flags & WEATHER_BOLTS) {
                screen_shade_track_add(FLASH_SHADE_PRESET, FLASH_SHADE_RISE,
                                       FLASH_SHADE_HOLD, FLASH_SHADE_FALL);
                bank_sound_start(FLASH_SOUND, SOUND_NO_UNIT);
            }
            break;
        }
    }
    if (rand() % bolt_odds == 0) {
        for (unsigned int k = 0; k < BOLTS; k++) {
            if (bolts[k].life) {
                continue;
            }
            bolt_start(&bolt_ranges, &bolts[k]);
            bolts[k].draws_second = 1;
            if (rand() % BOLT_FLASH_ODDS == 0 &&
                flash->mode.kind != FLASH_KIND_KEPT) {
                flash_mode_set(flash, rand() % BOLT_FLASHES);
            }
            return;
        }
    }
}

void bolts_start_cued(LightningFlash *flash)
{
    for (unsigned int i = 0; i < BOLT_CUES; i++) {
        if (scene_clock != bolt_cues[i].time) {
            continue;
        }
        for (unsigned int k = 0; k < BOLTS; k++) {
            if (bolts[k].life) {
                continue;
            }
            bolts[k] = bolt_cues[i].bolt;
            flash_mode_set(flash, bolt_cues[i].mode);
            screen_shade_track_add(FLASH_SHADE_PRESET, FLASH_SHADE_RISE,
                                   FLASH_SHADE_HOLD, FLASH_SHADE_FALL);
            bank_sound_start(FLASH_SOUND, SOUND_NO_UNIT);
            break;
        }
    }
}

// resting flashes have zero frames left. keep a nonzero duration for the
// division in flash_step
#define FLASH_REST_FRAMES 180

void flash_reset(void)
{
    // @hack spelling: flash_reset sets fields out of order. the stores could
    // follow declaration order
    lightning_flash.level = 0.0F;
    lightning_flash.mode.frames = FLASH_REST_FRAMES;
    lightning_flash.mode.kind = FLASH_BLINK;
    lightning_flash.left = 0;
    lightning_flash.scale = 1.0F;
}

#define FLASH_BLINK_FRAMES 10 // how long FLASH_BLINK blinks for
#define FLASH_BLINK_DIM_FRAMES 5
#define FLASH_DIM_LEVEL 0.8F
#define FLASH_FADE_LEVEL 0.5F
#define FLASH_SCALE 1.75F // the most a flash adds to its scale

void flash_step(LightningFlash *flash)
{
    float level;
    switch (flash->mode.kind) {
    case FLASH_BLINK:
        if (flash->left > flash->mode.frames - FLASH_BLINK_FRAMES) {
            level = flash->left % (2 * BLINK_HALF_FRAMES) < BLINK_HALF_FRAMES
                        ? 0.0F
                        : 1.0F;
        } else {
            level = (float)flash->left / (float)flash->mode.frames;
        }
        break;
    case FLASH_BLINK_DIM:
        if (flash->left > flash->mode.frames - FLASH_BLINK_DIM_FRAMES) {
            level = flash->left % (2 * BLINK_HALF_FRAMES) < BLINK_HALF_FRAMES
                        ? 0.0F
                        : FLASH_DIM_LEVEL;
        } else {
            level = (float)flash->left / (float)flash->mode.frames *
                    FLASH_DIM_LEVEL;
        }
        break;
    default:
        level =
            (float)flash->left / (float)flash->mode.frames * FLASH_FADE_LEVEL;
        break;
    }
    flash->level = level;
    float factor;
    switch (flash->mode.kind) {
    case FLASH_BLINK:
        factor = 1.0F;
        break;
    case FLASH_BLINK_DIM:
        factor = 1.0F;
        break;
    case FLASH_FADE:
        factor = 0.5F;
        break;
    }
    flash->scale = (float)flash->left / (float)flash->mode.frames *
                       (factor * FLASH_SCALE) +
                   1.0F;
    if (flash->left) {
        flash->left--;
    }
}

// pick a sway for a mesh of z speed speed_z, turned back as SWAY_MOST says
static inline float sway_pick(float speed_z)
{
    float swayed = speed_z - FALL_SIDE_SPEED;
    float sway = (random_fraction() - 0.5F) * SWAY_RANGE;
    if (float_abs(sway + swayed) > SWAY_MOST && sway * swayed > 0.0F) {
        sway *= -1.0F;
    }
    return sway;
}

// how far from the camera a swaying mesh starts, before its piece's height
#define SWAY_DISTANCE 30.0F
#define SWAY_TILT (TURN_RADIANS / 6) // up to half of it, either way

void swaying_mesh_start(SwayingMesh *swaying, const Matrix *turn, float scale,
                        float height)
{
    Vector direction;
    vector_random_about_y(&direction, MESH_SPREAD);
    point_transform_inline(&direction.x, &direction.x, turn);
    vector_scale(&direction, &direction, SWAY_DISTANCE);
    vector_add(&direction, &camera.position, &direction);
    swaying->position.x = direction.x;
    swaying->position.z = direction.z;
    swaying->position.y = direction.y + height;
    falling_speed_pick(swaying->speed);
    swaying->turn = random_fraction() * TURN_RADIANS;
    swaying->spin = (random_fraction() - 0.5F) * MESH_SPIN;
    swaying->mesh_countdown = MESH_STEPS;
    swaying->mesh = 0;
    swaying->scale = ((random_fraction() * 0.5F) + 0.5F) * scale;
    swaying->tilt_x = (random_fraction() - 0.5F) * SWAY_TILT;
    swaying->tilt_y = (random_fraction() - 0.5F) * SWAY_TILT;
    float sway = sway_pick(swaying->speed[2]);
    swaying->sway_steps = 0;
    swaying->sway = sway;
}

// the steps between a swaying mesh's picks of its sway
#define SWAY_STEPS 24

void swaying_mesh_step(SwayingMesh *swaying, unsigned int mesh_count)
{
    if (--swaying->mesh_countdown == 0) {
        if (++swaying->mesh >= mesh_count) {
            swaying->mesh = 0;
        }
        swaying->mesh_countdown = MESH_STEPS;
    }
    swaying->turn += swaying->spin;
    if (++swaying->sway_steps != SWAY_STEPS) {
        return;
    }
    swaying->sway_steps = 0;
    swaying->sway = sway_pick(swaying->speed[2]);
}

// a swaying mesh fades by its depth in the view: in over this far past the near
// plane, and out between the two below
#define SWAY_FADE_IN 8.0F
#define SWAY_FADE_START 10.0F
#define SWAY_FADE_FAR 30.0F

void swaying_mesh_draw(Model *model, SwayingMesh *swaying, const int *meshes,
                       float alpha)
{
    matrix_push_base();
    matrix_translate_xyz(swaying->position.x, swaying->position.y,
                         swaying->position.z);
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_rotate_y_radians(swaying->tilt_y);
    matrix_rotate_x_radians(swaying->tilt_x);
    matrix_rotate_z_radians(swaying->turn);
    matrix_scale(swaying->scale, swaying->scale, swaying->scale);
    Vector seen;
    matrix_transform_point(&camera_matrices.view, &seen.x,
                           &swaying->position.x);
    float fade;
    if (seen.z < camera.view_near) {
        fade = 0.0F;
    } else if (seen.z < camera.view_near + SWAY_FADE_IN) {
        fade = (seen.z - camera.view_near) * (1.0F / SWAY_FADE_IN);
    } else if (seen.z < SWAY_FADE_START) {
        fade = 1.0F;
    } else if (seen.z < SWAY_FADE_FAR) {
        fade = 1.0F - (seen.z - SWAY_FADE_START) *
                          (1.0F / (SWAY_FADE_FAR - SWAY_FADE_START));
    } else {
        fade = 0.0F;
    }
    mesh_queue(model, 0, meshes[swaying->mesh], &matrix_current, fade * alpha,
               DRAW_GROUP_FRAME);
    matrix_pop(1);
}

void falling_mesh_start(FallingMesh *falling, const Matrix *turn,
                        const FallSource *source, float scale)
{
    Vector direction;
    vector_random_about_y(&direction, MESH_SPREAD);
    matrix_transform_point(turn, &direction.x, &direction.x);
    // mirror a direction behind the source's plane across that plane
    //
    // @hack redundant: working out back calls vector_dot_inline again. a local
    // could keep the dot product from the test
    if (vector_dot_inline(&source->normal, &direction) < 0.0F) {
        Vector back;
        vector_scale(&back, &source->normal,
                     vector_dot_inline(&source->normal, &direction));
        vector_subtract(&direction, &direction, &back);
        vector_subtract(&direction, &direction, &back);
    }
    vector_scale(&direction, &direction, source->radius);
    floats3_add(&direction.x, source->position, &direction.x);
    vector_copy3(&falling->position, &direction);
    falling_speed_pick(falling->speed);
    falling->turn = random_fraction() * TURN_RADIANS;
    falling->spin = (random_fraction() - 0.5F) * MESH_SPIN;
    falling->mesh_countdown = MESH_STEPS;
    falling->mesh = 0;
    falling->scale = ((random_fraction() * 0.5F) + 0.5F) * scale;
}

void falling_mesh_step(FallSet *set, const Vector *drift, FallingMesh *falling,
                       const Matrix *turn)
{
    falling->position.x += (falling->speed[0] + drift->x) * frame_step;
    falling->position.y += (falling->speed[1] + drift->y) * frame_step;
    falling->position.z += (falling->speed[2] + drift->z) * frame_step;
    FallSource *source = &set->source;
    // @hack redundant: the code computes offset twice, the first time in a
    // separate block. a single offset covers both
    {
        Vector offset;
        floats3_subtract(&offset.x, &falling->position.x, source->position);
        if (vector_dot_inline(&offset, &offset) >
            set->source.far_distance * set->source.far_distance) {
            falling_mesh_start(falling, turn, source, set->scale);
            return;
        }
    }
    Vector offset;
    floats3_subtract(&offset.x, &falling->position.x, source->position);
    // move a mesh that falls behind the source's plane back onto it
    //
    // @hack redundant: working out back repeats the test's dot product. a local
    // could hold it
    if (vector_dot_inline(&offset, &set->source.normal) < 0.0F) {
        Vector back;
        vector_scale(&back, &set->source.normal,
                     vector_dot_inline(&set->source.normal, &offset));
        vector_subtract(&falling->position, &falling->position, &back);
    }
    if (--falling->mesh_countdown == 0) {
        if (++falling->mesh >= set->mesh_count) {
            falling->mesh = 0;
        }
        falling->mesh_countdown = MESH_STEPS;
    }
    falling->turn += falling->spin;
}

void falling_mesh_draw(FallSet *set, FallingMesh *falling, Model *model,
                       float alpha)
{
    matrix_push_base();
    matrix_translate_xyz(falling->position.x, falling->position.y,
                         falling->position.z);
    matrix_face_camera_held(set->x_low, set->x_high, set->y_low, set->y_high);
    matrix_rotate_z_radians(falling->turn);
    matrix_scale(falling->scale, falling->scale, falling->scale);
    float fade = 1.0F;
    // @hack type: vector_distance gets the source's three floats cast to a
    // Vector. the length of an offset needs no cast
    float distance = vector_distance(&falling->position,
                                     (const Vector *)set->source.position);
    if (distance > set->source.near_distance) {
        fade = ((set->source.far_distance - set->source.near_distance) -
                (distance - set->source.near_distance)) /
               (set->source.far_distance - set->source.near_distance);
    }
    mesh_queue(model, 0, set->meshes[falling->mesh], &matrix_current,
               fade * alpha, DRAW_GROUP_FRAME);
    matrix_pop(1);
}

void falling_mesh_start_about_camera(FallingMesh *falling, const Matrix *turn,
                                     CapsuleX *capsule, float scale)
{
    Vector direction;
    vector_random_about_y(&direction, camera_fall_spread);
    point_transform_inline(&direction.x, &direction.x, turn);
    direction.y *= camera_fall_height_scale;
    vector_scale(&direction, &direction, camera_fall_distance);
    vector_add(&direction, &camera.position, &direction);
    // @bug logic: this pushes the mesh's old position out, and the new one then
    // replaces it. so a mesh can start in the capsule, and is pushed out a step
    // late
    capsule_push_out(&falling->position, capsule);
    vector_copy3(&falling->position, &direction);
    falling->speed[0] =
        ((random_fraction() + 1.0F) * 0.5F) * camera_fall_speed[0];
    falling->speed[1] = camera_fall_speed[1];
    falling->speed[2] = camera_fall_speed[2];
    falling->turn = random_fraction() * TURN_RADIANS;
    falling->spin = (random_fraction() - 0.5F) * MESH_SPIN;
    falling->mesh_countdown = falling_mesh_steps;
    falling->mesh = 0;
    falling->scale = ((random_fraction() * 0.5F) + 0.5F) * scale;
}

// subtract from radius squared over distance squared, leaving a small push
// at the capsule surface
#define CAPSULE_PUSH_BIAS 0.9F

void capsule_push_out(Vector *point, CapsuleX *capsule)
{
    Vector nearest;
    if (point->x < capsule->x_min) {
        vector_set_xyz(&nearest, capsule->x_min, capsule->y, capsule->z);
    } else if (point->x > capsule->x_max) {
        vector_set_xyz(&nearest, capsule->x_max, capsule->y, capsule->z);
    } else {
        vector_set_xyz(&nearest, point->x, capsule->y, capsule->z);
    }
    Vector away;
    vector_subtract(&away, point, &nearest);
    float distance_squared = vector_dot_inline(&away, &away);
    float radius_squared = capsule->radius * capsule->radius;
    if (distance_squared < radius_squared) {
        vector_set_length(
            &away, &away,
            (radius_squared / distance_squared - CAPSULE_PUSH_BIAS) *
                capsule_push_scale);
        vector_add(point, point, &away);
    }
}

void falling_mesh_draw_about_camera(FallingMesh *falling, Model *model,
                                    const int *meshes, float alpha)
{
    matrix_push_base();
    matrix_translate_xyz(falling->position.x, falling->position.y,
                         falling->position.z);
    matrix_product(&matrix_current, &camera_matrices.rotation, &matrix_current);
    matrix_rotate_z_radians(falling->turn);
    matrix_scale(falling->scale, falling->scale, falling->scale);
    Vector offset;
    vector_subtract(&offset, &falling->position, &camera.position);
    offset.y *= camera_fall_height_scale;
    float distance = sqrt(vector_dot_inline(&offset, &offset));
    float fade;
    if (distance < camera_fall_fade_near) {
        fade = distance / camera_fall_fade_near;
    } else if (distance < camera_fall_fade_start) {
        fade = 1.0F;
    } else if (distance < camera_fall_fade_far) {
        fade = 1.0F - (distance - camera_fall_fade_start) /
                          (camera_fall_fade_far - camera_fall_fade_start);
    } else {
        fade = 0.0F;
    }
    mesh_queue(model, 0, meshes[falling->mesh], &matrix_current, fade * alpha,
               DRAW_GROUP_FRAME);
    matrix_pop(1);
}

// set *point at random ahead of the camera, at a distance and tilt in ranges
void bolt_point_pick(Vector *point, const BoltRanges *ranges)
{
    Vector view;
    view.x = camera.target.x - camera.position.x;
    view.z = camera.target.z - camera.position.z;
    view.y = 0.0F;
    if (vector_dot_inline(&view, &view) < LENGTH_SQUARED_LEAST) {
        float angle = random_fraction() * TURN_RADIANS;
        view.x = sin(angle);
        // @bug logic: the cosine goes in y, where z is meant. so while the
        // camera looks straight up or down, the direction isn't level
        view.y = cos(angle);
    }
    matrix_push_base();
    matrix_rotate_y_radians((random_fraction() - 0.5F) * camera.view_angle);
    matrix_transform_direction(&matrix_current, &point->x, &view.x);
    matrix_pop(1);
    Vector side;
    vector_cross_inline(&side, point, &axis_y);
    vector_normalize(&side, &side);
    matrix_push_base();
    // tilt's high end goes first, which gives the same range
    float tilt = RANDOM_RANGE(ranges->tilt[1], ranges->tilt[0]);
    matrix_rotate_axis_in(&matrix_current, &side.x, sin(tilt), cos(tilt));
    matrix_transform_direction(&matrix_current, &point->x, &point->x);
    matrix_pop(1);
    vector_set_length(point, point,
                      RANDOM_RANGE(ranges->distance[0], ranges->distance[1]));
    vector_add(point, point, &camera.position);
}

#define UNCULLED_PART 0

// disable culling on the first mesh part. return null if the frame's state
// pools are full
PassStates *pass_states_cull_none(void)
{
    PassStates *list = 0;
    PassStates *states = pass_states_find_or_add(&list, UNCULLED_PART);
    if (!states) {
        return 0;
    }
    StateCommand *command = state_command_next();
    if (!command) {
        return 0;
    }
    STATE_COMMAND_PUSH(states->draw, command, STATE_RENDER_STATE,
                       STATE_STAGE_NONE, D3DRS_CULLMODE, D3DCULL_NONE);
    // @bug logic: null is returned for a command that fits in the pool's last
    // place, since the count is tested after it is taken
    command++;
    state_command_count = SHORT_VALUE(unsigned int, command - state_commands);
    if (state_command_count >= STATE_COMMANDS) {
        return 0;
    }
    return list;
}

// set *to to the base matrix, turned to align from with toward. it isn't turned
// if the two are parallel or opposite
void matrix_turn_between(Matrix *to, const Vector *from, const Vector *toward)
{
    Vector axis;
    vector_cross_inline(&axis, from, toward);
    vector_normalize(&axis, &axis);
    matrix_base_get(to);
    if (vector_dot_inline(&axis, &axis) > LENGTH_SQUARED_LEAST) {
        float sine;
        float cosine;
        angle_sin_cos(vector_angle_units(from, toward), &sine, &cosine);
        matrix_rotate_axis_in(to, &axis.x, sine, cosine);
    }
}

// turn the current matrix to face the camera, as camera_facing_matrix does, but
// with the camera's pitch and heading each held to an arc from _low to _high
void matrix_face_camera_held(int x_low, int x_high, int y_low, int y_high)
{
    int x = camera.angle_x & (ANGLE_TURN - 1);
    int y = camera.angle_y & (ANGLE_TURN - 1);
    if (x < x_low) {
        x += ANGLE_TURN;
    }
    if (y < y_low) {
        y += ANGLE_TURN;
    }
    int turn_x;
    if (x_low < x && x_high > x) {
        turn_x = camera.angle_x;
    } else {
        // clamp to the nearer endpoint. the dividing angle lies half a turn
        // from the center of the arc
        //
        // @bug logic: x is already at least x_low. the unreachable x < x_low
        // branch can send a nearby angle to x_high, and an exact x_high can
        // snap to x_low. the y clamp has the same problem
        int opposite = (x_low + x_high) / 2 + ANGLE_HALF_TURN;
        if (x_high <= ANGLE_TURN - 1 && opposite > ANGLE_TURN - 1) {
            opposite -= ANGLE_TURN;
            if (x > opposite && x < x_low) {
                turn_x = x_low;
            } else {
                turn_x = x_high;
            }
        } else {
            if (x > x_high && x < opposite) {
                turn_x = x_high;
            } else {
                turn_x = x_low;
            }
        }
    }
    if (turn_x > ANGLE_TURN - 1) {
        turn_x -= ANGLE_TURN;
    }
    int turn_y;
    if (y_low < y && y_high > y) {
        turn_y = camera.angle_y;
    } else {
        int opposite = (y_low + y_high) / 2 + ANGLE_HALF_TURN;
        if (y_high <= ANGLE_TURN - 1 && opposite > ANGLE_TURN - 1) {
            opposite -= ANGLE_TURN;
            if (y > opposite && y < y_low) {
                turn_y = y_low;
            } else {
                turn_y = y_high;
            }
        } else {
            if (y > y_high && y < opposite) {
                turn_y = y_high;
            } else {
                turn_y = y_low;
            }
        }
    }
    if (turn_y > ANGLE_TURN - 1) {
        turn_y -= ANGLE_TURN;
    }
    matrix_rotate_y(turn_y);
    matrix_rotate_x(-turn_x);
}

// set *to to the base matrix, turned so its y axis points against the fall
// direction of the drifting mesh
void matrix_turn_up_against_fall(Matrix *to, const Vector *drift)
{
    Vector against;
    vector_add(&against, drift, &falling_speed_slowest);
    vector_scale(&against, &against, -1.0F);
    matrix_turn_between(to, &axis_y, &against);
}

static inline void float_rescale(float *value, float wanted)
{
    *value *= wanted / *value;
}

// set the same bounding sphere radius for the whole mesh and each part
void model_file_mesh_radius_set(ModelFile *file, int mesh_index, float radius)
{
#ifdef NGB_ARM64
    Mesh *mesh = model_file_mesh(file, mesh_index);
#else
    Pack *meshes = *(Pack **)((char *)file + file->pack.offsets);
    Mesh *mesh = ((Mesh **)((char *)meshes + meshes->offsets))[mesh_index];
#endif
    float_rescale(&mesh->sphere.w, radius);
    for (unsigned int i = 0; i < mesh->part_count; i++) {
        float_rescale(&mesh->parts[i].sphere.w, radius);
    }
}
