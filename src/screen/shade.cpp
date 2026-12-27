#include <d3d8.h>
#include "game/mode_files.h"
#include "game/play.h"
#include "math/vector.h"
#include "render/draw_queue.h"
#include "scene/scene.h"
#include "screen/filter.h"
#include "screen/shade.h"

struct ShadeUnused {
    ~ShadeUnused()
    {
    }
};

void shade_color_fade_step(ShadeColorFade *fade);
void screen_shade_draw(void);
void __stdcall screen_shade_tracks_step(ScreenShade *shade);
void __stdcall screen_shade_colors(ScreenShade *shade, ShadeColors *out);

static inline void shade_color_fade_reset(ShadeColorFade *fade)
{
    fade->length = 1;
    fade->left = 0;
    fade->preset = 0;
    fade->current = shade_color_presets[0];
    fade->start = shade_color_presets[0];
}

static inline void shade_color_fade_reset_chained(ShadeColorFade *fade)
{
    fade->length = 1;
    fade->left = fade->preset = 0;
    fade->current = shade_color_presets[0];
    fade->start = shade_color_presets[0];
}

static inline void shade_color_fade_out(ShadeColorFade *fade)
{
    fade->length = 1;
    fade->left = 1;
    fade->start = fade->current;
    fade->preset = 0;
}

static inline void shade_color_fade_tick(ShadeColorFade *fade)
{
    if (fade->left) {
        fade->left--;
        shade_color_fade_step(fade);
    }
}

static inline bool
textured_shade_colors_ready(const TexturedShadeColors *colors)
{
    return colors->textures[0] && colors->textures[1] && colors->textures[2];
}

// requires a nonempty track list
static inline const ShadeTrack *shade_tracks_last(const ShadeTracks *tracks)
{
    return &tracks->slots[tracks->count - 1];
}

static inline void shade_tracks_remove(ShadeTracks *tracks, unsigned int index)
{
    for (unsigned int i = index + 1; i < tracks->count; i++) {
        ShadeTrack moved = tracks->slots[i];
        tracks->slots[i - 1] = moved;
    }
    tracks->count--;
}

inline ShadeTrackSlot::ShadeTrackSlot()
{
    share = 0.0F;
    time = 0;
    preset = 0;
    rise = 1;
    hold = 1;
    fall = 1;
    current = shade_color_presets[0];
    base = shade_color_presets[0];
}

ShadeColors shade_color_presets[SHADE_COLOR_PRESETS] = {
#include "screen/shade/shade_color_presets.inc"
};

ScreenShade screen_shade;

// nothing uses it, but its destructor is registered to run at exit
ShadeUnused shade_unused;

void screen_shade_set(const Vector *tint, const Vector *offset,
                      D3DTexture *texture_0, D3DTexture *texture_1,
                      D3DTexture *texture_2)
{
    screen_shade.textured.colors.tint = *tint;
    screen_shade.textured.colors.offset = *offset;
    screen_shade.textured.textures[0] = texture_0;
    screen_shade.textured.textures[1] = texture_1;
    screen_shade.textured.textures[2] = texture_2;
}

void screen_shade_set_preset(int index, D3DTexture *texture_0,
                             D3DTexture *texture_1, D3DTexture *texture_2)
{
    screen_shade.textured.colors.tint = shade_color_presets[index].tint;
    screen_shade.textured.colors.offset = shade_color_presets[index].offset;
    screen_shade.textured.textures[0] = texture_0;
    screen_shade.textured.textures[1] = texture_1;
    screen_shade.textured.textures[2] = texture_2;
}

// blend toward the target by share. out cannot alias from
void shade_colors_blend(ShadeColors *out, const ShadeColors *toward,
                        const ShadeColors *from, float share)
{
    vector_subtract(&out->offset, &toward->offset, &from->offset);
    vector_scale(&out->offset, &out->offset, share);
    vector_add(&out->offset, &out->offset, &from->offset);
    vector_subtract(&out->tint, &toward->tint, &from->tint);
    vector_scale(&out->tint, &out->tint, share);
    vector_add(&out->tint, &out->tint, &from->tint);
}

void shade_track_step(ShadeTrack *track)
{
    unsigned int time = ++track->time;
    if (time < track->rise) {
        track->share = (float)time / (float)track->rise;
    } else if (time < track->rise + track->hold) {
        track->share = 1.0F;
    } else if (time < track->rise + track->hold + track->fall) {
        track->share = 1.0F - (float)(time - track->rise - track->hold) /
                                  (float)track->fall;
    } else {
        track->share = 0.0F;
    }
    shade_colors_blend(&track->current, &shade_color_presets[track->preset],
                       &track->base, track->share);
}

void shade_color_fade_step(ShadeColorFade *fade)
{
    shade_colors_blend(&fade->current, &shade_color_presets[fade->preset],
                       &fade->start,
                       1.0F - (float)fade->left / (float)fade->length);
}

// @hack link: __forceinline, not inline. it keeps ScreenShade's constructor
// from expanding into screen_shade's initializer
__forceinline ScreenShadeBase::ScreenShadeBase()
{
    colors = shade_color_presets[0];
    shade_color_fade_reset(&map_fade);
    shade_color_fade_reset(&scene_fade);
    textured_shade_colors_reset(&textured);
    forced = shade_color_presets[0];
}

