// game over, the offer to lower the difficulty and the map clear screens

#include <d3d8types.h>
#include <stdlib.h>
#include <string.h>
#include <winbase.h>
#include <winnt.h>
#include <xbox.h>
#include "file/pointer_word.h"
#include "camera/rig.h"
#include "camera/script.h"
#include "character/info.h"
#include "character/state.h"
#include "character/vitals.h"
#include "file/block.h"
#include "file/install.h"
#include "file/load.h"
#include "file/loaded.h"
#include "game/boot.h"
#include "game/chapter.h"
#include "game/level.h"
#include "game/mode.h"
#include "game/mode_files.h"
#include "game/pad_control.h"
#include "game/play.h"
#include "game/requests.h"
#include "game/saved_game.h"
#include "game/world.h"
#include "hud/item_get.h"
#include "input/pad.h"
#include "input/rumble.h"
#include "item/info.h"
#include "item/inventory.h"
#include "map/end.h"
#include "map/frame.h"
#include "map/ids.h"
#include "map/load.h"
#include "map/map.h"
#include "map/memory.h"
#include "map/play.h"
#include "map/stream.h"
#include "map/suspend.h"
#include "math/matrix.h"
#include "math/matrix_stack.h"
#include "math/vector.h"
#include "menu/end_prompt.h"
#include "menu/mission_end.h"
#include "menu/request.h"
#include "menu/saves_screen.h"
#include "object/info.h"
#include "render/color.h"
#include "render/graphics.h"
#include "render/xpr.h"
#include "save/player_state.h"
#include "save/save_file.h"
#include "save/save_list.h"
#include "save/saved_game.h"
#include "save/system_save.h"
#include "save/watched_totals.h"
#include "scene/loads.h"
#include "scene/scene.h"
#include "screen/dissolve.h"
#include "screen/freeze.h"
#include "screen/overlay.h"
#include "screen/screen.h"
#include "screen/shade.h"
#include "screen/tint.h"
#include "sound/play.h"
#include "sound/stream.h"
#include "stage/dispatch.h"
#include "stage/ids.h"
#include "stage/stage.h"
#include "system/compiler.h"
#include "system/task.h"
#include "ui/bank_slots.h"
#include "ui/image_bank.h"
#include "ui/results.h"
#include "unit/kinds.h"
#include "unit/remove.h"
#include "unit/unit.h"
#include "map/end/text.inc"
#include "map/end/values.inc"

#define EASIER_PLAY_SCENE 0x88

void prompt_file_load(void);
int easier_play_offer(void);
void saved_game_easier_play_set(void);
void continue_reward_announce_due(void);
void continue_reward_announce(void);
bool mission_clear_run(void);
bool chapter_clear_run(void);

// save the player at the world origin with no rotation
//
// @hack link: spelling this out at each call changes the generated code for
// play_over_prompt, unit_health_share and item_uses_run
static __forceinline void player_state_save_base(unsigned short id)
{
    Vector position = {0.0F, 0.0F, 0.0F, 0.0F};
    __declspec(align(16)) Matrix matrix;
    matrix_copy_inline(&matrix, &matrix_base);
    player_state_save(id, &position, &matrix);
}
// stop play for the clear screens even if menus are open
//
// @hack link: __forceinline keeps mission_clear_run and chapter_clear_run
// matching. plain inline changes both
static __forceinline void play_end_for_clear(void)
{
    while (menus_out != 0) {
        if (menus_out > 0) {
            menus_out--;
        }
    }
    player_control_set(0);
    tasks_end(play_tasks);
    rumble_requests_reset_port(player_pads[0]);
    task_end(TASK_MENUS);
    install_copy_stop();
}
static inline void chapter_end_set(void)
{
    unsigned char chapter_end;
    if (saved_game.online_map < MAP_NONE && saved_game.tournament > 1) {
        chapter_end = CHAPTER_END_QUALIFIED;
    } else {
        chapter_end = CHAPTER_END;
    }
    chapter_current = chapter_end;
    chapter_shown = chapter_end;
}

static inline bool track_fading_in(void)
{
    for (int i = 0; i < SOUND_STREAMS; i++) {
        if (streams[i].player &&
            streams[i].kind == STREAM_KIND_TRACK_FADING_IN) {
            return true;
        }
    }
    return false;
}

// a notice of the game's end. nothing uses it
struct GameOverNotice {
    float unk_00;
    float unk_04;
    const char *text;
};

GameOverNotice game_over_notice = {
    GAME_OVER_NOTICE_UNK_00, GAME_OVER_NOTICE_UNK_04, GAME_OVER_NOTICE_TEXT};

int reward_item = REWARD_ITEM_INITIAL;

// three notices by language. nothing uses them
const char *unread_notices[3][LANGUAGES] = {
    {UNREAD_NOTICE_0_0_TEXT, UNREAD_NOTICE_0_1_TEXT, UNREAD_NOTICE_0_2_TEXT,
     UNREAD_NOTICE_0_3_TEXT, UNREAD_NOTICE_0_4_TEXT, UNREAD_NOTICE_0_5_TEXT},
    {UNREAD_NOTICE_1_0_TEXT, UNREAD_NOTICE_1_1_TEXT, UNREAD_NOTICE_1_2_TEXT,
     UNREAD_NOTICE_1_3_TEXT, UNREAD_NOTICE_1_4_TEXT, UNREAD_NOTICE_1_5_TEXT},
    {UNREAD_NOTICE_2_0_TEXT, UNREAD_NOTICE_2_1_TEXT, UNREAD_NOTICE_2_2_TEXT,
     UNREAD_NOTICE_2_3_TEXT, UNREAD_NOTICE_2_4_TEXT, UNREAD_NOTICE_2_5_TEXT},
};

