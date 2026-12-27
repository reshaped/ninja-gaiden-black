// scene commands from SCENE_COMMAND_CHARACTER_ENABLED through
// SCENE_COMMAND_FOG_CHANGE control screen overlays, lighting, fog and which
// characters are enabled

#include <d3d8types.h>
#include "character/query.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "math/ease.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/scene.h"
#include "screen/dissolve.h"
#include "screen/overlay.h"
#include "screen/tint.h"
#include "ui/sprite_animation.h"
#include "ui/text_box.h"
#include "unit/unit.h"

struct SceneCharacterEnabledCommand {
    unsigned short code;
    char enabled;
    char pad_3;
    unsigned short kind; // or SCENE_EVERY_KIND
    unsigned short number;
};

struct SceneTintFadeCommand {
    unsigned short code;
    unsigned short kind; // a SceneTintFadeKind
    unsigned short steps;
    // nonzero sets fade progress to (elapsed steps / total steps) cubed
    unsigned short eased;
};

struct SceneOverlayCommand {
    unsigned short code;
    unsigned short kind; // a SceneOverlayKind
    int frames; // the frames the overlay's alpha eases in over
    float zoom;
    int x; // the point zoomed about, in pixels
    int y;
    // SCENE_OVERLAY_SHIFT's direction, in radians anticlockwise from the
    // right, and its distance in pixels
    float angle;
    float distance;
};

struct SceneTextBoxOpenCommand {
    unsigned short code;
    char pad_2[2];
    int text; // the offset of the text from scene_commands
    float alpha;
    float scale;
    int font;
    unsigned short x;
    unsigned short y;
    unsigned short box;
    unsigned char anchor;
};

struct SceneTextBoxTweenCommand {
    unsigned short code;
    char pad_2[2];
    float to;
    int duration; // in 60ths of a second
    unsigned short box;
    char pad_e[2];
    int target;
    int curve;
};

struct SceneSpriteAnimationCommand {
    unsigned short code;
    unsigned short index;
    short x;
    short y;
    int image;
    float alpha;
    float scale;
    char anchor;
    char pad_15;
    short order;
};

struct SceneSpriteTweenCommand {
    unsigned short code;
    char pad_2[2];
    float to;
    int steps;
    unsigned short animation;
    char pad_e[2];
    int target;
    int curve;
};

void scene_command_character_enabled(SceneCharacterEnabledCommand **at)
{
    SceneCharacterEnabledCommand *command = *at;
    char enabled = command->enabled;
    // @hack spelling: kind is tested with < SCENE_EVERY_KIND, though != checks
    // the same here
    if (command->kind < SCENE_EVERY_KIND) {
        int index =
            scene_unit_find(UNIT_CHARACTER, command->kind, command->number);
        if (index < UNITS) {
            unit_enabled_set(index, enabled);
        }
    } else {
        int i = 0;
        do {
            if (units[i].family == UNIT_CHARACTER) {
                unit_enabled_set(i, enabled);
            }
            i++;
        } while (i < UNITS);
    }
    *at = command + 1;
}

void scene_command_tint_fade(SceneTintFadeCommand **at)
{
    SceneTintFadeCommand *command = *at;
    switch (command->kind) {
    case SCENE_TINT_FADE_STOP:
        screen_tint_stop(0);
        screen_tint_stop(1);
        screen_tint_stop(2);
        break;
    case SCENE_TINT_FADE_TO_BLACK:
        screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0, 0,
                          command->eased);
        screen_tint_fade_to(0, command->steps, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    case SCENE_TINT_FADE_FROM_BLACK:
        screen_tint_start(0, SCREEN_TINT_BLACK, command->steps, 0xff, 0,
                          command->eased);
        screen_tint_fade_to(0, command->steps, 0);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    case SCENE_TINT_FADE_TO_WHITE:
        screen_tint_start(1, SCREEN_TINT_WHITE, SCREEN_TINT_HELD, 0, 0,
                          command->eased);
        screen_tint_fade_to(1, command->steps, 0xff);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    case SCENE_TINT_FADE_FROM_WHITE:
        screen_tint_start(1, SCREEN_TINT_WHITE, command->steps, 0xff, 0,
                          command->eased);
        screen_tint_fade_to(1, command->steps, 0);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        break;
    }
    *at = command + 1;
}

void scene_command_screen_dissolve(unsigned short **at)
{
    unsigned short *command = *at;
    screen_dissolve_start(command[1], 0.0F);
    *at = command + 2;
}

// the alpha a step of the overlay's fade takes off, 60 steps from
// SCREEN_OVERLAY_START_ALPHA to 0
#define OVERLAY_FADE_RATE 4