ScreenShade::ScreenShade()
{
    for (int i = 0; i < SHADE_TEXTURES; i++) {
        textures[i] = 0;
    }
    tracks_only = 0;
    order = SHADE_ORDER;
    bucket = DRAW_LAST;
}

void __stdcall screen_shade_create(ScreenShade *shade)
{
    // @bug memory: the textures go untested. one the heap has no room for is
    // null, and screen_filter_shade reads through it
    shade->textures[0] = texture_create(256, 256, D3DFMT_A8R8G8B8);
    shade->textures[1] = texture_create(256, 128, D3DFMT_A8R8G8B8);
    shade->textures[2] = texture_create(128, 128, D3DFMT_A8R8G8B8);
    screen_shade_reset(shade);
}

void screen_shade_reset(ScreenShade *shade)
{
    shade_color_fade_reset_chained(&shade->map_fade);
    shade_color_fade_reset_chained(&shade->scene_fade);
    textured_shade_colors_reset(&shade->textured);
    shade->forced = shade_color_presets[0];
    shade->colors = shade_color_presets[0];
    shade->tracks.count = 0;
    shade->order = SHADE_ORDER;
    shade->bucket = DRAW_LAST;
    shade->tracks_only = 0;
    // @hack redundant: each fade faded out, from no colours to none
    shade_color_fade_out(&shade->map_fade);
    shade_color_fade_out(&shade->scene_fade);
}

void __stdcall screen_shade_step(ScreenShade *shade)
{
    screen_shade_tracks_step(shade);
    if (!scene_is_playing()) {
        shade->scene_fade.preset = 0;
        shade->scene_fade.length = 1;
        shade->scene_fade.left = 0;
        shade->scene_fade.current = shade_color_presets[0];
        shade->scene_fade.start = shade_color_presets[0];
    }
    if (!world_paused) {
        shade_color_fade_tick(&shade->map_fade);
        shade_color_fade_tick(&shade->scene_fade);
    }
    ShadeColors *colors = &shade->colors;
    screen_shade_colors(shade, colors);
    if (shade_colors_visible(colors) && movie_playing >= MOVIE_NONE) {
        // @hack spelling: the third texture is read first, not in texture order
        D3DTexture *first, *second, *third;
        if (textured_shade_colors_ready(&shade->textured)) {
            third = shade->textured.textures[2];
            first = shade->textured.textures[0];
            second = shade->textured.textures[1];
        } else {
            third = shade->textures[2];
            first = shade->textures[0];
            second = shade->textures[1];
        }
        screen_filter_work_b = second;
        screen_filter_work_c = third;
        vector_copy3(&screen_filter_constant_0, &colors->offset);
        vector_copy3(&screen_filter_tint, &shade->colors.tint);
        screen_filter_work_a = first;
        screen_filter_mode = SCREEN_FILTER_SHADE;
        screen_filter_texture = 0;
        DrawItem item;
        item.argument = 0;
        item.function = DRAW_CALLBACK(screen_shade_draw);
        item.key.order = shade->order;
        draw_queue_add(DRAW_GROUP_FRAME, &item, shade->bucket);
    }
    textured_shade_colors_reset(&shade->textured);
    shade->forced = shade_color_presets[0];
    shade->tracks_only = 0;
    shade->order = SHADE_ORDER;
    shade->bucket = DRAW_LAST;
}

void screen_shade_draw(void)
{
    // @hack redundant: a test screen_filter_draw makes again
    if (!steps_left().count) {
        screen_filter_draw();
    }
}

void __stdcall screen_shade_tracks_step(ScreenShade *shade)
{
    for (unsigned int i = 0; i < shade->tracks.count; i++) {
        shade_track_step(&shade->tracks.slots[i]);
    }
    for (unsigned int i = 0; i < shade->tracks.count; i++) {
        ShadeTrack *track = &shade->tracks.slots[i];
        if (track->time >= track->rise + track->hold + track->fall) {
            // @bug logic: removing a track shifts its neighbour into slot i.
            // incrementing i then skips it. consecutive tracks ending together
            // leave the second at zero weight for one extra step
            shade_tracks_remove(&shade->tracks, i);
        }
    }
}

// a single track blends over the base colours. with several tracks, the last
// blends over the previous result. current already includes the track weight,
// so blending applies it twice
void __stdcall screen_shade_colors(ScreenShade *shade, ShadeColors *out)
{
    ShadeColors start;
    if (shade->tracks_only) {
        start = shade_color_presets[0];
    } else if (shade_colors_visible(&shade->forced)) {
        start = shade->forced;
    } else if (shade_colors_visible(&shade->textured.colors)) {
        start = shade->textured.colors;
    } else if (shade_colors_visible(&shade->scene_fade.current)) {
        start = shade->scene_fade.current;
    } else {
        start = shade->map_fade.current;
    }
    if (shade->tracks.count == 0) {
        *out = start;
    } else if (shade->tracks.count == 1) {
        shade_colors_blend(out, &shade_tracks_last(&shade->tracks)->current,
                           &start, shade_tracks_last(&shade->tracks)->share);
    } else {
        unsigned int last = shade->tracks.count - 1;
        shade_colors_blend(out, &shade->tracks.slots[last].current,
                           &shade->tracks.slots[last - 1].current,
                           shade->tracks.slots[last].share);
    }
}

ShadeTracks::ShadeTracks()
{
    count = 0;
}