// the names of the story's flags, a null, and the names of two more of its
// lists. nothing uses them
const char *story_names[480] = {
    STORY_NAME_0_TEXT,   STORY_NAME_1_TEXT,
    STORY_NAME_2_TEXT,   STORY_NAME_3_TEXT,
    STORY_NAME_4_TEXT,   STORY_NAME_5_TEXT,
    STORY_NAME_6_TEXT,   STORY_NAME_7_TEXT,
    STORY_NAME_8_TEXT,   STORY_NAME_9_TEXT,
    STORY_NAME_10_TEXT,  STORY_NAME_11_TEXT,
    STORY_NAME_12_TEXT,  STORY_NAME_13_TEXT,
    STORY_NAME_14_TEXT,  STORY_NAME_15_TEXT,
    STORY_NAME_16_TEXT,  STORY_NAME_17_TEXT,
    STORY_NAME_18_TEXT,  STORY_NAME_19_TEXT,
    STORY_NAME_20_TEXT,  STORY_NAME_21_TEXT,
    STORY_NAME_22_TEXT,  STORY_NAME_23_TEXT,
    STORY_NAME_24_TEXT,  STORY_NAME_25_TEXT,
    STORY_NAME_26_TEXT,  STORY_NAME_27_TEXT,
    STORY_NAME_28_TEXT,  STORY_NAME_29_TEXT,
    STORY_NAME_30_TEXT,  STORY_NAME_31_TEXT,
    STORY_NAME_32_TEXT,  STORY_NAME_33_TEXT,
    STORY_NAME_34_TEXT,  STORY_NAME_35_TEXT,
    STORY_NAME_36_TEXT,  STORY_NAME_37_TEXT,
    STORY_NAME_38_TEXT,  STORY_NAME_39_TEXT,
    STORY_NAME_40_TEXT,  STORY_NAME_41_TEXT,
    STORY_NAME_42_TEXT,  STORY_NAME_43_TEXT,
    STORY_NAME_44_TEXT,  STORY_NAME_45_TEXT,
    STORY_NAME_46_TEXT,  STORY_NAME_47_TEXT,
    STORY_NAME_48_TEXT,  STORY_NAME_49_TEXT,
    STORY_NAME_50_TEXT,  STORY_NAME_51_TEXT,
    STORY_NAME_52_TEXT,  STORY_NAME_53_TEXT,
    STORY_NAME_54_TEXT,  STORY_NAME_55_TEXT,
    STORY_NAME_56_TEXT,  STORY_NAME_57_TEXT,
    STORY_NAME_58_TEXT,  STORY_NAME_59_TEXT,
    STORY_NAME_60_TEXT,  STORY_NAME_61_TEXT,
    STORY_NAME_62_TEXT,  STORY_NAME_63_TEXT,
    STORY_NAME_64_TEXT,  STORY_NAME_65_TEXT,
    STORY_NAME_66_TEXT,  STORY_NAME_67_TEXT,
    STORY_NAME_68_TEXT,  STORY_NAME_69_TEXT,
    STORY_NAME_70_TEXT,  STORY_NAME_71_TEXT,
    STORY_NAME_72_TEXT,  STORY_NAME_73_TEXT,
    STORY_NAME_74_TEXT,  STORY_NAME_75_TEXT,
    STORY_NAME_76_TEXT,  STORY_NAME_77_TEXT,
    STORY_NAME_78_TEXT,  STORY_NAME_79_TEXT,
    STORY_NAME_80_TEXT,  STORY_NAME_81_TEXT,
    STORY_NAME_82_TEXT,  STORY_NAME_83_TEXT,
    STORY_NAME_84_TEXT,  STORY_NAME_85_TEXT,
    STORY_NAME_86_TEXT,  STORY_NAME_87_TEXT,
    STORY_NAME_88_TEXT,  STORY_NAME_89_TEXT,
    STORY_NAME_90_TEXT,  STORY_NAME_91_TEXT,
    STORY_NAME_92_TEXT,  STORY_NAME_93_TEXT,
    STORY_NAME_94_TEXT,  STORY_NAME_95_TEXT,
    STORY_NAME_96_TEXT,  STORY_NAME_97_TEXT,
    STORY_NAME_98_TEXT,  STORY_NAME_99_TEXT,
    STORY_NAME_100_TEXT, STORY_NAME_101_TEXT,
    STORY_NAME_102_TEXT, STORY_NAME_103_TEXT,
    STORY_NAME_104_TEXT, STORY_NAME_105_TEXT,
    STORY_NAME_106_TEXT, STORY_NAME_107_TEXT,
    STORY_NAME_108_TEXT, STORY_NAME_109_TEXT,
    STORY_NAME_110_TEXT, STORY_NAME_111_TEXT,
    STORY_NAME_112_TEXT, STORY_NAME_113_TEXT,
    STORY_NAME_114_TEXT, STORY_NAME_115_TEXT,
    STORY_NAME_116_TEXT, STORY_NAME_117_TEXT,
    STORY_NAME_118_TEXT, STORY_NAME_119_TEXT,
    STORY_NAME_120_TEXT, STORY_NAME_121_TEXT,
    STORY_NAME_122_TEXT, STORY_NAME_123_TEXT,
    STORY_NAME_124_TEXT, STORY_NAME_125_TEXT,
    STORY_NAME_126_TEXT, STORY_NAME_127_TEXT,
    STORY_NAME_128_TEXT, STORY_NAME_129_TEXT,
    STORY_NAME_130_TEXT, STORY_NAME_131_TEXT,
    STORY_NAME_132_TEXT, STORY_NAME_133_TEXT,
    STORY_NAME_134_TEXT, STORY_NAME_135_TEXT,
    STORY_NAME_136_TEXT, STORY_NAME_137_TEXT,
    STORY_NAME_138_TEXT, STORY_NAME_139_TEXT,
    STORY_NAME_140_TEXT, STORY_NAME_141_TEXT,
    STORY_NAME_142_TEXT, STORY_NAME_143_TEXT,
    STORY_NAME_144_TEXT, STORY_NAME_145_TEXT,
    STORY_NAME_146_TEXT, STORY_NAME_147_TEXT,
    STORY_NAME_148_TEXT, STORY_NAME_149_TEXT,
    STORY_NAME_150_TEXT, STORY_NAME_151_TEXT,
    STORY_NAME_152_TEXT, STORY_NAME_153_TEXT,
    STORY_NAME_154_TEXT, STORY_NAME_155_TEXT,
    STORY_NAME_156_TEXT, STORY_NAME_157_TEXT,
    STORY_NAME_158_TEXT, STORY_NAME_159_TEXT,
    STORY_NAME_160_TEXT, STORY_NAME_161_TEXT,
    STORY_NAME_162_TEXT, 0,
    STORY_NAME_164_TEXT, STORY_NAME_165_TEXT,
    STORY_NAME_166_TEXT, STORY_NAME_167_TEXT,
    STORY_NAME_168_TEXT, STORY_NAME_169_TEXT,
    STORY_NAME_170_TEXT, STORY_NAME_171_TEXT,
    STORY_NAME_172_TEXT, STORY_NAME_173_TEXT,
    STORY_NAME_174_TEXT, STORY_NAME_175_TEXT,
    STORY_NAME_176_TEXT, STORY_NAME_177_TEXT,
    STORY_NAME_178_TEXT, STORY_NAME_179_TEXT,
    STORY_NAME_180_TEXT, STORY_NAME_181_TEXT,
    STORY_NAME_182_TEXT, STORY_NAME_183_TEXT,
    STORY_NAME_184_TEXT, STORY_NAME_185_TEXT,
    STORY_NAME_186_TEXT, STORY_NAME_187_TEXT,
    STORY_NAME_188_TEXT, STORY_NAME_189_TEXT,
    STORY_NAME_190_TEXT, STORY_NAME_191_TEXT,
    STORY_NAME_192_TEXT, STORY_NAME_193_TEXT,
    STORY_NAME_194_TEXT, STORY_NAME_195_TEXT,
    STORY_NAME_196_TEXT, STORY_NAME_197_TEXT,
    STORY_NAME_198_TEXT, STORY_NAME_199_TEXT,
    STORY_NAME_200_TEXT, STORY_NAME_201_TEXT,
    STORY_NAME_202_TEXT, STORY_NAME_203_TEXT,
    STORY_NAME_204_TEXT, STORY_NAME_205_TEXT,
    STORY_NAME_206_TEXT, STORY_NAME_207_TEXT,
    STORY_NAME_208_TEXT, STORY_NAME_209_TEXT,
    STORY_NAME_210_TEXT, STORY_NAME_211_TEXT,
    STORY_NAME_212_TEXT, STORY_NAME_213_TEXT,
    STORY_NAME_214_TEXT, STORY_NAME_215_TEXT,
    STORY_NAME_216_TEXT, STORY_NAME_217_TEXT,
    STORY_NAME_218_TEXT, STORY_NAME_219_TEXT,
    STORY_NAME_220_TEXT, STORY_NAME_221_TEXT,
    STORY_NAME_222_TEXT, STORY_NAME_223_TEXT,
    STORY_NAME_224_TEXT, STORY_NAME_225_TEXT,
    STORY_NAME_226_TEXT, STORY_NAME_227_TEXT,
    STORY_NAME_228_TEXT, STORY_NAME_229_TEXT,
    STORY_NAME_230_TEXT, STORY_NAME_231_TEXT,
    STORY_NAME_232_TEXT, STORY_NAME_233_TEXT,
    STORY_NAME_234_TEXT, STORY_NAME_235_TEXT,
    STORY_NAME_236_TEXT, STORY_NAME_237_TEXT,
    STORY_NAME_238_TEXT, STORY_NAME_239_TEXT,
    STORY_NAME_240_TEXT, STORY_NAME_241_TEXT,
    STORY_NAME_242_TEXT, STORY_NAME_243_TEXT,
    STORY_NAME_244_TEXT, STORY_NAME_245_TEXT,
    STORY_NAME_246_TEXT, STORY_NAME_247_TEXT,
    STORY_NAME_248_TEXT, STORY_NAME_249_TEXT,
    STORY_NAME_250_TEXT, STORY_NAME_251_TEXT,
    STORY_NAME_252_TEXT, STORY_NAME_253_TEXT,
    STORY_NAME_254_TEXT, STORY_NAME_255_TEXT,
    STORY_NAME_256_TEXT, STORY_NAME_257_TEXT,
    STORY_NAME_258_TEXT, STORY_NAME_259_TEXT,
    STORY_NAME_260_TEXT, STORY_NAME_261_TEXT,
    STORY_NAME_262_TEXT, STORY_NAME_263_TEXT,
    STORY_NAME_264_TEXT, STORY_NAME_265_TEXT,
    STORY_NAME_266_TEXT, STORY_NAME_267_TEXT,
    STORY_NAME_268_TEXT, STORY_NAME_269_TEXT,
    STORY_NAME_270_TEXT, STORY_NAME_271_TEXT,
    STORY_NAME_272_TEXT, STORY_NAME_273_TEXT,
    STORY_NAME_274_TEXT, STORY_NAME_275_TEXT,
    STORY_NAME_276_TEXT, STORY_NAME_277_TEXT,
    STORY_NAME_278_TEXT, STORY_NAME_279_TEXT,
    STORY_NAME_280_TEXT, STORY_NAME_281_TEXT,
    STORY_NAME_282_TEXT, STORY_NAME_283_TEXT,
    STORY_NAME_284_TEXT, STORY_NAME_285_TEXT,
    STORY_NAME_286_TEXT, STORY_NAME_287_TEXT,
    STORY_NAME_288_TEXT, STORY_NAME_289_TEXT,
    STORY_NAME_290_TEXT, STORY_NAME_291_TEXT,
    STORY_NAME_292_TEXT, STORY_NAME_293_TEXT,
    STORY_NAME_294_TEXT, STORY_NAME_295_TEXT,
    STORY_NAME_296_TEXT, STORY_NAME_297_TEXT,
    STORY_NAME_298_TEXT, STORY_NAME_299_TEXT,
    STORY_NAME_300_TEXT, STORY_NAME_301_TEXT,
    STORY_NAME_302_TEXT, STORY_NAME_303_TEXT,
    STORY_NAME_304_TEXT, STORY_NAME_305_TEXT,
    STORY_NAME_306_TEXT, STORY_NAME_307_TEXT,
    STORY_NAME_308_TEXT, STORY_NAME_309_TEXT,
    STORY_NAME_310_TEXT, STORY_NAME_311_TEXT,
    STORY_NAME_312_TEXT, STORY_NAME_313_TEXT,
    STORY_NAME_314_TEXT, STORY_NAME_315_TEXT,
    STORY_NAME_316_TEXT, STORY_NAME_317_TEXT,
    STORY_NAME_318_TEXT, STORY_NAME_319_TEXT,
    STORY_NAME_320_TEXT, STORY_NAME_321_TEXT,
    STORY_NAME_322_TEXT, STORY_NAME_323_TEXT,
    STORY_NAME_324_TEXT, STORY_NAME_325_TEXT,
    STORY_NAME_326_TEXT, STORY_NAME_327_TEXT,
    STORY_NAME_328_TEXT, STORY_NAME_329_TEXT,
    STORY_NAME_330_TEXT, STORY_NAME_331_TEXT,
    STORY_NAME_332_TEXT, STORY_NAME_333_TEXT,
    STORY_NAME_334_TEXT, STORY_NAME_335_TEXT,
    STORY_NAME_336_TEXT, STORY_NAME_337_TEXT,
    STORY_NAME_338_TEXT, STORY_NAME_339_TEXT,
    STORY_NAME_340_TEXT, STORY_NAME_341_TEXT,
    STORY_NAME_342_TEXT, STORY_NAME_343_TEXT,
    STORY_NAME_344_TEXT, STORY_NAME_345_TEXT,
    STORY_NAME_346_TEXT, STORY_NAME_347_TEXT,
    STORY_NAME_348_TEXT, STORY_NAME_349_TEXT,
    STORY_NAME_350_TEXT, STORY_NAME_351_TEXT,
    STORY_NAME_352_TEXT, STORY_NAME_353_TEXT,
    STORY_NAME_354_TEXT, STORY_NAME_355_TEXT,
    STORY_NAME_356_TEXT, STORY_NAME_357_TEXT,
    STORY_NAME_358_TEXT, STORY_NAME_359_TEXT,
    STORY_NAME_360_TEXT, STORY_NAME_361_TEXT,
    STORY_NAME_362_TEXT, STORY_NAME_363_TEXT,
    STORY_NAME_364_TEXT, STORY_NAME_365_TEXT,
    STORY_NAME_366_TEXT, STORY_NAME_367_TEXT,
    STORY_NAME_368_TEXT, STORY_NAME_369_TEXT,
    STORY_NAME_370_TEXT, STORY_NAME_371_TEXT,
    STORY_NAME_372_TEXT, STORY_NAME_373_TEXT,
    STORY_NAME_374_TEXT, STORY_NAME_375_TEXT,
    STORY_NAME_376_TEXT, STORY_NAME_377_TEXT,
    STORY_NAME_378_TEXT, STORY_NAME_379_TEXT,
    STORY_NAME_380_TEXT, STORY_NAME_381_TEXT,
    STORY_NAME_382_TEXT, STORY_NAME_383_TEXT,
    STORY_NAME_384_TEXT, STORY_NAME_385_TEXT,
    STORY_NAME_386_TEXT, STORY_NAME_387_TEXT,
    STORY_NAME_388_TEXT, STORY_NAME_389_TEXT,
    STORY_NAME_390_TEXT, STORY_NAME_391_TEXT,
    STORY_NAME_392_TEXT, STORY_NAME_393_TEXT,
    STORY_NAME_394_TEXT, STORY_NAME_395_TEXT,
    STORY_NAME_396_TEXT, STORY_NAME_397_TEXT,
    STORY_NAME_398_TEXT, STORY_NAME_399_TEXT,
    STORY_NAME_400_TEXT, STORY_NAME_401_TEXT,
    STORY_NAME_402_TEXT, STORY_NAME_403_TEXT,
    STORY_NAME_404_TEXT, STORY_NAME_405_TEXT,
    STORY_NAME_406_TEXT, STORY_NAME_407_TEXT,
    STORY_NAME_408_TEXT, STORY_NAME_409_TEXT,
    STORY_NAME_410_TEXT, STORY_NAME_411_TEXT,
    STORY_NAME_412_TEXT, STORY_NAME_413_TEXT,
    STORY_NAME_414_TEXT, STORY_NAME_415_TEXT,
    STORY_NAME_416_TEXT, STORY_NAME_417_TEXT,
    STORY_NAME_418_TEXT, STORY_NAME_419_TEXT,
    STORY_NAME_420_TEXT, STORY_NAME_421_TEXT,
    STORY_NAME_422_TEXT, STORY_NAME_423_TEXT,
    STORY_NAME_424_TEXT, STORY_NAME_425_TEXT,
    STORY_NAME_426_TEXT, STORY_NAME_427_TEXT,
    STORY_NAME_428_TEXT, STORY_NAME_429_TEXT,
    STORY_NAME_430_TEXT, STORY_NAME_431_TEXT,
    STORY_NAME_432_TEXT, STORY_NAME_433_TEXT,
    STORY_NAME_434_TEXT, STORY_NAME_435_TEXT,
    STORY_NAME_436_TEXT, STORY_NAME_437_TEXT,
    STORY_NAME_438_TEXT, STORY_NAME_439_TEXT,
    STORY_NAME_440_TEXT, STORY_NAME_441_TEXT,
    STORY_NAME_442_TEXT, STORY_NAME_443_TEXT,
    STORY_NAME_444_TEXT, STORY_NAME_445_TEXT,
    STORY_NAME_446_TEXT, STORY_NAME_447_TEXT,
    STORY_NAME_448_TEXT, STORY_NAME_449_TEXT,
    STORY_NAME_450_TEXT, STORY_NAME_451_TEXT,
    STORY_NAME_452_TEXT, STORY_NAME_453_TEXT,
    STORY_NAME_454_TEXT, STORY_NAME_455_TEXT,
    STORY_NAME_456_TEXT, STORY_NAME_457_TEXT,
    STORY_NAME_458_TEXT, STORY_NAME_459_TEXT,
    STORY_NAME_460_TEXT, STORY_NAME_461_TEXT,
    STORY_NAME_462_TEXT, STORY_NAME_463_TEXT,
    STORY_NAME_464_TEXT, STORY_NAME_465_TEXT,
    STORY_NAME_466_TEXT, STORY_NAME_467_TEXT,
    STORY_NAME_468_TEXT, STORY_NAME_469_TEXT,
    STORY_NAME_470_TEXT, STORY_NAME_471_TEXT,
    STORY_NAME_472_TEXT, STORY_NAME_473_TEXT,
    STORY_NAME_474_TEXT, STORY_NAME_475_TEXT,
    STORY_NAME_476_TEXT, STORY_NAME_477_TEXT,
    STORY_NAME_478_TEXT, STORY_NAME_479_TEXT,
};

