// the map or cutscene chooses a full-screen tint and glow. effects can flash
// another preset over it
#ifndef SCREEN_SHADE_H
#define SCREEN_SHADE_H
#include "math/vector.h"

struct D3DTexture;

#define SHADE_COLOR_PRESETS 44
#define SHADE_TRACKS 8
#define SHADE_TEXTURES 3
// a tint shows if one of its channels is above this
#define SHADE_TINT_THRESHOLD 1e-08
#define SHADE_ORDER 200 // the draw's order, unless a caller sets another

// a shade's two colours, each red, green and blue from 0 to 1
struct ShadeColors {
    Vector offset; // for screen_filter_constant_0
    Vector tint; // for screen_filter_tint
};

extern ShadeColors shade_color_presets[SHADE_COLOR_PRESETS]; // 0 is none

inline bool shade_colors_visible(const ShadeColors *colors)
{
    return colors->tint.x > SHADE_TINT_THRESHOLD ||
           colors->tint.y > SHADE_TINT_THRESHOLD ||
           colors->tint.z > SHADE_TINT_THRESHOLD;
}

// copy current to start and select a target preset. initialize length and left
// to the same positive step count
struct ShadeColorFade {
    unsigned int length;
    unsigned int left;
    int preset;
    char pad_c[4];
    ShadeColors current;
    ShadeColors start;
};

// a flash of a preset over base
struct ShadeTrack {
    float share; // of the preset, from 0 to 1
    unsigned int time; // the steps it has run
    int preset;
    unsigned int rise; // the steps its share takes to rise, hold and fall
    unsigned int hold;
    unsigned int fall;
    int pad_18;
    int pad_1c;
    ShadeColors current;
    ShadeColors base; // the shade's colours as it began
};

// @hack type: a derived slot type with its own constructor, not a loop in
// ShadeTracks' constructor
struct ShadeTrackSlot : ShadeTrack {
    ShadeTrackSlot();
    ShadeTrackSlot &operator=(const ShadeTrack &track)
    {
        ShadeTrack::operator=(track);
        return *this;
    }
};

// the tracks that run are the first count of slots, the latest last
struct ShadeTracks {
    ShadeTrackSlot slots[SHADE_TRACKS];
    unsigned int count;
    ShadeTracks();
};

struct TexturedShadeColors {
    ShadeColors colors;
    D3DTexture *textures[SHADE_TEXTURES]; // or null, for the shade's own
};

inline void textured_shade_colors_reset(TexturedShadeColors *colors)
{
    colors->colors = shade_color_presets[0];
    colors->textures[0] = 0;
    colors->textures[1] = 0;
    colors->textures[2] = 0;
}

// the shade takes its colours from the first of forced, textured, scene_fade
// and map_fade whose tint shows. its tracks flash over those
//
// @hack type: a base class holds all but the tracks, though the ScreenShade
// constructor can set up those members itself
struct ScreenShadeBase {
    // textures used for the blur passes
    D3DTexture *textures[SHADE_TEXTURES];
    char pad_c[4];
    ShadeColors colors; // current colours including all tracks
    ShadeColorFade map_fade; // the map's. a saved game keeps its preset
    ShadeColorFade scene_fade; // the scene's. it ends with the scene
    // set these fields before each screen_shade_step that needs them. the step
    // restores their defaults
    TexturedShadeColors textured; // screen_shade_set's
    ShadeColors forced;
    int bucket; // its draw's DrawBucket, DRAW_LAST unless a caller sets it
    int order;
    unsigned char tracks_only; // set to show the tracks and no other shade
    char pad_129[7];
    __forceinline ScreenShadeBase();
};

struct ScreenShade : ScreenShadeBase {
    ShadeTracks tracks;
    ScreenShade();
    // empty, but registered to run at exit
    ~ScreenShade()
    {
    }
};
extern ScreenShade screen_shade;

// shade the step with these colours. the frame is blurred through the three
// textures if all are given, and through the shade's own if not
void screen_shade_set(const Vector *tint, const Vector *offset,
                      D3DTexture *texture_0, D3DTexture *texture_1,
                      D3DTexture *texture_2);
// the same with preset index's colours
void screen_shade_set_preset(int index, D3DTexture *texture_0,
                             D3DTexture *texture_1, D3DTexture *texture_2);
// make shade's textures, and reset it. a texture the heap has no room for is
// null, and the filter's draw reads through it
void __stdcall screen_shade_create(ScreenShade *shade);
// drop shade's colours, fades and tracks, so that nothing shows
void screen_shade_reset(ScreenShade *shade);
// step the tracks, and the fades unless world_paused is set. if the tint then
// shows and no movie plays, queue the screen filter's draw. this takes over the
// filter's mode, textures and colours
void __stdcall screen_shade_step(ScreenShade *shade);

// flash preset index over the shade's current colours. its share rises over
// rise steps, holds for hold and falls over fall. a fall of 0 counts as 1. it
// does nothing when all SHADE_TRACKS slots are taken
//
// @hack link: __forceinline, not inline, to keep track setup inline in the
// effects and menus
__forceinline void screen_shade_track_add(int index, unsigned int rise,
                                          unsigned int hold, unsigned int fall)
{
    ShadeTrack track;
    track.share = 0.0F;
    track.time = 0;
    track.preset = index;
    track.current = shade_color_presets[0];
    track.base = screen_shade.colors;
    track.rise = rise;
    track.hold = hold;
    track.fall = fall < 1 ? 1 : fall;
    if (screen_shade.tracks.count < SHADE_TRACKS) {
        screen_shade.tracks.slots[screen_shade.tracks.count] = track;
        screen_shade.tracks.count++;
    }
}

#endif
