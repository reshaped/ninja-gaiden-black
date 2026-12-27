// each handler consumes the command at *at and advances to the next one
#ifndef SCENE_COMMANDS_H
#define SCENE_COMMANDS_H

struct SceneCameraPathCommand;
struct SceneCameraScriptCommand;
struct SceneCameraTargetCommand;
struct SceneCameraWavesCommand;
struct SceneCharacterEnabledCommand;
struct SceneCharacterHealthCommand;
struct SceneCharacterItemsCommand;
struct SceneCharacterMakeCommand;
struct SceneCharacterMoveCommand;
struct SceneCharacterRoutineCommand;
struct SceneClothCommand;
struct SceneClothStiffnessCommand;
struct SceneContactCommand;
struct SceneDropChanceCommand;
struct SceneEffectRequestCommand;
struct SceneHandBringCommand;
struct SceneHandSetCommand;
struct SceneHungItemsShownCommand;
struct SceneItemBringCommand;
struct SceneItemHangCommand;
struct SceneItemMakeCommand;
struct SceneItemPlaceCommand;
struct SceneItemTurnCommand;
struct SceneLightDirectionCommand;
struct SceneLightFadesCommand;
struct SceneLoadCommand;
struct SceneLookSlideCommand;
struct SceneMaterialFadeCommand;
struct SceneMorphPulseCommand;
struct SceneMorphScriptCommand;
struct SceneMorphsSelectCommand;
struct SceneMoveClearCommand;
struct SceneMusicCommand;
struct SceneMusicFadeCommand;
struct SceneObjectMakeCommand;
struct SceneObjectMoveCommand;
struct SceneOverlayCommand;
struct ScenePartUsedCommand;
struct ScenePlaceCommand;
struct ScenePlacementsQueueCommand;
struct SceneRandomSeedCommand;
struct SceneRowChoiceCommand;
struct SceneShadeFadeCommand;
struct SceneSoundCommand;
struct SceneSoundSpaceCommand;
struct SceneSpriteAnimationCommand;
struct SceneSpriteTweenCommand;
struct SceneStagedProgramCommand;
struct SceneSwingsKickCommand;
struct SceneTextBoxOpenCommand;
struct SceneTextBoxTweenCommand;
struct SceneTintFadeCommand;
struct SceneUnitPointSoundCommand;
struct SceneUnitPoseCommand;
struct SceneUnitRemoveCommand;
struct SceneUnitRoutineCommand;
struct SceneUnitScaleCommand;
struct SceneUnitShownCommand;
struct SceneUnitSoundCommand;
struct SceneWindCommand;

// commands identify units by kind and number. scene_kind_family maps
// SceneLoadKind to a unit family. scene_unit_find remaps kinds before
// lookup. direct comparisons miss replacement units. a missing unit
// normally skips the command

// wildcard for handlers that support multiple units
#define SCENE_EVERY_KIND 0xffff

struct SceneUnitCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
};

struct SceneUnitValueCommand {
    unsigned short code;
    unsigned short load_kind; // a SceneLoadKind
    unsigned short kind;
    unsigned short number;
    unsigned short value;
    char pad_a[2];
};

// load, unload or keep files according to SceneLoadMode
void scene_command_load(SceneLoadCommand **at);
// have the current camera rig follow the player
void scene_command_camera_follow(unsigned short **at);
// start a script at a label or change its exit mode. SCENE_LOAD_CAMERA_PATHS
// files must be in kept blocks
void scene_command_camera_script(SceneCameraScriptCommand **at);
// CAMERA_TARGET_NONE, CAMERA_TARGET_CROWD and path targets leave
// parameters uninitialized
void scene_command_camera_target(SceneCameraTargetCommand **at);
// requires SCENE_BLOCK_CAMERA_PATHS or a kept camera path file.
// CAMERA_TARGET_PATH_WIDTH leaves width uninitialized for external files
void scene_command_camera_path(SceneCameraPathCommand **at);
// follow a unit part or return to the player
void scene_command_camera_subject(SceneUnitValueCommand **at);
// set hud_shown. any value but 1 also resets the corner icons
void scene_command_hud_shown(unsigned short **at);
// create the character, clear its move and record it in scene_made_units
void scene_command_character_make(SceneCharacterMakeCommand **at);
// remove one character. EVERY_CHARACTER removes all of them
void scene_command_character_remove(SceneUnitRemoveCommand **at);
// record the new object in scene_made_units
void scene_command_object_make(SceneObjectMakeCommand **at);
void scene_command_object_remove(SceneUnitRemoveCommand **at);
// record the new item in scene_made_units
void scene_command_item_make(SceneItemMakeCommand **at);
void scene_command_item_remove(SceneUnitRemoveCommand **at);
// add a stage to script_stages and wait for it to load
void scene_command_stage_add(unsigned short **at);
// start a motion without a move, or play the move assigned to a slot
void scene_command_character_move(SceneCharacterMoveCommand **at);
// restart the object in the specified move
void scene_command_object_move(SceneObjectMoveCommand **at);
void scene_command_unit_shown(SceneUnitShownCommand **at);
// set position and rotation
void scene_command_unit_pose(SceneUnitPoseCommand **at);