void scene_command_overlay(SceneOverlayCommand **at)
{
    SceneOverlayCommand *command = *at;
    // @hack spelling: the command's numbers are copied to locals before
    // their stores, though the stores can read command->zoom and the other
    // fields directly
    switch (command->kind) {
    case SCENE_OVERLAY_FADE_OUT:
        screen_overlay.phase = SCREEN_OVERLAY_FADING;
        screen_overlay.hold = 0;
        screen_overlay.decrement = OVERLAY_FADE_RATE;
        break;
    case SCENE_OVERLAY_STOP:
        screen_overlay_reset();
        break;
    case SCENE_OVERLAY_ZOOM_CENTRE: {
        ScreenOverlayParams params;
        params.version = SCREEN_OVERLAY_PARAMS_VERSION;
        params.frames = command->frames;
        params.curve = EASE_LINE;
        params.alpha = SCREEN_OVERLAY_START_ALPHA;
        params.fade_delay = 0;
        params.blend = 0;
        screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, &params);
        float zoom = command->zoom;
        screen_overlay.zoom_x = zoom;
        screen_overlay.zoom_y = zoom;
        screen_overlay.zoom_point_x =
            (float)(present_parameters.BackBufferWidth / 2);
        screen_overlay.zoom_point_y =
            (float)(present_parameters.BackBufferHeight / 2);
        break;
    }
    case SCENE_OVERLAY_ZOOM_POINT: {
        ScreenOverlayParams params;
        params.version = SCREEN_OVERLAY_PARAMS_VERSION;
        params.frames = command->frames;
        params.curve = EASE_LINE;
        params.alpha = SCREEN_OVERLAY_START_ALPHA;
        params.fade_delay = 0;
        params.blend = 0;
        screen_overlay_start(SCREEN_OVERLAY_PLACE_ZOOMED_POINT, &params);
        float zoom = command->zoom;
        screen_overlay.zoom_x = zoom;
        screen_overlay.zoom_y = zoom;
        int x = command->x;
        int y = command->y;
        screen_overlay.zoom_point_x = (float)x;
        screen_overlay.zoom_point_y = (float)y;
        break;
    }
    case SCENE_OVERLAY_SHIFT: {
        ScreenOverlayParams params;
        params.version = SCREEN_OVERLAY_PARAMS_VERSION;
        params.frames = command->frames;
        params.curve = EASE_LINE;
        params.alpha = SCREEN_OVERLAY_START_ALPHA;
        params.fade_delay = 0;
        params.blend = 0;
        screen_overlay_start(SCREEN_OVERLAY_PLACE_SHIFTED, &params);
        float angle = command->angle;
        float distance = command->distance;
        screen_overlay.shift_angle = angle;
        screen_overlay.shift_distance = distance;
        break;
    }
    }
    *at = command + 1;
}

void scene_command_text_box_open(SceneTextBoxOpenCommand **at)
{
    SceneTextBoxOpenCommand *command = *at;
    if (system_save.subtitles) {
        // @bug uninitialized: request.order is unset. stack values from 301
        // through 511 set the label's draw order. all others select 480
        //
        // @hack spelling: set text, x, y, box, both scales, alpha, anchor and
        // font before the constants, out of TextBoxRequest field order
        TextBoxRequest request;
#ifdef NGB_ARM64
        // the xbox value is unknown. choose the order that most values give
        request.order = 0;
#endif
        request.text = (const char *)scene_commands + command->text;
        request.x = command->x;
        request.y = command->y;
        request.box = command->box;
        request.scale_x = command->scale;
        request.scale_y = command->scale;
        request.alpha = command->alpha;
        request.anchor = command->anchor;
        request.font = command->font;
        request.holds = 1;
        request.line_limit = LABEL_PAGE_LINES;
        request.timing = TEXT_BOX_UNTIMED;
        request.mode = TEXT_BOX_FADED;
        text_box_open(&request);
    }
    *at = command + 1;
}

void scene_command_text_box_tween(SceneTextBoxTweenCommand **at)
{
    SceneTextBoxTweenCommand *command = *at;
    TweenRequest request;
    request.to = command->to;
    request.duration = command->duration;
    request.index = command->box;
    request.target = command->target;
    request.curve = command->curve;
    request.holds = 0;
    request.ends_owner = 0;
    request.waits_while_paused = 1;
    text_box_tween_add(&request);
    *at = command + 1;
}

void scene_command_sprite_animation_start(SceneSpriteAnimationCommand **at)
{
    SceneSpriteAnimationCommand *command = *at;
    // @hack spelling: the request is filled as image, scale, x, y, index,
    // alpha, anchor, order, not in SpriteAnimationRequest field order
    SpriteAnimationRequest request;
    request.image = command->image;
    request.scale = command->scale;
    request.x = command->x;
    request.y = command->y;
    request.index = command->index;
    request.alpha = command->alpha;
    request.anchor = command->anchor;
    request.order = command->order;
    sprite_animation_start(&request);
    *at = command + 1;
}

void scene_command_sprite_tween_add(SceneSpriteTweenCommand **at)
{
    SceneSpriteTweenCommand *command = *at;
    // @bug uninitialized: TWEEN_CUBIC reads top and bottom from uninitialized
    // stack memory. TWEEN_PULSE also reads period and divides by zero if it
    // truncates to 0
    TweenRequest request;
    request.to = command->to;
    request.duration = command->steps;
    request.index = command->animation;
    request.target = command->target;
    request.curve = command->curve;
    request.holds = 0;
    request.ends_owner = 0;
    request.waits_while_paused = 1;
    sprite_tween_add(&request);
    *at = command + 1;
}

void scene_command_lighting_move(unsigned short **at)
{
    unsigned short *command = *at;
    // @hack redundant: both branches make the same lighting_move_start call
    if (command[1] == 0) {
        lighting_move_start(command[2], command[3]);
    } else {
        lighting_move_start(command[2], command[3]);
    }
    *at = command + 4;
}

void scene_command_fog_change(unsigned short **at)
{
    unsigned short *command = *at;
    // @hack redundant: both arms of the second-word test make the same
    // fog_change_ask call, so one call covers both
    if (command[1] == 0) {
        fog_change_ask(command[2], command[3]);
    } else {
        fog_change_ask(command[2], command[3]);
    }
    *at = command + 4;
}
