
#include <string.h>
#include <winbase.h>
#ifdef NGB_ARM64
#include "pack_bindings.h"
#include "skips.h"
#endif
#include "camera/rig.h"
#include "character/move.h"
#include "character/query.h"
#include "contact/task.h"
#include "effect/run.h"
#include "effect/wind.h"
#include "file/block.h"
#include "file/list.h"
#include "file/load.h"
#include "file/pack.h"
#include "game/boot.h"
#include "game/frame.h"
#include "game/mode.h"
#include "game/play.h"
#include "game/world.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/drop.h"
#include "item/unit.h"
#include "map/load.h"
#include "math/vector.h"
#include "render/graphics.h"
#include "save/player_state.h"
#include "save/system_save.h"
#include "scene/command_codes.h"
#include "scene/commands.h"
#include "scene/list.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "scene/snapshot.h"
#include "screen/overlay.h"
#include "shadow/buffer.h"
#include "shadow/light.h"
#include "sound/play.h"
#include "system/compiler.h"
#include "system/main.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/sprite_animation.h"
#include "ui/text_box.h"
#include "unit/lookup.h"
#include "unit/remove.h"
#include "unit/unit.h"

enum SceneWaitStep {
    WAIT_OVER, // resume commands this step
    WAIT_COUNTED, // yield and advance both clocks
    WAIT_UNCOUNTED // yield for files with both clocks stopped
};

struct SceneWaitCommand {
    unsigned short code;
    unsigned short mode; // a SceneWaitMode
    union {
        unsigned short steps; // or the count SCENE_WAIT_CLOCK waits for
        unsigned short loads; // SCENE_WAIT_LOAD_QUEUE or scene_loads
        unsigned short kind; // character kind for SCENE_WAIT_ACTION
    };
    union {
        unsigned short owner; // file owner for SCENE_WAIT_LOADS
        unsigned short number; // character number for SCENE_WAIT_ACTION
        unsigned short stage;
    };
    unsigned short action;
    char pad_a[2];
};

struct SceneTaskCommand {
    unsigned short code;
    unsigned char task;
    unsigned char mode; // a SceneTaskMode
};

void scene_start(void);
void scene_units_ground(void);
void scene_commands_run(void);
int scene_wait_step(void);
void scene_command_wait(SceneWaitCommand **at);
void scene_command_clock_clear(unsigned short **at);
void scene_command_scene_start(unsigned short **at);
void scene_command_section(unsigned short **at);
unsigned short *scene_commands_seek(unsigned short *&place,
                                    unsigned short mark);
void scene_command_task(SceneTaskCommand **at);
void scene_command_end(unsigned short **at);
void scene_command_snapshot(unsigned short **at);

// command lengths in bytes. 0xffff ends the table
SceneCommandSize scene_command_sizes[SCENE_COMMAND_CODES + 1] = {
#include "scene/scene/scene_command_sizes.inc"
};

unsigned char unit_contact_off;

float focus_view_roll_before_scene;

float caster_view_roll_before_scene;

int scene_time_start;

// system_state.vertical_blanks at the last SCENE_COMMAND_END. nothing but that
// command reads it
int scene_time_end;

int scene_restores_sound;

SceneMadeUnit scene_made_units[SCENE_MADE_UNITS];

int scene_load_count;

int scene_reverb_before; // reverb_preset, for scene_end to put back

int scene_shade_fades;

SceneLoad scene_loads[SCENE_LOADS];

int scene_music_before; // music_playing, for scene_end to play again

unsigned short scene_wait_steps; // the steps SCENE_WAIT_STEPS has left

short scene_wait_mode; // a SceneWaitMode

// waits use scene_wait_clock. scene_clock follows scene_clock_steps.
// SCENE_COMMAND_CLOCK_CLEAR resets one counter at a time
unsigned short scene_wait_clock;

unsigned short scene_clock_steps;

unsigned short scene_skip; // a SCENE_SKIP_ value

// file-relative offsets. the first block contains the block IDs
unsigned int *scene_block_offsets;

unsigned short *scene_commands;

unsigned short *scene_command_at; // next opcode

int unread_8d3a74;

unsigned char scene_unit_grounding[UNITS];

Wind wind_before_scene;

struct D3DTexture *focus_shadow_texture_before_scene = 0;

// elapsed vertical blanks minus scene_wait_clock, clamped at zero. unused
int scene_time_span = 0;

unsigned char wind_saved = 0;

unsigned char scene_skipped;

// world_paused after the last step scene_task sat out for it, so 0 again once
// play resumes. nothing else reads it
unsigned char scene_hold_seen;

#define SCENE_KEY_SLOT 2 // where SCENE_KEY's bank goes