// enable or disable one character or all of them with SCENE_EVERY_KIND
void scene_command_character_enabled(SceneCharacterEnabledCommand **at);
// fade the screen to or from black or white, or stop every tint
void scene_command_tint_fade(SceneTintFadeCommand **at);
// crossfade from the current frame
void scene_command_screen_dissolve(unsigned short **at);
// start, fade out or stop the screen's overlay
void scene_command_overlay(SceneOverlayCommand **at);
// open a scene text box if subtitles are enabled. the label's draw order
// remains uninitialized
void scene_command_text_box_open(SceneTextBoxOpenCommand **at);
void scene_command_text_box_tween(SceneTextBoxTweenCommand **at);
void scene_command_sprite_animation_start(SceneSpriteAnimationCommand **at);
// sprite animation tweens leave pulse and cubic parameters uninitialized
void scene_command_sprite_tween_add(SceneSpriteTweenCommand **at);
void scene_command_lighting_move(unsigned short **at);
void scene_command_fog_change(unsigned short **at);

// start or stop sound effects or music according to SceneSoundKind
void scene_command_sound(SceneSoundCommand **at);
// equip the numbered item in a hand slot. item_number 0 lets
// character_hand_set choose the unit
void scene_command_hand_set(SceneHandSetCommand **at);
// skip two-unit effects if either unit is missing
void scene_command_effect_request(SceneEffectRequestCommand **at);
// spawn by key using the original item ID even when a replacement exists
void scene_command_item_bring(SceneItemBringCommand **at);
// attach an item. replacement carriers fail lookup
void scene_command_item_hang(SceneItemHangCommand **at);
// place in world or unit space. replacement items and units fail lookup
void scene_command_item_place(SceneItemPlaceCommand **at);
// run a staged character program at a label if the scene provides one
void scene_command_staged_program(SceneStagedProgramCommand **at);
// set one health word. the first word also updates health_total. changing
// player health this way during play sends the game back to MODE_ATTRACT
void scene_command_character_health(SceneCharacterHealthCommand **at);
void scene_command_light_direction(SceneLightDirectionCommand **at);
// move the selected morph weight to its target and the others to zero
void scene_command_morphs_select(SceneMorphsSelectCommand **at);
// fade between lights in the same list
void scene_command_light_fades(SceneLightFadesCommand **at);
// preload a map and stage or switch to them
void scene_command_place(ScenePlaceCommand **at);
// blend between look targets or resume tracking
void scene_command_look_slide(SceneLookSlideCommand **at);
// reset cloth and morph springs. skip cloth on hidden units.
// SCENE_EVERY_KIND selects all units
void scene_command_cloths_reset(SceneUnitCommand **at);
// restart effects on one unit or all units with SCENE_EVERY_KIND
void scene_command_kind_effects_restart(SceneUnitCommand **at);
// rotate the item unless it has a replacement
void scene_command_item_turn(SceneItemTurnCommand **at);
void scene_command_unit_casts_shadow(SceneUnitValueCommand **at);
// toggle contact passes. SCENE_EVERY_KIND changes the defaults for future
// units. direct lookup misses replacement units
void scene_command_contact(SceneContactCommand **at);
// start a sound at a unit's position
void scene_command_unit_sound(SceneUnitSoundCommand **at);

