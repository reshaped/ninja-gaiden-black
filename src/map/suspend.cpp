#include <d3d8types.h>
#include <string.h>
#include "character/player.h"
#include "file/install.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pads.h"
#include "game/play.h"
#include "game/world.h"
#include "hud/corner_icons.h"
#include "hud/hud.h"
#include "input/gamepad.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "lighting/fog.h"
#include "lighting/lighting.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/map.h"
#include "map/play.h"
#include "map/suspend.h"
#include "math/vector.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/xpr.h"
#include "save/saved_game.h"
#include "screen/dissolve.h"
#include "screen/screen.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"
#include "ui/loading_mark.h"
#include "ui/text_box.h"

// the image banks of the save screen and a title's launch, and their files
#define SAVE_IMAGES_BANK 9
#define SAVE_IMAGES_FILE 0x64d
#define LAUNCH_IMAGES_BANK 594
#define LAUNCH_IMAGES_FILE 0xcb5

void map_suspend(void);

// suspend play, then load bank from file in the place of play's images
//
// @hack link: plain inline changes the generated code for map_suspend_for_menu,
// map_suspend_for_save and map_suspend_for_launch
static __forceinline void image_bank_load_suspended(unsigned short file,
                                                    ImageBank *bank)
{
    map_suspend();
    XPR_HEADER *header = (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data;
    load_queue_file(file, (FileAddress)header,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    PalettedTexture *textures = paletted_texture(bank->first_texture);
    if (textures) {
        int count;
        image_bank_load(bank, header, textures, &count, bank->texture_count);
    }
}

// what map_suspend found, for map_resume to put back
float suspended_clear_color[4]; // red, green, blue and alpha, 0 to 255
Fog suspended_fog;

unsigned char map_suspended;

void map_suspend_for_menu(void)
{
    image_bank_load_suspended(MENU_IMAGES_FILE, &image_banks[MENU_IMAGES_BANK]);
    memset(pending_slots.slots, 0, sizeof(pending_slots.slots));
}

void map_suspend_for_save(void)
{
    image_bank_load_suspended(SAVE_IMAGES_FILE, &image_banks[SAVE_IMAGES_BANK]);
}

void map_suspend_for_launch(void)
{
    image_bank_load_suspended(LAUNCH_IMAGES_FILE,
                              &image_banks[LAUNCH_IMAGES_BANK]);
}

#define SUSPEND_DISSOLVE_STEPS 10
#define SUSPENDED_DISSOLVE_ORDER 0x136 // before the menus' draws
#define SUSPENDED_TRACK_SCALE 0.4F

void map_suspend(void)
{
    map_suspended = 1;
    player_control_set(0);
    suspended_clear_color[2] = (float)(clear_color & 0xff);
    suspended_clear_color[1] = (float)((clear_color >> 8) & 0xff);
    suspended_clear_color[0] = (float)((clear_color >> 16) & 0xff);
    suspended_clear_color[3] = (float)(clear_color >> 24);
    suspended_fog = fog_state.current;
    // a fog too far from the camera to reach anything
    __declspec(align(16)) Fog fog = {
        {0.0F, 0.0F, 0.0F, 0.0F}, D3DFOG_LINEAR, 65534.0F, 65535.0F, 0.0F};
    clear_color = 0;
    fog_state.current = fog;
    fog_set(&fog_state.current);
    fog_apply();
    screen_dissolve_start(SUSPEND_DISSOLVE_STEPS, 0.5F);
    screen_dissolve.held = 1;
    screen_dissolve.order = SUSPENDED_DISSOLVE_ORDER;
    channels_pause(CHANNELS_ALL);
    rumble_request_set(player_pads[0], RUMBLE_NONE, RUMBLE_PRIORITY_HIGHEST,
                       RUMBLE_NO_OWNER, 0);
    gamepads_stop_rumble();
    stream_sounds_pause();
    track_scale_end = SUSPENDED_TRACK_SCALE;
    track_scale = 1.0F;
    track_scale_state = TRACK_SCALE_HOLD;
    // track_scale_frames stays zero, so streams_step applies track_scale_end
    // immediately. it never uses track_scale_step from here or map_resume
    track_scale_step =
        (1.0F - SUSPENDED_TRACK_SCALE) / (float)track_scale_frames;
    world_paused = 1;
    tasks_hold(play_tasks);
    if (game_mode_running != MODE_MISSION_PLAY &&
        (tasks[RUMBLE_TASK].flags & TASK_ALIVE)) {
        tasks[RUMBLE_TASK].flags |= TASK_HELD;
    }
    play_hold = PLAY_TASKS_HELD;
    hud_shown = 0;
    corner_icons_reset();
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    caption_close();
    shared_files_release();
}

void map_resume(int fade_in)
{
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    XPR_HEADER *header = (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data;
    shared_files_release();
    load_queue_file(PLAY_IMAGES_FILE, (FileAddress)header,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    if (language == LANGUAGE_JAPANESE) {
        int other = map_frame_current ^ 1;
        unsigned short other_map = map_frame_maps[other];
        unsigned short key = map_key(map_current);
        if (key < KEYS) {
            key_slots_take(1, &key, map_frame_current);
        }
        map_key_take(other_map, other);
    }
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    PalettedTexture *textures =
        paletted_texture(image_banks[PLAY_IMAGES_BANK].first_texture);
    if (textures) {
        int count;
        image_bank_load(&image_banks[PLAY_IMAGES_BANK], header, textures,
                        &count, image_banks[PLAY_IMAGES_BANK].texture_count);
    }
    if (fade_in) {
        screen_tint_stop(0);
        screen_tint_stop(1);
        screen_tint_stop(2);
        // @hack link: the local tint keeps the call to screen_tint_start in
        // map_resume. passing a literal 0 changes the generated code
        int tint = 0;
        screen_tint_start(tint, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0x7f, 0,
                          0);
        screen_tint_fade_to(tint, RESUME_FADE_STEPS, 0);
        screen_tints_blend_mode = BLEND_MODE_ALPHA;
        screen_dissolve_return(RESUME_FADE_STEPS);
    }
    clear_color = color_pack(suspended_clear_color);
    fog_state.current = suspended_fog;
    fog_set(&fog_state.current);
    fog_apply();
    tasks_release_after_load();
    player_control_set(1);
    play_pads_reset();
    pads[player_pads[0]].press.clear = 1;
    channels_resume(CHANNELS_ALL);
    stream_sounds_resume();
    track_scale_state = TRACK_SCALE_FINISH;
    track_scale_end = 1.0F;
    float scale = track_scale;
    if (scale < 0.0F) {
        scale = 0.0F;
    }
    track_scale = scale;
    track_scale_step = (scale - 1.0F) / (float)track_scale_frames;
    hud_level_rest(1.0F);
    hud_shown = 1;
    map_suspended = 0;
}

void load_cover_start(void)
{
    if (!load_cover_active) {
        load_cover_active = 1;
        screen_fill_begin();
        hud_shown = 0;
        corner_icons_reset();
        loading_mark_steps = 0;
        loading_mark_slide = 0;
        loading_mark_state = LOADING_MARK_SLIDING_IN;
    }
    load_cover_queue();
}

// the cover's order in DRAW_LAST
#define LOAD_COVER_ORDER 0x1cb

void load_cover_queue(void)
{
    // @hack type: rect stores the rectangle as a Vector. a float[4] holds the
    // same four values
    Vector rect;
    rect.x = 0.0F;
    rect.y = 0.0F;
    rect.z = (float)present_parameters.BackBufferWidth;
    rect.w = (float)present_parameters.BackBufferHeight;
    FloatColor color;
    if (mission_play_outside_live_story()) {
        color.c[0] = 255.0F;
        color.c[1] = 255.0F;
        color.c[2] = 255.0F;
        color.c[3] = 255.0F;
    } else {
        color.c[0] = 128.0F;
        color.c[1] = 128.0F;
        color.c[2] = 128.0F;
        color.c[3] = 255.0F;
    }
    if (screen_flags & SCREEN_CAPTURED) {
        color.c[0] = 255.0F;
        color.c[1] = 255.0F;
        color.c[2] = 255.0F;
        color.c[3] = 255.0F;
        screen_clear_pending = 1;
        screen_clear_color = color;
    }
    screen_fill_queue(LOAD_COVER_ORDER, &rect.x, color.c);
    if (install_copy_status_take() == INSTALL_COPYING) {
        install_copy_command = INSTALL_COPY_PAUSE;
    }
}

void load_cover_end(void)
{
    if (load_cover_active == 1) {
        loading_mark_state = LOADING_MARK_SLIDING_OUT;
        hud_shown = 1;
        load_cover_active = 0;
    }
}

void play_effects_restore(void)
{
    sound_reverb_set(saved_game.reverb);
    lighting_move_start(saved_game.lighting, 0);
    fog_change_ask(saved_game.fog, 0);
    screen_shade.map_fade.preset = saved_game.shade_preset;
    screen_shade.map_fade.length = 1;
    screen_shade.map_fade.left = 1;
    screen_shade.map_fade.start = screen_shade.map_fade.current;
}