void scene_task(void)
{
    // @hack spelling: one struct holds the locals, with three in a union. each
    // can be a separate local
    struct {
        int menu_out;
        int running;
        union {
            unsigned short key;
            unsigned short *at;
            int skipped;
        };
        int wait_before;
    } state;
    // @hack spelling: memcpy copies the whole key into the union, though
    // state.key = SCENE_KEY is enough
    unsigned int key = SCENE_KEY;
    memcpy(&state.key, &key, sizeof(key));
    if (language == LANGUAGE_JAPANESE) {
        key_slots_take(1, &state.key, SCENE_KEY_SLOT);
    }
    if (display_mode != DISPLAY_MODE_60_OR_IMMEDIATE) {
        display_mode_next = DISPLAY_MODE_60_OR_IMMEDIATE;
    }
    frame_steps = 1;
    scene_start();
    unsigned char held = world_paused;
    int wait = WAIT_OVER;
    state.running = 1;
    scene_hold_seen = 0;
    state.menu_out = 0;
    scene_skipped = 0;
    state.skipped = 0;
    do {
        // @hack redundant: wait is stored through a reference behind a barrier,
        // though state.wait_before = wait is enough
        {
            int *const &wait_before = &state.wait_before;
            _ReadWriteBarrier();
            *wait_before = wait;
        }
        if (wait != WAIT_OVER) {
            scene_units_ground();
            task_leave(1);
            if (wait != WAIT_UNCOUNTED) {
                scene_wait_clock++;
                scene_clock = ++scene_clock_steps;
            }
            held = world_paused;
            wait = WAIT_OVER;
        }
        // while play is paused, only a scene waiting on files can advance
        if (held && !state.menu_out) {
            task_leave(1);
            held = world_paused;
            // @hack redundant: the test before the store to scene_hold_seen can
            // be omitted
            if (scene_hold_seen != held) {
                scene_hold_seen = held;
            }
            continue;
        }
        switch (scene_state) {
        case SCENE_IDLE:
            scene_end();
            state.running = 0;
            held = world_paused;
            break;
        case SCENE_RUNNING:
            scene_commands_run();
            held = world_paused;
            break;
        }
        if (scene_state == SCENE_IDLE) {
            continue;
        }
        wait = scene_wait_step();
        if (game_mode_running != MODE_ATTRACT &&
            (pads[player_pads[0]].pressed & PAD_START) &&
#ifdef NGB_ARM64
            // the port's app skips a scene that nobody has seen
            (ngb::skips_unseen || system_save.scenes_seen[scene_current]) &&
#else
            system_save.scenes_seen[scene_current] &&
#endif
            scene_skip == SCENE_SKIP_ON) {
            scene_skip = SCENE_SKIP_PRESSED;
            if (scene_wait_mode != SCENE_WAIT_LOADS &&
                scene_wait_mode != SCENE_WAIT_STAGE_FILES) {
                state.at = scene_command_at;
                scene_command_at =
                    scene_commands_seek(state.at, SCENE_MARK_SKIPPABLE);
                scene_state = SCENE_RUNNING;
                scene_skip = SCENE_SKIP_OFF;
                state.skipped = 1;
            }
        }
        // file waits share the menu pause counter
        if (wait == WAIT_UNCOUNTED && !held) {
            menus_out++;
            state.menu_out = 1;
        } else if (state.wait_before == WAIT_UNCOUNTED &&
                   wait != WAIT_UNCOUNTED && held) {
            if (menus_out > 0) {
                menus_out--;
            }
            state.menu_out = 0;
        }
    } while (state.running);
    if (state.skipped) {
        scene_skipped = 1;
    }
    task_end_current_inline();
}

// the kept script file must contain SCENE_BLOCK_COMMANDS
void scene_start(void)
{
    rumble_requests_reset_port(player_pads[0]);
    scene_state = SCENE_RUNNING;
    scene_wait_steps = 0;
    scene_wait_clock = 0;
    scene_clock_steps = 0;
    scene_skip = SCENE_SKIP_OFF;
    scene_current = scene_index;
    scene_sound_bank_file = FILE_KEY_NONE;
    scene_as_in_play = 0;
    scene_clock = 0;
#ifdef NGB_ARM64
    FileAddress start = 0;
#else
    FileAddress start;
#endif
    // @hack redundant: nothing reads end. passing file_range_kept a null end
    // removes the local
    FileAddress end;
    file_range_kept(scene_script_file(scene_index), &start, &end);
#ifdef NGB_ARM64
    scene_commands =
        (unsigned short *)ngb::scene_part((Pack *)start, SCENE_BLOCK_COMMANDS);
    scene_command_at = scene_commands;
#else
    scene_block_offsets = (unsigned int *)(start + ((Pack *)start)->offsets);
    unsigned short *keys = (unsigned short *)(start + scene_block_offsets[0]);
    int block = 0;
    while (keys[block] != SCENE_BLOCK_COMMANDS && keys[block] != PACK_IDS_END) {
        block++;
    }
    scene_commands = (unsigned short *)(start + scene_block_offsets[block]);
    scene_command_at = (unsigned short *)(start + scene_block_offsets[block]);
#endif
    unread_8d3a74 = 0;
    scene_load_count = 0;
    for (unsigned int i = 0; i < SCENE_LOADS; i++) {
        scene_loads[i].kind = SCENE_LOAD_END;
        scene_loads[i].number = 0;
        scene_loads[i].value = SCENE_LOAD_NO_VALUE;
    }
    scene_restores_sound = 1;
    scene_music_before = music_playing;
    scene_reverb_before = reverb_preset;
    scene_shade_fades = 0;
    for (unsigned int i = 0; i < SCENE_MADE_UNITS; i++) {
        scene_made_units[i].family = UNIT_NO_FAMILY;
        scene_made_units[i].kind = 0;
        scene_made_units[i].number = 0;
    }
    memset(scene_unit_grounding, 0, sizeof(scene_unit_grounding));
    // @hack redundant: a copy into load_list, which is cleared below
    load_list = load_list_kept;
    file_list_clear(&load_list_kept);
    file_list_clear(&load_list);
    player_state_save_with_map_in_frame(INSTALL_LIST_NONE, units[0].position,
                                        &units[0].matrices[0]);
    vector_copy3(&shadow_direction_before_scene, &shadow_direction);
    scene_unit_files_due = 1;
    focus_shadow_texture_before_scene = focus_shadow_texture;
    focus_view_roll_before_scene = focus_view_roll;
    caster_view_roll_before_scene = caster_view_roll;
    shadow_direction_set(SHADOW_DIRECTION_RESET_TILT,
                         SHADOW_DIRECTION_RESET_TURN);
    wind_before_scene = wind;
    wind.blowing = WIND_CALM;
    wind.stopped = 1;
    wind.strength = 0.0F;
    wind.gust_shape = WIND_WAVE_NONE;
    wind.wave_shape = WIND_WAVE_NONE;
    wind_saved = 1;
    item_units_finish_all(ITEM_FINISH_UNKEPT_AND_EQUIP);
}