// raise a stage's signal, or free it (stage/dispatch.h)
void scene_command_stage_signal(unsigned short **at);
// clear the current move and set the character's move class
void scene_command_move_clear(SceneMoveClearCommand **at);
// change reverb or a default sound distance, or restore all three
void scene_command_sound_space(SceneSoundSpaceCommand **at);
// shake the current camera rig
void scene_command_camera_shake(unsigned short **at);
// reset scene units and start timing the scene
void scene_command_time_start(unsigned short **at);
// flatten the ripples in this frame. an operand other than 0 does nothing
void scene_command_ripple_flatten(unsigned short **at);
// spawn the item assigned to a character's hand slot
void scene_command_hand_bring(SceneHandBringCommand **at);
// freeze or release cloth on visible units. SCENE_EVERY_KIND selects all
void scene_command_cloths_hold(SceneUnitValueCommand **at);
// reseed rand and reset system_state.frame_count
void scene_command_random_seed(SceneRandomSeedCommand **at);
// select a bank from scene_sound_bank_files
void scene_command_sound_bank(unsigned short **at);
// change one of an effect kind's settings (effect/request.h)
void scene_command_effect_setting(unsigned short **at);
void scene_command_piece_shown(unsigned short **at);
// pin a file row for a unit kind or stage, or clear all choices
void scene_command_row_choice(SceneRowChoiceCommand **at);
// switch to the other map frame and update map_current
void scene_command_map_frame_flip(unsigned short **at);
// save or restore events and placements for the current map
void scene_command_map_memory(unsigned short **at);
// apply scene lighting if available or restore the saved lighting
void scene_command_lighting(unsigned short **at);
// apply or restore fog
void scene_command_fog(unsigned short **at);

// add a morph script or remove all scripts. both require a live unit.
// adding one also requires SCENE_BLOCK_MORPH_SCRIPTS
void scene_command_morph_script(SceneMorphScriptCommand **at);
// start a routine. the character lookup is unchecked
void scene_command_character_routine(SceneCharacterRoutineCommand **at);
// pulse one morph weight from 1 to 0
void scene_command_morph_pulse(SceneMorphPulseCommand **at);
// rumble the player's pad (input/rumble.h)
void scene_command_rumble(unsigned short **at);
// fade the music to a percent of its volume
void scene_command_music_fade(SceneMusicFadeCommand **at);
// finish, show, hide or equip items according to SceneCharacterItemsMode
void scene_command_character_items(SceneCharacterItemsCommand **at);
// show or hide attached items. SCENE_EVERY_KIND selects all items
void scene_command_hung_items_shown(SceneHungItemsShownCommand **at);
// fade a unit's model to the specified material colors
void scene_command_material_fade(SceneMaterialFadeCommand **at);
// keep the current sounds, music and reverb after the scene ends.
// SceneMusicHold also controls whether map music can take over
void scene_command_music_hold(unsigned short **at);
// queue a stage with the requested unit families
void scene_command_placements_queue(ScenePlacementsQueueCommand **at);
// toggle a part on a unit or its matching children. direct lookup misses
// replacement children
void scene_command_part_used(ScenePartUsedCommand **at);
// start or stop camera waves without distance attenuation
void scene_command_camera_waves(SceneCameraWavesCommand **at);
void scene_command_wind(SceneWindCommand **at);
// run a routine on a unit or all its matching children
void scene_command_unit_routine(SceneUnitRoutineCommand **at);
// ground the unit each step while the low byte is 1
void scene_command_unit_grounding(SceneUnitValueCommand **at);
void scene_command_unit_scale(SceneUnitScaleCommand **at);
// start a sound at a unit's position or one of its points
void scene_command_unit_point_sound(SceneUnitPointSoundCommand **at);
// toggle per-step updates to cloth normals
void scene_command_cloth_normals(SceneClothCommand **at);
// toggle the lower limit on cloth height at the unit's position
void scene_command_cloth_keep_above(SceneClothCommand **at);
// negative cloth indices write before the part's cloth array
void scene_command_cloth_stiffness(SceneClothStiffnessCommand **at);
// kick the visible swing nodes in the specified mesh range
void scene_command_swings_kick(SceneSwingsKickCommand **at);
// set or release event music, or toggle its override
void scene_command_music(SceneMusicCommand **at);
void scene_command_slot_items(unsigned short **at);
// fade to a preset or only update the fade count
void scene_command_shade_fade(SceneShadeFadeCommand **at);
// set one drop chance and clear the other two
void scene_command_drop_chance(SceneDropChanceCommand **at);
// invalid damage guards fall back to DAMAGE_GUARD_NONE
void scene_command_damage_guard(unsigned short **at);
void scene_command_character_points(SceneUnitValueCommand **at);

#endif