MissionEndPhase mission_clear_phase;

unsigned char play_over_kind;

#define CAMERA_TASK 10 // the task camera_system_task runs on
// the end's music by play_over_kind and voice_language
#define END_MUSIC_KIND_1_JAPANESE 0x59
#define END_MUSIC_KIND_1_ENGLISH 0x56
#define END_MUSIC_KIND_4_JAPANESE 0x5e
#define END_MUSIC_KIND_4_ENGLISH 0x5f
#define END_MUSIC_JAPANESE 0x58
#define END_MUSIC_ENGLISH 0x57
#define END_REVERB 5
// heal beyond the player's maximum before saving the player state
#define KEEP_HEALTH_GAIN 10000

unsigned char play_over_prompt(void)
{
    bool keep_due = true; // the player and the events are still to keep
    int reloaded = 0;
    player_control_set(0);
    if (play_over_kind == PLAY_OVER_KIND_UNSAVED) {
        screen_freeze_start();
        sound_stop_all();
        tasks_end(play_tasks);
        rumble_requests_reset_port(player_pads[0]);
        keep_due = false;
    } else {
        // same setup as screen_freeze_start with frame capture enabled
        screen_freeze_time = 0.0F;
        screen_freeze_steps = 0;
        screen_freeze_steps_unqueued = 0;
        screen_freeze_capture_off = 0;
        screen_freeze_inset_u = screen_aspect() * SCREEN_FREEZE_START_INSET;
        screen_freeze_inset_v = SCREEN_FREEZE_START_INSET;
        screen_freeze_tint &= SCREEN_FREEZE_TINT_RGB;
    }
    switch (play_over_kind) {
    case PLAY_OVER_KIND_1:
        if (system_save.voice_language == LANGUAGE_JAPANESE) {
            music_play(END_MUSIC_KIND_1_JAPANESE);
        } else {
            music_play(END_MUSIC_KIND_1_ENGLISH);
        }
        if (pad_control_in_move()) {
            task_end(CAMERA_TASK);
        }
        break;
    case PLAY_OVER_KIND_4:
        if (system_save.voice_language == LANGUAGE_JAPANESE) {
            music_play(END_MUSIC_KIND_4_JAPANESE);
        } else {
            music_play(END_MUSIC_KIND_4_ENGLISH);
        }
        if (pad_control_in_move()) {
            task_end(CAMERA_TASK);
        }
        break;
    default:
        if (system_save.voice_language == LANGUAGE_JAPANESE) {
            music_play(END_MUSIC_JAPANESE);
        } else {
            music_play(END_MUSIC_ENGLISH);
        }
        break;
    }
    sound_reverb_set(END_REVERB);
    if (play_over_kind != PLAY_OVER_KIND_UNSAVED) {
        play_over_kind = PLAY_OVER_KIND_DEFAULT;
    }
    play_time_keep();
    system_save_write();
    shared_files_release();
    install_copy_stop();
    prompt_file_load();
    end_question.asked_steps = 0;
    end_question.turned_steps = 0;
    end_question.changed = 1;
    end_question.left = 0;
    end_question.choice = 0;
    end_question.state = QUESTION_SHOWING;
    pad_notice_allowed_in_play = 1;
    unsigned char answer;
    for (;;) {
        task_yield(1);
        int step = end_question_step_draw();
        if (play_over_kind == PLAY_OVER_KIND_UNSAVED) {
            screen_freeze_queue();
        }
        if (screen_freeze_steps == SCREEN_CLOCK_STOPPED && keep_due) {
            int again = 1;
            unsigned char slot = saved_game.save_slot;
            // @hack redundant: unit_health_share returns 0 for a gain
            if (unit_health_share(&units[0], KEEP_HEALTH_GAIN)) {
                unit_down_unless_revived(&units[0]);
            }
            player_state_save_base(0);
            map_memory_save(MAP_YASIKI_00); // even if play ended elsewhere
            keep_due = false;
            do {
                tasks_hold(play_tasks);
                // @hack redundant: a test of reloaded, which is 0 here
                if (easier_play_offer()) {
                    reloaded = 1;
                } else if (!reloaded) {
                    break;
                }
                saved_game_easier_play_set();
                map_suspend_for_save();
                save_entry = &saved_game;
                save_entry_size = sizeof(saved_game);
                menu_task_start(MENU_TASK_SAVE_GAME, TASK_MENUS);
                do {
                    task_yield(1);
                } while (!menu_done);
                map_resume(1);
                // if nothing was saved, retry with the previous slot and
                // difficulty. keep the other changes made by
                // saved_game_easier_play_set
                if (!saves_made) {
                    saved_game.save_slot = slot;
                    reloaded = 0;
                    saved_game.difficulty = 1;
                    map_pending = scene_map(EASIER_PLAY_SCENE);
                    do {
                        map_pending_step();
                        task_yield(1);
                    } while (loading_busy());
                } else {
                    again = 0;
                    step = QUESTION_STEP_TAKEN;
                    system_save.easier_play_ends = 0;
                }
                shared_files_release();
                prompt_file_load();
            } while (again);
            tasks_end(play_tasks);
            rumble_requests_reset_port(player_pads[0]);
        }
        if (step == QUESTION_STEP_TAKEN) {
            if (reloaded) {
                answer = PLAY_OVER_EASIER_PLAY;
            } else if (saved_game.save_slot == SAVED_GAME_NO_SLOT) {
                answer = PLAY_OVER_RETRY;
            } else {
                continue_reward_announce_due();
                answer = PLAY_OVER_CONTINUE;
            }
            break;
        }
        if (step == QUESTION_STEP_DECLINED) {
            answer = PLAY_OVER_QUIT;
            break;
        }
    }
    pad_notice_allowed_in_play = 0;
    void *shared_files = loaded_files[LOADED_SHARED_FILES].data;
    shared_files_release();
    load_queue_file(PLAY_IMAGES_FILE, (FileAddress)shared_files,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    if (language == LANGUAGE_JAPANESE) {
        unsigned short key = map_key(map_current);
        if (key < KEY_NONE) {
            key_slots_take(1, &key, map_frame_current);
        }
    }
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    image_bank_load_index(PLAY_IMAGES_BANK, (XPR_HEADER *)shared_files);
    return answer;
}

// load prompt images over gameplay files at LOADED_SHARED_FILES
#define PROMPT_FILE 0x648
#define PROMPT_BANK 4

void prompt_file_load(void)
{
    load_queue_file(PROMPT_FILE,
                    (FileAddress)loaded_files[LOADED_SHARED_FILES].data,
                    (FileAddress)loaded_files[LOADED_COMMON_MOTIONS].data);
    while (load_queue_busy_inline()) {
        task_yield(1);
    }
    FileAddress first, last;
    int size = file_range_inline(PROMPT_FILE, &first, &last);
    loaded_files[LOADED_SHARED_FILES].size = size;
    loaded_files[LOADED_SHARED_FILES].loaded = true;
    loaded_files[LOADED_SHARED_FILES].data = (void *)first;
    loaded_files[LOADED_SHARED_FILES].end = last;
    image_bank_load_index(PROMPT_BANK,
                          (XPR_HEADER *)loaded_files[LOADED_SHARED_FILES].data);
}

#define RESTART_FADE_STEPS 30
#define EASIER_PLAY_OFFER_ENDS 3

// offer easier play in story chapter 0 on difficulty 1 after
// EASIER_PLAY_OFFER_ENDS losses. require an existing save or space for one.
// declining resets the counter. return 1 on restart at EASIER_PLAY_SCENE
int easier_play_offer(void)
{
    int result;
    memset(&result, 0, sizeof result);
    if (saved_game.play_mode == PLAY_MODE_STORY && saved_game.difficulty == 1 &&
        !chapter_current) {
        if (system_save.easier_play_ends >= EASIER_PLAY_OFFER_ENDS ||
            ++system_save.easier_play_ends >= EASIER_PLAY_OFFER_ENDS) {
            int loaded = 0;
            int saved = save_game_count();
            ULARGE_INTEGER free_bytes;
            // @bug uninitialized: if GetDiskFreeSpaceExA fails, the space check
            // uses the stack contents of free_bytes
            GetDiskFreeSpaceExA(saves_root, &free_bytes, 0, 0);
            unsigned int blocks =
                (unsigned int)(free_bytes.QuadPart / SAVE_BLOCK_SIZE);
            // @bug arithmetic: if XGetDiskClusterSizeA fails, saved_game_blocks
            // divides by zero even when an existing save makes disk space
            // irrelevant
            unsigned int cluster =
                SHORT_VALUE(unsigned int, XGetDiskClusterSizeA(saves_root));
            const unsigned int &needed = saved_game_blocks(cluster);
            if (saved > 0 || blocks >= needed) {
                end_offer.prompt.asked_steps = 0;
                end_offer.prompt.turned_steps = 0;
                end_offer.prompt.changed = 1;
                end_offer.prompt.left = 0;
                end_offer.prompt.state = QUESTION_ASKING;
                end_offer.prompt.choice = 0;
                end_offer.state = OFFER_ASKING;
                end_offer.round = 0;
                end_offer.wait = 0;
                task_yield(1);
                int step;
                while ((step = end_offer_step_draw()) != OFFER_STEP_TAKEN) {
                    if (step == OFFER_STEP_DECLINED) {
                        memset(&result, 0, sizeof result);
                        system_save.easier_play_ends = 0;
                        return result;
                    }
                    task_yield(1);
                }
                // @hack redundant: result tests the final step, always 0 on
                // loop exit
                result = step;
                if (result <= 0) {
                    load_queue_abort();
                    tasks_hold(play_tasks);
                    play_new_reset();
                    units_remove_all();
                    for (int i = 0; i < STAGES; i++) {
                        if (stages[i].used) {
                            Stage *stage = &stages[i];
                            stage_dispatch_end(stage, stage->id);
                        }
                    }
                    world_models_release();
                    for (int i = 0; i < UNITS; i++) {
                        unit_reset(&units[i]);
                    }
                    for (int i = 0; i < CHARACTERS; i++) {
                        character_info_reset(&character_infos[i]);
                    }
                    for (int i = 0; i < OBJECTS; i++) {
                        ObjectInfo *info = &object_infos[i];
                        info->used = 0;
                        info->info_byte = 0;
                        info->part_count = 0;
                    }
                    for (int i = 0; i < ITEM_RECORDS; i++) {
                        item_info_clear(&item_infos[i]);
                    }
                    for (int i = 0; i < STAGES; i++) {
                        stage_clear(&stages[i]);
                    }
                    screen_tint_start(0, SCREEN_TINT_BLACK, SCREEN_TINT_HELD, 0,
                                      0, 0);
                    screen_tint_fade_to(0, RESTART_FADE_STEPS, 0xff);
                    screen_tints_blend_mode = BLEND_MODE_ALPHA;
                    for (int i = 0; i < RESTART_FADE_STEPS; i++) {
                        task_yield(1);
                    }
                    scene_place_load(EASIER_PLAY_SCENE);
                    for (;;) {
                        task_yield(1);
                        if (!loaded) {
                            loaded = scene_ready(EASIER_PLAY_SCENE);
                            if (loaded) {
                                tasks_release(play_tasks);
                                scene_pending = EASIER_PLAY_SCENE;
                                camera_system_reset(&camera_system);
                                camera_request_script.start = 0;
                                camera_request_script.unit = 0;
                                memset(&camera_request_script.label, -1,
                                       sizeof camera_request_script.label);
                            }
                        } else {
                            if (scene_pending == SCENE_NONE) {
                                // @hack redundant: both branches wait for
                                // scene_current to reach SCENE_NONE
                                if (loaded == 1) {
                                    if (scene_current == SCENE_NONE) {
                                        break;
                                    }
                                } else {
                                    if (scene_current == SCENE_NONE) {
                                        break;
                                    }
                                }
                            }
                        }
                        map_pending_step();
                    }
                    play_end_reset();
                    // stop keeping play's blocks, so the unload takes them
                    FileAddress start =
                        (FileAddress)loaded_files[LOADED_PLAY_FILES].data;
                    FileBlock *block = file_blocks;
                    for (int i = 0; i < FILE_BLOCKS; i++, block++) {
                        if (block->used && start <= block->start) {
                            // @hack redundant: a barrier that orders nothing
                            _ReadWriteBarrier();
                            if ((FileAddress)loaded_files[LOADED_HEAP_HIGH]
                                    .data >= block->end) {
                                block->kept = 0;
                            }
                        }
                    }
                    load_queue_unload_range(
                        start,
                        (FileAddress)loaded_files[LOADED_HEAP_HIGH].data);
                    screen_tint_start(0, SCREEN_TINT_BLACK, RESTART_FADE_STEPS,
                                      0xff, 0, 0);
                    screen_tint_fade_to(0, RESTART_FADE_STEPS, 0);
                    screen_tints_blend_mode = BLEND_MODE_ALPHA;
                }
                return 1;
            }
        }
    }
    return result;
}

void saved_game_easier_play_set(void)
{
    saved_game.reset_keeping_slot = 0;
    saved_game.player_kept = 1;
    saved_game.difficulty = 0;
    saved_game.score = 0;
    saved_game.score_at_stage_start = 0;
    saved_game.play_time = 0;
    saved_game.chapter_counts.time = 0;
    saved_game.chapter_counts.defeats = 0;
    saved_game.game_counts.time = 0;
    saved_game.game_counts.continues = 0;
    saved_game.game_counts.defeats = 0;
    saved_game.install_list = EASIER_PLAY_INSTALL_LIST;
    inventory_add(ITEM_RE_MAX, 1);
    saved_game.player_health_total = saved_game.player_health_max_total;
    saved_game.player_points = saved_game.player_points_max;
    // the player starts here, turned -87.3 degrees about y
    saved_game.player_stage = STG_YASIK_02;
    saved_game.player_position.x = 8.94F;
    saved_game.player_position.y = 26.0F;
    saved_game.player_position.z = -25.74F;
    saved_game.player_position.w = 1.0F;
    saved_game.player_matrix.m[0] = 0.04696144F;
    saved_game.player_matrix.m[1] = 0.0F;
    saved_game.player_matrix.m[2] = 0.9988968F;
    saved_game.player_matrix.m[3] = 0.0F;
    saved_game.player_matrix.m[4] = 0.0F;
    saved_game.player_matrix.m[5] = 1.0F;
    saved_game.player_matrix.m[6] = 0.0F;
    saved_game.player_matrix.m[7] = 0.0F;
    saved_game.player_matrix.m[8] = -0.9988968F;
    saved_game.player_matrix.m[9] = 0.0F;
    saved_game.player_matrix.m[10] = 0.04696144F;
    saved_game.player_matrix.m[11] = 0.0F;
    saved_game.player_matrix.m[12] = 0.0F;
    saved_game.player_matrix.m[13] = 0.0F;
    saved_game.player_matrix.m[14] = 0.0F;
    saved_game.player_matrix.m[15] = 1.0F;
    for (int i = 0; i < AREA_STAGES; i++) {
        saved_game.kept_area_stages[i] = STAGE_ID_NONE;
    }
    for (int i = 0; i < LEVELS; i++) {
        saved_game.level_states[i] = 0;
        saved_game.level_tries[i] = 0;
        saved_game.level_counts[i] = 0;
    }
    watched_changed[WATCHED_GAME_COUNTS] = 1;
    watched_changed[WATCHED_SCORE] = 1;
    watched_changed[WATCHED_LEVEL] = 1;
    watched_changed[WATCHED_CHAPTER_COUNTS] = 1;
    watched_changed[WATCHED_INVENTORY] = 1;
    watched_changed[WATCHED_MONEY] = 1;
}

void continue_reward_announce_due(void)
{
    if (!saved_game.difficulty &&
        reward_count_due(saved_game.game_counts.continues + 1)) {
        continue_reward_announce();
    }
}

#define END_MUSIC_FADE_FRAMES 30
#define REWARD_WAIT_STEPS 60 // from the fade's start to the item screen
#define REWARD_ITEMS 3

// choose the continue reward, fade out the music and show the item
void continue_reward_announce(void)
{
    switch (rand() % REWARD_ITEMS) {
    case 0:
        reward_item = ITEM_RE_MAX;
        break;
    case 1:
        reward_item = ITEM_OMUSUBI;
        break;
    case 2:
        reward_item = ITEM_OMUSU_EX;
        break;
    }
    while (track_fading_in()) {
        task_yield(1);
    }
    music_fade(0, FADE_FROM_CURRENT, END_MUSIC_FADE_FRAMES);
    task_yield(REWARD_WAIT_STEPS);
    item_get_start_reward(reward_item);
    do {
        task_yield(1);
    } while (!item_get_run());
}

void map_clear_run(void)
{
    bool done;
    if (game_mode_running == MODE_MISSION_PLAY) {
        done = mission_clear_run();
    } else {
        done = chapter_clear_run();
    }
    if (!done) {
        return;
    }
    if (game_mode_running != MODE_MISSION_PLAY) {
        screen_tint_stop(0);
        progress_chapter_cleared();
    } else {
        progress_mission_cleared();
    }
    play_end = PLAY_END_CLEARED;
}

// where in DRAW_LAST the frame last shown is drawn, under the end screen
#define MISSION_CLEAR_FRAME_ORDER 0x1ae

// run a mission's end screen over the frame last shown. it returns true
bool mission_clear_run(void)
{
    screen_fill_begin();
    play_end_for_clear();
    channels_stop(CHANNELS_ALL);
    stream_sounds_release_all(0);
    stream_sound_fade_end();
    chapter_end_set();
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    mission_end_start(&mission_clear_phase);
    pad_notice_allowed_in_play = 1;
    // @hack type: the rectangle is held in a Vector rather than a float[4]
    Vector rect;
    rect.x = 0.0F;
    rect.y = 0.0F;
    rect.z = (float)present_parameters.BackBufferWidth;
    rect.w = (float)present_parameters.BackBufferHeight;
    FloatColor white;
    white.c[0] = 255.0F;
    white.c[1] = 255.0F;
    white.c[2] = 255.0F;
    white.c[3] = 255.0F;
    screen_fill_queue(MISSION_CLEAR_FRAME_ORDER, &rect.x, white.c);
    while (mission_clear_phase.state) {
        Vector step_rect;
        step_rect.x = 0.0F;
        step_rect.y = 0.0F;
        step_rect.z = (float)present_parameters.BackBufferWidth;
        step_rect.w = (float)present_parameters.BackBufferHeight;
        FloatColor step_white;
        step_white.c[0] = 255.0F;
        step_white.c[1] = 255.0F;
        step_white.c[2] = 255.0F;
        step_white.c[3] = 255.0F;
        task_yield(1);
        screen_fill_queue(MISSION_CLEAR_FRAME_ORDER, &step_rect.x,
                          step_white.c);
        mission_end_step(&mission_clear_phase);
        mission_end_draw(&mission_clear_phase);
    }
    pad_notice_allowed_in_play = 0;
    screen_shade_reset(&screen_shade);
    return true;
}

#define CLEAR_DISSOLVE_STEPS 60
#define CLEAR_WAIT_STEPS 60 // before a chapter's results

// show chapter results over the dissolve until they release play, then fade out
bool chapter_clear_run(void)
{
    screen_dissolve_start(CLEAR_DISSOLVE_STEPS, 0.0F);
    play_end_for_clear();
    task_yield(CLEAR_WAIT_STEPS);
    sound_stop_all();
    chapter_end_set();
    watched_changed[WATCHED_CHAPTER_CURRENT] = 1;
    results_state_set(RESULTS_LOADING);
    pad_notice_allowed_in_play = 1;
    do {
        task_yield(1);
        results_step();
        switch (results_state) {
        case RESULTS_TALLY:
        case RESULTS_TALLY_WAITING:
        case RESULTS_TALLY_FADING:
            results_draw();
            break;
        case RESULTS_RANK:
        case RESULTS_RANK_AFTER_TALLY:
            results_draw();
            // the rank is drawn over the tally
        case RESULTS_RANK_WAITING:
        case RESULTS_RANK_FADING:
            results_rank_draw();
            break;
        }
    } while (play_hold_level() != PLAY_HOLD_LEVEL_NONE);
    results_state_set(RESULTS_TALLY_FADING);
    while (results_state || load_queue_busy_inline()) {
        task_yield(1);
        results_step();
    }
    pad_notice_allowed_in_play = 0;
    return true;
}

#define REWARD_CONTINUES 3 // interval after the third continue

int reward_count_due(int count)
{
    int result = 0;
    if (count == 1) {
        result = 1;
    } else if (count % REWARD_CONTINUES == 0) {
        result = 1;
    }
    return result;
}