void scene_units_ground(void)
{
    for (int i = 0; i < UNITS; i++) {
        unsigned char grounding = scene_unit_grounding[i];
        if (grounding) {
            switch (grounding) {
            case SCENE_GROUND_EACH_STEP:
                unit_step_to_ground(&units[i]);
                break;
            }
        }
    }
}

void scene_commands_run(void)
{
    unsigned short *at = scene_command_at;
    while (scene_state == SCENE_RUNNING) {
        switch (*at) {
        case SCENE_COMMAND_WAIT:
            scene_command_wait((SceneWaitCommand **)&at);
            break;
        case SCENE_COMMAND_CLOCK_CLEAR:
            scene_command_clock_clear(&at);
            break;
        case SCENE_COMMAND_SCENE_START:
            scene_command_scene_start(&at);
            // scene_start has put the new scene's first command there
            at = scene_command_at;
            break;
        case SCENE_COMMAND_SECTION:
            scene_command_section(&at);
            break;
        case SCENE_COMMAND_TASK:
            scene_command_task((SceneTaskCommand **)&at);
            break;
        case SCENE_COMMAND_END:
            scene_command_end(&at);
            break;
        case SCENE_COMMAND_SNAPSHOT:
            scene_command_snapshot(&at);
            break;
        case SCENE_COMMAND_LOAD:
            scene_command_load((SceneLoadCommand **)&at);
            break;
        case SCENE_COMMAND_CAMERA_FOLLOW:
            scene_command_camera_follow(&at);
            break;
        case SCENE_COMMAND_CAMERA_SCRIPT:
            scene_command_camera_script((SceneCameraScriptCommand **)&at);
            break;
        case SCENE_COMMAND_CAMERA_TARGET:
            scene_command_camera_target((SceneCameraTargetCommand **)&at);
            break;
        case SCENE_COMMAND_CAMERA_PATH:
            scene_command_camera_path((SceneCameraPathCommand **)&at);
            break;
        case SCENE_COMMAND_CAMERA_SUBJECT:
            scene_command_camera_subject((SceneUnitValueCommand **)&at);
            break;
        case SCENE_COMMAND_HUD_SHOWN:
            scene_command_hud_shown(&at);
            break;
        case SCENE_COMMAND_CHARACTER_MAKE:
            scene_command_character_make((SceneCharacterMakeCommand **)&at);
            break;
        case SCENE_COMMAND_CHARACTER_REMOVE:
            scene_command_character_remove((SceneUnitRemoveCommand **)&at);
            break;
        case SCENE_COMMAND_OBJECT_MAKE:
            scene_command_object_make((SceneObjectMakeCommand **)&at);
            break;
        case SCENE_COMMAND_OBJECT_REMOVE:
            scene_command_object_remove((SceneUnitRemoveCommand **)&at);
            break;
        case SCENE_COMMAND_ITEM_MAKE:
            scene_command_item_make((SceneItemMakeCommand **)&at);
            break;
        case SCENE_COMMAND_ITEM_REMOVE:
            scene_command_item_remove((SceneUnitRemoveCommand **)&at);
            break;
        case SCENE_COMMAND_STAGE_ADD:
            scene_command_stage_add(&at);
            break;
        case SCENE_COMMAND_STAGE_RELEASE:
            stage_files_release_listed(at[1]);
            at += 2;
            break;
        case SCENE_COMMAND_CHARACTER_MOVE:
            scene_command_character_move((SceneCharacterMoveCommand **)&at);
            break;
        case SCENE_COMMAND_OBJECT_MOVE:
            scene_command_object_move((SceneObjectMoveCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_SHOWN:
            scene_command_unit_shown((SceneUnitShownCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_POSE:
            scene_command_unit_pose((SceneUnitPoseCommand **)&at);
            break;
        case SCENE_COMMAND_CHARACTER_ENABLED:
            scene_command_character_enabled(
                (SceneCharacterEnabledCommand **)&at);
            break;
        case SCENE_COMMAND_TINT_FADE:
            scene_command_tint_fade((SceneTintFadeCommand **)&at);
            break;
        case SCENE_COMMAND_SCREEN_DISSOLVE:
            scene_command_screen_dissolve(&at);
            break;
        case SCENE_COMMAND_OVERLAY:
            scene_command_overlay((SceneOverlayCommand **)&at);
            break;
        case SCENE_COMMAND_TEXT_BOX_OPEN:
            scene_command_text_box_open((SceneTextBoxOpenCommand **)&at);
            break;
        case SCENE_COMMAND_TEXT_BOX_TWEEN:
            scene_command_text_box_tween((SceneTextBoxTweenCommand **)&at);
            break;
        case SCENE_COMMAND_TEXT_BOX_CLOSE:
            text_box_close(at[1]);
            at += 2;
            break;
        case SCENE_COMMAND_SPRITE_ANIMATION_START:
            scene_command_sprite_animation_start(
                (SceneSpriteAnimationCommand **)&at);
            break;
        case SCENE_COMMAND_SPRITE_TWEEN_ADD:
            scene_command_sprite_tween_add((SceneSpriteTweenCommand **)&at);
            break;
        case SCENE_COMMAND_SPRITE_ANIMATION_RESET:
            sprite_animation_reset(at[1]);
            at += 2;
            break;
        case SCENE_COMMAND_LIGHTING_MOVE:
            scene_command_lighting_move(&at);
            break;
        case SCENE_COMMAND_FOG_CHANGE:
            scene_command_fog_change(&at);
            break;
        case SCENE_COMMAND_SOUND:
            scene_command_sound((SceneSoundCommand **)&at);
            break;
        case SCENE_COMMAND_41:
            at += 4;
            break;
        case SCENE_COMMAND_HAND_SET:
            scene_command_hand_set((SceneHandSetCommand **)&at);
            break;
        case SCENE_COMMAND_EFFECT_REQUEST:
            scene_command_effect_request((SceneEffectRequestCommand **)&at);
            break;
        case SCENE_COMMAND_ITEM_BRING:
            scene_command_item_bring((SceneItemBringCommand **)&at);
            break;
        case SCENE_COMMAND_ITEM_HANG:
            scene_command_item_hang((SceneItemHangCommand **)&at);
            break;
        case SCENE_COMMAND_ITEM_PLACE:
            scene_command_item_place((SceneItemPlaceCommand **)&at);
            break;
        case SCENE_COMMAND_STAGED_PROGRAM:
            scene_command_staged_program((SceneStagedProgramCommand **)&at);
            break;
        case SCENE_COMMAND_CHARACTER_HEALTH:
            scene_command_character_health((SceneCharacterHealthCommand **)&at);
            break;
        case SCENE_COMMAND_LIGHT_DIRECTION:
            scene_command_light_direction((SceneLightDirectionCommand **)&at);
            break;
        case SCENE_COMMAND_MORPHS_SELECT:
            scene_command_morphs_select((SceneMorphsSelectCommand **)&at);
            break;
        case SCENE_COMMAND_LIGHT_FADES:
            scene_command_light_fades((SceneLightFadesCommand **)&at);
            break;
        case SCENE_COMMAND_AS_IN_PLAY:
            scene_as_in_play = at[1];
            at += 2;
            break;
        case SCENE_COMMAND_PLACE:
            scene_command_place((ScenePlaceCommand **)&at);
            break;
        case SCENE_COMMAND_LOOK_SLIDE:
            scene_command_look_slide((SceneLookSlideCommand **)&at);
            break;
        case SCENE_COMMAND_CLOTHS_RESET:
            scene_command_cloths_reset((SceneUnitCommand **)&at);
            break;
        case SCENE_COMMAND_KIND_EFFECTS_RESTART:
            scene_command_kind_effects_restart((SceneUnitCommand **)&at);
            break;
        case SCENE_COMMAND_ITEM_TURN:
            scene_command_item_turn((SceneItemTurnCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_CASTS_SHADOW:
            scene_command_unit_casts_shadow((SceneUnitValueCommand **)&at);
            break;
        case SCENE_COMMAND_CONTACT:
            scene_command_contact((SceneContactCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_SOUND:
            scene_command_unit_sound((SceneUnitSoundCommand **)&at);
            break;
        case SCENE_COMMAND_STAGE_SIGNAL:
            scene_command_stage_signal(&at);
            break;
        case SCENE_COMMAND_MOVE_CLEAR:
            scene_command_move_clear((SceneMoveClearCommand **)&at);
            break;
        case SCENE_COMMAND_OVERLAY_ALPHA:
            screen_overlay.alpha = at[1];
            at += 2;
            break;
        case SCENE_COMMAND_SOUND_SPACE:
            scene_command_sound_space((SceneSoundSpaceCommand **)&at);
            break;
        case SCENE_COMMAND_CAMERA_SHAKE:
            scene_command_camera_shake(&at);
            break;
        case SCENE_COMMAND_TIME_START:
            scene_command_time_start(&at);
            break;
        case SCENE_COMMAND_RIPPLE_FLATTEN:
            scene_command_ripple_flatten(&at);
            break;
        case SCENE_COMMAND_HAND_BRING:
            scene_command_hand_bring((SceneHandBringCommand **)&at);
            break;
        case SCENE_COMMAND_CLOTHS_HOLD:
            scene_command_cloths_hold((SceneUnitValueCommand **)&at);
            break;
        case SCENE_COMMAND_RANDOM_SEED:
            scene_command_random_seed((SceneRandomSeedCommand **)&at);
            break;
        case SCENE_COMMAND_SOUND_BANK:
            scene_command_sound_bank(&at);
            break;
        case SCENE_COMMAND_EFFECTS_END:
            effect_systems_end();
            at += 2;
            break;
        case SCENE_COMMAND_EFFECT_SETTING:
            scene_command_effect_setting(&at);
            break;
        case SCENE_COMMAND_PIECE_SHOWN:
            scene_command_piece_shown(&at);
            break;
        case SCENE_COMMAND_ROW_CHOICE:
            scene_command_row_choice((SceneRowChoiceCommand **)&at);
            break;
        case SCENE_COMMAND_MAP_FRAME_FLIP:
            scene_command_map_frame_flip(&at);
            break;
        case SCENE_COMMAND_MAP_MEMORY:
            scene_command_map_memory(&at);
            break;
        case SCENE_COMMAND_LIGHTING:
            scene_command_lighting(&at);
            break;
        case SCENE_COMMAND_FOG:
            scene_command_fog(&at);
            break;
        case SCENE_COMMAND_MORPH_SCRIPT:
            scene_command_morph_script((SceneMorphScriptCommand **)&at);
            break;
        case SCENE_COMMAND_CHARACTER_ROUTINE:
            scene_command_character_routine(
                (SceneCharacterRoutineCommand **)&at);
            break;
        case SCENE_COMMAND_MORPH_PULSE:
            scene_command_morph_pulse((SceneMorphPulseCommand **)&at);
            break;
        case SCENE_COMMAND_RUMBLE:
            scene_command_rumble(&at);
            break;
        case SCENE_COMMAND_MUSIC_FADE:
            scene_command_music_fade((SceneMusicFadeCommand **)&at);
            break;
        case SCENE_COMMAND_CHARACTER_ITEMS:
            scene_command_character_items((SceneCharacterItemsCommand **)&at);
            break;
        case SCENE_COMMAND_HUNG_ITEMS_SHOWN:
            scene_command_hung_items_shown((SceneHungItemsShownCommand **)&at);
            break;
        case SCENE_COMMAND_MATERIAL_FADE:
            scene_command_material_fade((SceneMaterialFadeCommand **)&at);
            break;
        case SCENE_COMMAND_MUSIC_HOLD:
            scene_command_music_hold(&at);
            break;
        case SCENE_COMMAND_PLACEMENTS_QUEUE:
            scene_command_placements_queue((ScenePlacementsQueueCommand **)&at);
            break;
        case SCENE_COMMAND_PART_USED:
            scene_command_part_used((ScenePartUsedCommand **)&at);
            break;
        case SCENE_COMMAND_CAMERA_WAVES:
            scene_command_camera_waves((SceneCameraWavesCommand **)&at);
            break;
        case SCENE_COMMAND_WIND:
            scene_command_wind((SceneWindCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_ROUTINE:
            scene_command_unit_routine((SceneUnitRoutineCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_GROUNDING:
            scene_command_unit_grounding((SceneUnitValueCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_SCALE:
            scene_command_unit_scale((SceneUnitScaleCommand **)&at);
            break;
        case SCENE_COMMAND_UNIT_POINT_SOUND:
            scene_command_unit_point_sound((SceneUnitPointSoundCommand **)&at);
            break;
        case SCENE_COMMAND_CLOTH_NORMALS:
            scene_command_cloth_normals((SceneClothCommand **)&at);
            break;
        case SCENE_COMMAND_CLOTH_KEEP_ABOVE:
            scene_command_cloth_keep_above((SceneClothCommand **)&at);
            break;
        case SCENE_COMMAND_CLOTH_STIFFNESS:
            scene_command_cloth_stiffness((SceneClothStiffnessCommand **)&at);
            break;
        case SCENE_COMMAND_SWINGS_KICK:
            scene_command_swings_kick((SceneSwingsKickCommand **)&at);
            break;
        case SCENE_COMMAND_MUSIC:
            scene_command_music((SceneMusicCommand **)&at);
            break;
        case SCENE_COMMAND_SLOT_ITEMS:
            scene_command_slot_items(&at);
            break;
        case SCENE_COMMAND_SHADE_FADE:
            scene_command_shade_fade((SceneShadeFadeCommand **)&at);
            break;
        case SCENE_COMMAND_DROP_CHANCE:
            scene_command_drop_chance((SceneDropChanceCommand **)&at);
            break;
        case SCENE_COMMAND_PLAYER_SLOT_BLOCKS:
            player_slot_blocks_set();
            // falls through
        case SCENE_COMMAND_4:
        case SCENE_COMMAND_40:
        case SCENE_COMMAND_42:
        case SCENE_COMMAND_50:
            at += 2;
            break;
        case SCENE_COMMAND_DAMAGE_GUARD:
            scene_command_damage_guard(&at);
            break;
        case SCENE_COMMAND_CHARACTER_POINTS:
            scene_command_character_points((SceneUnitValueCommand **)&at);
            break;
        }
    }
    scene_command_at = at;
}

// track_play_fading_in triples this duration when restoring the music
#define MUSIC_RISE_FRAMES 30

void scene_end(void)
{
    if (scene_current == SCENE_NONE) {
        return;
    }
    scene_index = SCENE_NONE;
    scene_current = SCENE_NONE;
    unit_contact_off &=
        ~(CONTACT_OFF_PUSH | CONTACT_OFF_SETTLE | CONTACT_OFF_STRIKE);
    camera_rig_shake(camera_system.current, CAMERA_SHAKE_STOP);
    camera_rig_waves_set(camera_system.current, 0);
    // @hack redundant: a copy into load_list, which is cleared below
    load_list = load_list_kept;
    file_list_clear(&load_list_kept);
    file_list_clear(&load_list);
    shadow_scene_end();
    wind = wind_before_scene;
    wind_saved = 0;
    if (scene_restores_sound) {
        channels_stop(CHANNELS_ALL);
        stream_sounds_end(0);
        sound_reverb_set(scene_reverb_before);
        music_play_fading_in(scene_music_before, 100, MUSIC_RISE_FRAMES);
    }
    effect_systems_end();
    drops_clear();
    if (scene_shade_fades > 0) {
        scene_shade_fades = 0;
    }
    scene_shade_fades--;
    scene_clock = 0;
    rumble_requests_reset_port(player_pads[0]);
    scene_state = SCENE_IDLE;
}

// return the scheduling decision for this step, including the last wait step
int scene_wait_step(void)
{
    int result = WAIT_OVER;
    scene_state = SCENE_RUNNING;
    if (scene_wait_mode == SCENE_WAIT_STEPS) {
        if (scene_wait_steps > 0) {
            scene_wait_steps--;
            result = WAIT_COUNTED;
            if (scene_wait_steps != 0) {
                scene_state = SCENE_WAITING;
            }
        }
    } else if (scene_wait_mode == SCENE_WAIT_CLOCK) {
        // @hack redundant: scene_command_wait converts this to SCENE_WAIT_STEPS
    } else if (scene_wait_mode == SCENE_WAIT_LOADS) {
        if (scene_wait_kind == SCENE_WAIT_LOAD_QUEUE) {
            if (load_queue_busy()) {
                result = WAIT_UNCOUNTED;
                scene_state = SCENE_WAITING;
            }
        } else {
            load_list_fill_from_scene_loads();
            if (!file_list_is_resident(0, 0, &load_list, scene_wait_operand,
                                       0)) {
                result = WAIT_UNCOUNTED;
                scene_state = SCENE_WAITING;
            }
        }
    } else if (scene_wait_mode == SCENE_WAIT_STAGE_FILES) {
        if (!stage_files_found(scene_wait_operand)) {
            result = WAIT_UNCOUNTED;
            scene_state = SCENE_WAITING;
        }
    } else if (scene_wait_mode == SCENE_WAIT_ACTION) {
        // @bug logic: skipping unit_kind_remap misses replacement characters,
        // so the wait ends immediately
        //
        // @hack spelling: compare local copies of scene_wait_operand and
        // scene_wait_kind instead of reading both globals in the loop
        unsigned short number = scene_wait_operand;
        unsigned short kind = scene_wait_kind;
        for (int i = 0; i < UNITS; i++) {
            if (units[i].family == UNIT_CHARACTER && kind == units[i].kind &&
                number == units[i].number) {
                if (scene_wait_action !=
                    unit_move_action(&units[i], units[i].move)) {
                    result = WAIT_COUNTED;
                    scene_state = SCENE_WAITING;
                }
                break;
            }
        }
    } else if (scene_wait_mode == SCENE_WAIT_PAD_START) {
        // @bug logic: only port 0 can end this wait. the skip and A+Back tests
        // use the active player's port
        if (!(pads[0].pressed & PAD_START)) {
            result = WAIT_COUNTED;
            scene_state = SCENE_WAITING;
        }
    } else if (scene_wait_mode == SCENE_WAIT_PAD_A_WITH_BACK) {
        if (!(pads[player_pads[0]].pressed & PAD_A) ||
            !(pads[player_pads[0]].held & PAD_BACK)) {
            result = WAIT_COUNTED;
            scene_state = SCENE_WAITING;
        }
    }
    return result;
}

void load_list_fill_from_scene_loads(void)
{
    file_list_clear(&load_list);
    for (int i = 0; i < scene_load_count; i++) {
        SceneListEntry entry;
        entry.kind = scene_loads[i].kind;
        entry.number = scene_loads[i].number;
        entry.value = scene_loads[i].value;
        if (scene_loads[i].kind != SCENE_LOAD_END) {
            scene_list_entry_add(&entry);
        }
    }
}

unsigned char scene_kind_family(unsigned short kind)
{
    unsigned char family = UNIT_NO_FAMILY;
    switch (kind) {
    case SCENE_LOAD_CHARACTER:
        family = UNIT_CHARACTER;
        break;
    case SCENE_LOAD_OBJECT:
        family = UNIT_OBJECT;
        break;
    case SCENE_LOAD_ITEM:
    case SCENE_LOAD_ITEM_KEY:
        family = UNIT_ITEM;
        break;
    // @hack redundant: a case that stores the result it holds already
    case SCENE_LOAD_STAGE:
        family = UNIT_NO_FAMILY;
        break;
    }
    return family;
}

void *scene_block(unsigned short key)
{
    void *block = 0;
#ifdef NGB_ARM64
    FileAddress start = 0;
#else
    FileAddress start;
#endif
    // @hack redundant: end has no readers, so file_range_kept can take a null
    // pointer there
    FileAddress end;
    file_range_kept(scene_script_file(scene_index), &start, &end);
    if (start) {
#ifdef NGB_ARM64
        block = ngb::scene_part((Pack *)start, key);
#else
        unsigned short *keys =
            (unsigned short *)(start + scene_block_offsets[0]);
        for (int i = 0;; i++) {
            if (key == keys[i]) {
                block = (void *)(start + scene_block_offsets[i]);
                break;
            }
            if (keys[i] == PACK_IDS_END) {
                break;
            }
        }
#endif
    }
    return block;
}

void *pack_find(Pack *pack, unsigned short id)
{
    int *entries = (int *)((char *)pack + pack->offsets);
    unsigned short *ids = (unsigned short *)((char *)pack + entries[0]);
    void *part = 0;
    for (int i = 0;; i++) {
        if (id == ids[i]) {
            part = (char *)pack + entries[i];
            break;
        }
        if (ids[i] == PACK_IDS_END) {
            break;
        }
    }
    return part;
}

int scene_unit_find(unsigned short family, unsigned short kind, int number)
{
    unsigned short remapped = unit_kind_remap(family, kind);
    int i = 0;
    do {
        if (family == units[i].family && remapped == units[i].kind &&
            number == units[i].number) {
            break;
        }
        i++;
    } while (i < UNITS);
    return i;
}

void scene_command_wait(SceneWaitCommand **at)
{
    SceneWaitCommand *command = *at;
    // @hack spelling: read the mode through a pointer for the first test,
    // then use command->mode for the rest
    short *mode = &scene_wait_mode;
    scene_state = SCENE_WAITING;
    *mode = command->mode;
    if (*mode == SCENE_WAIT_STEPS) {
        scene_wait_steps = command->steps;
    } else if (command->mode == SCENE_WAIT_CLOCK) {
        int left = command->steps - scene_wait_clock;
        scene_wait_steps = left > 0 ? left : 1;
        *mode = SCENE_WAIT_STEPS;
    } else if (command->mode == SCENE_WAIT_LOADS) {
        scene_wait_steps = 1;
        scene_wait_kind = command->loads;
        scene_wait_operand = command->owner;
    } else if (command->mode == SCENE_WAIT_ACTION) {
        scene_wait_steps = 1;
        scene_wait_kind = command->kind;
        scene_wait_operand = command->number;
        scene_wait_action = command->action;
    } else if (command->mode == SCENE_WAIT_PAD_START) {
        scene_wait_steps = 1;
    } else if (command->mode == SCENE_WAIT_PAD_A_WITH_BACK) {
        scene_wait_steps = 1;
    } else if (command->mode == SCENE_WAIT_STAGE_FILES) {
        scene_wait_steps = 1;
        scene_wait_operand = command->stage;
    }
    *at = command + 1;
}

void scene_command_clock_clear(unsigned short **at)
{
    unsigned short *command = *at;
    if (command[1] == SCENE_CLOCK_CLEAR_WAIT) {
        scene_wait_clock = 0;
    } else {
        scene_clock_steps = 0;
    }
    *at = command + 2;
}

// chaining bypasses scene_end. the old scene stays unseen and the new one
// saves the current music and wind as its own starting values
void scene_command_scene_start(unsigned short **at)
{
    unsigned short *command = *at;
    scene_index = command[1];
    scene_start();
    *at = command + 2;
}

void scene_command_section(unsigned short **at)
{
    unsigned short *place = *at;
    unsigned short mark = place[1];
    place += 2;
    switch (mark) {
    case SCENE_MARK_SKIPPABLE:
        scene_skip = SCENE_SKIP_ON;
        break;
    case SCENE_MARK_SKIP_TARGET:
        scene_skip = SCENE_SKIP_OFF;
        place = scene_commands_seek(place, SCENE_MARK_SKIP_TARGET);
        break;
    case SCENE_MARK_UNSKIPPABLE:
        scene_skip = SCENE_SKIP_OFF;
        break;
    case SCENE_MARK_NOT_LANGUAGE_0:
        if (language == LANGUAGE_JAPANESE) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_LANGUAGE_0);
        }
        break;
    case SCENE_MARK_NOT_LANGUAGE_1:
        if (language == LANGUAGE_ENGLISH) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_LANGUAGE_1);
        }
        break;
    case SCENE_MARK_NOT_LANGUAGE_2:
        if (language == 2) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_LANGUAGE_2);
        }
        break;
    case SCENE_MARK_NOT_LANGUAGE_3:
        if (language == 3) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_LANGUAGE_3);
        }
        break;
    case SCENE_MARK_NOT_LANGUAGE_4:
        if (language == 4) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_LANGUAGE_4);
        }
        break;
    case SCENE_MARK_NOT_LANGUAGE_5:
        if (language == 5) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_LANGUAGE_5);
        }
        break;
    case SCENE_MARK_LANGUAGE_0:
        if (language != LANGUAGE_JAPANESE) {
            place = scene_commands_seek(place, SCENE_MARK_LANGUAGE_0);
        }
        break;
    case SCENE_MARK_LANGUAGE_1:
        if (language != LANGUAGE_ENGLISH) {
            place = scene_commands_seek(place, SCENE_MARK_LANGUAGE_1);
        }
        break;
    case SCENE_MARK_LANGUAGE_2:
        if (language != 2) {
            place = scene_commands_seek(place, SCENE_MARK_LANGUAGE_2);
        }
        break;
    case SCENE_MARK_LANGUAGE_3:
        if (language != 3) {
            place = scene_commands_seek(place, SCENE_MARK_LANGUAGE_3);
        }
        break;
    case SCENE_MARK_LANGUAGE_4:
        if (language != 4) {
            place = scene_commands_seek(place, SCENE_MARK_LANGUAGE_4);
        }
        break;
    case SCENE_MARK_LANGUAGE_5:
        if (language != 5) {
            place = scene_commands_seek(place, SCENE_MARK_LANGUAGE_5);
        }
        break;
    case SCENE_MARK_NOT_VOICE_0:
        if (system_save.voice_language == LANGUAGE_JAPANESE) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_VOICE_0);
        }
        break;
    case SCENE_MARK_NOT_VOICE_1:
        if (system_save.voice_language == LANGUAGE_ENGLISH) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_VOICE_1);
        }
        break;
    case SCENE_MARK_NOT_VOICE_2:
        if (system_save.voice_language == 2) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_VOICE_2);
        }
        break;
    case SCENE_MARK_NOT_VOICE_3:
        if (system_save.voice_language == 3) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_VOICE_3);
        }
        break;
    case SCENE_MARK_NOT_VOICE_4:
        if (system_save.voice_language == 4) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_VOICE_4);
        }
        break;
    case SCENE_MARK_NOT_VOICE_5:
        if (system_save.voice_language == 5) {
            place = scene_commands_seek(place, SCENE_MARK_NOT_VOICE_5);
        }
        break;
    case SCENE_MARK_VOICE_0:
        if (system_save.voice_language != LANGUAGE_JAPANESE) {
            place = scene_commands_seek(place, SCENE_MARK_VOICE_0);
        }
        break;
    case SCENE_MARK_VOICE_1:
        // @bug logic: the English voice section skips English and runs for
        // every other language. the other voice sections test !=
        if (system_save.voice_language == LANGUAGE_ENGLISH) {
            place = scene_commands_seek(place, SCENE_MARK_VOICE_1);
        }
        break;
    case SCENE_MARK_VOICE_2:
        if (system_save.voice_language != 2) {
            place = scene_commands_seek(place, SCENE_MARK_VOICE_2);
        }
        break;
    case SCENE_MARK_VOICE_3:
        if (system_save.voice_language != 3) {
            place = scene_commands_seek(place, SCENE_MARK_VOICE_3);
        }
        break;
    case SCENE_MARK_VOICE_4:
        if (system_save.voice_language != 4) {
            place = scene_commands_seek(place, SCENE_MARK_VOICE_4);
        }
        break;
    case SCENE_MARK_VOICE_5:
        if (system_save.voice_language != 5) {
            place = scene_commands_seek(place, SCENE_MARK_VOICE_5);
        }
        break;
    }
    *at = place;
}

// advance past the closing mark or stop at SCENE_COMMAND_END. an invalid
// opening mark leaves end unset. an unknown opcode stalls the scan
unsigned short *scene_commands_seek(unsigned short *&place, unsigned short mark)
{
    unsigned short end;
    switch (mark) {
    case SCENE_MARK_SKIPPABLE:
        end = SCENE_MARK_SKIP_TARGET;
        break;
    case SCENE_MARK_SKIP_TARGET:
        end = SCENE_MARK_SKIP_TARGET_END;
        break;
    case SCENE_MARK_NOT_LANGUAGE_0:
    case SCENE_MARK_NOT_LANGUAGE_1:
    case SCENE_MARK_NOT_LANGUAGE_2:
    case SCENE_MARK_NOT_LANGUAGE_3:
    case SCENE_MARK_NOT_LANGUAGE_4:
    case SCENE_MARK_NOT_LANGUAGE_5:
    case SCENE_MARK_LANGUAGE_0:
    case SCENE_MARK_LANGUAGE_1:
    case SCENE_MARK_LANGUAGE_2:
    case SCENE_MARK_LANGUAGE_3:
    case SCENE_MARK_LANGUAGE_4:
    case SCENE_MARK_LANGUAGE_5:
        end = SCENE_MARK_LANGUAGE_END;
        break;
    case SCENE_MARK_NOT_VOICE_0:
    case SCENE_MARK_NOT_VOICE_1:
    case SCENE_MARK_NOT_VOICE_2:
    case SCENE_MARK_NOT_VOICE_3:
    case SCENE_MARK_NOT_VOICE_4:
    case SCENE_MARK_NOT_VOICE_5:
    case SCENE_MARK_VOICE_0:
    case SCENE_MARK_VOICE_1:
    case SCENE_MARK_VOICE_2:
    case SCENE_MARK_VOICE_3:
    case SCENE_MARK_VOICE_4:
    case SCENE_MARK_VOICE_5:
        end = SCENE_MARK_VOICE_END;
        break;
    }
    while (*place != SCENE_COMMAND_END) {
        if (*place == SCENE_COMMAND_SECTION) {
            place++;
            if (end == *place) {
                place++;
                break;
            }
            place++;
        } else if (*place < SCENE_COMMAND_CODES) {
            place = (unsigned short *)((char *)place +
                                       scene_command_sizes[*place].size);
        }
    }
    return place;
}

void scene_command_task(SceneTaskCommand **at)
{
    SceneTaskCommand *command = *at;
    // @bug logic: the mode is a byte, so it is never SCENE_TASK_RELEASE or
    // SCENE_TASK_HOLD. no scene can hold a task or release it
    switch (command->mode) {
    case SCENE_TASK_END:
        task_end(command->task);
        break;
    case SCENE_TASK_RELEASE: {
        Task *task = &tasks[command->task];
        task->flags &= ~TASK_HELD;
        break;
    }
    case SCENE_TASK_HOLD: {
        Task *task = &tasks[command->task];
        if (task->flags & TASK_ALIVE) {
            task->flags |= TASK_HELD;
        }
        break;
    }
    }
    *at = command + 1;
}

void scene_command_end(unsigned short **at)
{
    unsigned short *command = *at;
    // @hack redundant: a barrier splits the read of *at from its store, though
    // *at += 2 is enough
    _ReadWriteBarrier();
    *at = command + 2;
    system_save.scenes_seen[scene_current] = 1;
    scene_time_end = system_state.vertical_blanks;
    // @hack redundant: clocked stores scene_time_end - scene_wait_clock and
    // a one-pass loop reads scene_time_start. a single subtraction chain
    // would compute the same span
    unsigned int clocked = scene_time_end - scene_wait_clock;
    int start = 0;
    for (int i = 0; i < 1; i++) {
        start = scene_time_start;
    }
    scene_state = SCENE_IDLE;
    scene_time_span = clocked - start;
    if (scene_time_span < 0) {
        scene_time_span = 0;
    }
}

void scene_command_snapshot(unsigned short **at)
{
    unsigned short *command = *at;
    switch (command[1]) {
    case SCENE_SNAPSHOT_SAVE:
        effect_systems_end();
        play_snapshot_save();
        break;
    case SCENE_SNAPSHOT_RESTORE:
        effect_systems_end();
        units_remove_all();
        item_units_take_requests();
        play_snapshot_restore();
        break;
    case SCENE_SNAPSHOT_UNITS_REMOVE:
        units_remove_all();
        item_units_take_requests();
        break;
    }
    *at = command + 2;
}
