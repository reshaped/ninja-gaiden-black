// Sofdec handles video and embedded audio. AIXP plays surround sound

#include <cri_adxt.h>
#include <cri_aixp.h>
#include <cri_mwsfd.h>
#include <d3d8.h>
#include <d3d8types.h>
#include <dsound.h>
#include <stdio.h>
#include <string.h>
#include <winbase.h>
#include <windef.h>
#include <xbox.h>
#include "d3d8/state.h"
#include "file/slots.h"
#include "game/frame.h"
#include "math/float_quotient.h"
#include "movie/movie.h"
#include "movie/player.h"
#include "render/graphics.h"
#include "save/system_save.h"
#include "sofdec/sfx/sfx.h"
#include "sound/channel.h"
#include "sound/stream.h"
#include "system/disc_error.h"
#include "system/task.h"
#include "movie/player/text.inc"
#include "movie/player/values.inc"

// DirectSound attenuation in hundredths of a decibel
static inline int volume_attenuation(int level)
{
    if (level == 0) {
        return DSBVOLUME_MIN;
    }
    if (level > 100) {
        level = 100;
    }
    return volume_attenuations[level - 1];
}

// minimum ADXT volume in tenths of a decibel
#define OUT_VOLUME_MIN (-999)

// mwPlySetOutVol takes tenths of a decibel
static inline int out_volume(int level)
{
    if (level == 0) {
        return OUT_VOLUME_MIN;
    }
    return volume_attenuation(level) / 10;
}

// restore this display mode at movie_end
int movie_return_mode = MOVIE_RETURN_MODE_INITIAL;

// restore the task step count after playback
int frame_steps_kept = FRAME_STEPS_KEPT_INITIAL;

MwsfdInitPrm movie_init_param;

MwsfdHandle *movie_player;

int movie_texture_index;

char *movie_memory; // first free byte in the buffer

ScreenVertex movie_quad[4];

int movie_status; // last MWE_PLY_STAT_ result

char movie_cue_text[256];

int movie_display_mode;

unsigned char movie_waiting_first_frame;

int movie_sound_apart; // request includes a separate soundtrack

unsigned char movie_cued;

Aixp *movie_sound_player; // separate soundtrack or null

int movie_cue_channel;

int movie_running;

MwsfdFrmObj movie_frame;

MwsfdCrePrm movie_create_param;

D3DTexture movie_textures[MOVIE_TEXTURES];

// work areas within the caller's buffer
char *movie_sound_work = NULL;
char *movie_work = NULL;

int speakers_ac3 = 0; // DSSPEAKER_ENABLE_AC3 at startup

int refresh_50hz = 0;

// nothing reads it
int movies_ended = 0;

#define DISPLAY_HZ 59.94F

void movie_system_init(void)
{
    memset(&movie_init_param, 0, sizeof(movie_init_param));
    movie_init_param.vhz = DISPLAY_HZ;
    movie_init_param.vsyncs = 1;
    movie_init_param.latency = 1;
    // @hack redundant: movie_init_param.server = 0 repeats what the memset
    // already clears
    movie_init_param.server = 0;
    mwPlyInitSfdFx(&movie_init_param);
    DWORD config;
    IDirectSound_GetSpeakerConfig(dsound, &config);
    movie_sound_player = NULL;
    movie_sound_work = NULL;
    movie_running = 0;
    movie_sound_apart = 0;
    movie_cue_channel = 0;
    movie_cued = 0;
    movie_waiting_first_frame = 0;
    movie_frames = 0;
    speakers_ac3 = (config & DSSPEAKER_ENABLE_AC3) != 0;
    movie_playing_index = MOVIE_INDEX_NONE;
    movie_display_mode = MOVIE_DISPLAY_INTERLACED;
}

#define INTERLACE_WAIT_STEPS 10
// when AC-3 output is enabled, a separate soundtrack and AIXP work area
// can precede Sofdec's aligned work area. otherwise Sofdec gets the buffer
#define SOUND_FILE_SIZE 0x2f5800
#define AIXP_WORK_SIZE 0x120a18
#define SOFDEC_WORK_ALIGNMENT 0x80
// the sound file has a track for each pair of speakers
#define SOUND_TRACKS 3
#define SOUND_TRACK_CHANNELS 2
#define SOUND_SPEAKERS (SOUND_TRACKS * SOUND_TRACK_CHANNELS)
// fraction to subtract from music_level for a separate soundtrack
#define SOUND_FILE_CUT 0.46F
#define MOVIE_MAX_BPS 20000000
#define MOVIE_FRAMES_AHEAD 5

void movie_start(MovieRequest *request)
{
    WIN32_FIND_DATAA found;
    HANDLE file = FindFirstFileA(request->path, &found);
    if (file == INVALID_HANDLE_VALUE) {
        disc_error_show();
    }
    CloseHandle(file);
    int mode = request->display_mode;
    movie_playing_index = request->movie;
    movie_sound_apart = request->sound_apart;
    movie_memory = (char *)request->buffer;
    movie_cued = request->cued;
    frame_steps_kept = tasks_steps;
    movie_waiting_first_frame = 1;
    movie_frames = 0;
    movie_display_mode = mode;
    int return_mode = display_mode;
    movie_return_mode = return_mode;
    frame_steps = 1;
    if (refresh_50hz == 1 &&
        (present_parameters.Flags & D3DPRESENTFLAG_EMULATE_REFRESH_RATE)) {
        present_parameters.Flags &= ~D3DPRESENTFLAG_EMULATE_REFRESH_RATE;
        present_parameters.FullScreen_RefreshRateInHz = 50;
        device_remake_pending = 1;
    }
    if (return_mode != DISPLAY_MODE_60) {
        display_mode_next = DISPLAY_MODE_60;
    }
    if ((present_parameters.Flags & D3DPRESENTFLAG_PROGRESSIVE) &&
        mode != MOVIE_DISPLAY_SCALED && mode != MOVIE_DISPLAY_PROGRESSIVE) {
        if (!(present_parameters.Flags & D3DPRESENTFLAG_INTERLACED)) {
            present_parameters.Flags =
                (present_parameters.Flags & ~D3DPRESENTFLAG_PROGRESSIVE) |
                D3DPRESENTFLAG_INTERLACED;
            device_reset_pending = 1;
        }
        while (device_reset_pending) {
            task_leave(1);
        }
        task_leave(INTERLACE_WAIT_STEPS);
    }
    display_use_soft_filter();
    if (speakers_ac3 && movie_sound_apart) {
        // @bug logic: an unchecked open failure sends stale audio to AIXP
        int sound_file = file_open_read(request->sound_path);
        int size = file_size(sound_file);
        file_read(sound_file, movie_memory, size);
        file_close(sound_file);
        movie_memory += SOUND_FILE_SIZE;
        movie_sound_work = movie_memory;
        AIXP_Init();
        movie_sound_player = AIXP_Create(SOUND_TRACKS, SOUND_TRACK_CHANNELS,
                                         movie_sound_work, AIXP_WORK_SIZE);
        movie_memory = (char *)((FileAddress)(movie_memory + AIXP_WORK_SIZE +
                                              SOFDEC_WORK_ALIGNMENT - 1) &
                                ~(SOFDEC_WORK_ALIGNMENT - 1));
        AIXP_SetLpSw(movie_sound_player, 0);
        char memory_path[64];
        sprintf(memory_path, MEMORY_FILE_PATH_FORMAT_TEXT, request->buffer,
                SOUND_FILE_SIZE);
        AIXP_StartFname(movie_sound_player, memory_path, NULL);
        for (int speaker = 0; speaker < SOUND_SPEAKERS; speaker++) {
            // @hack spelling: recompute the same level for each speaker
            int level = music_level - (int)(music_level * SOUND_FILE_CUT);
            // @bug mismatched-call: AIXP expects tenths of a decibel. passing
            // hundredths turns -5 dB into -50 dB, down to a floor of -100 dB
            AIXP_SetSpeakerVolume(movie_sound_player, speaker,
                                  volume_attenuation(level));
        }
    }
    if (!movie_textures_init(request->first_texture, request->second_texture)) {
        return;
    }
    memset(&movie_create_param, 0, sizeof(movie_create_param));
    movie_create_param.ftype = MWSFD_FTYPE_SFD;
    movie_create_param.max_bps = MOVIE_MAX_BPS;
    movie_create_param.max_width = MOVIE_WIDTH;
    movie_create_param.max_height = MOVIE_HEIGHT;
    movie_create_param.nfrm_pool_wk = MOVIE_FRAMES_AHEAD;
    movie_create_param.compo_mode =
        movie_cued ? SFX_COMPO_AUTO : SFX_COMPO_OPAQUE;
    movie_create_param.work_size = mwPlyCalcWorkCprmSfd(&movie_create_param);
    movie_work = movie_memory;
    movie_create_param.work = (unsigned char *)movie_memory;
    movie_player = mwPlyCreateSofdec(&movie_create_param);
    mwPlyPause(movie_player, 0);
    mwPlySetAudioCh(movie_player, request->channel);
    if (speakers_ac3 && movie_sound_apart) {
        int level = music_level - (int)(music_level * SOUND_FILE_CUT);
        mwPlySetOutVol(movie_player, out_volume(level));
        mwPlySetAudioSw(movie_player, 0);
    } else {
        ADX_TALK *adxt = (ADX_TALK *)mwPlyGetAdxtHn(movie_player);
        adxxb_set_mix_bins(adxt, &movie_mix_bins);
        int level =
            music_level +
            (int)(FLOAT_QUOTIENT(request->gain * (float)music_level, 100));
        mwPlySetOutVol(movie_player, out_volume(level));
    }
    mwPlyStartFname(movie_player, request->path);
    movie_running = 1;
    movie_frame_take();
}

int movie_frame_draw(void)
{
    if (!movie_running) {
        return MOVIE_ENDED;
    }
    display_use_soft_filter();
    int status = mwPlyGetStat(movie_player);
    movie_status = status;
    if (status == MWE_PLY_STAT_PLAYEND || status == MWE_PLY_STAT_ERROR) {
        if (status == MWE_PLY_STAT_PLAYEND) {
            movie_running = 0;
        }
        return status == MWE_PLY_STAT_PLAYEND ? MOVIE_ENDED : MOVIE_FAILED;
    }
    if (status >= MWE_PLY_STAT_PLAYING) {
        unsigned int address_u = D3D__TextureState[0][D3DTSS_ADDRESSU];
        unsigned int address_v = D3D__TextureState[0][D3DTSS_ADDRESSV];
        unsigned int z_enable = D3D__RenderState[D3DRS_ZENABLE];
        D3DDevice_SetTexture(0, &movie_textures[movie_texture_index]);
        D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
        D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
        D3DDevice_SetRenderState(D3DRS_ZENABLE, FALSE);
        D3DDevice_SetRenderState(D3DRS_FOGENABLE, FALSE);
        D3DDevice_SetVertexShader(D3DFVF_XYZRHW | D3DFVF_TEX1);
        D3DDevice_DrawVerticesUP(D3DPT_TRIANGLESTRIP,
                                 sizeof(movie_quad) / sizeof(movie_quad[0]),
                                 movie_quad, sizeof(ScreenVertex));
        D3DDevice_SetTexture(0, NULL);
        D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSU, address_u);
        D3DDevice_SetTextureStageState(0, D3DTSS_ADDRESSV, address_v);
        D3DDevice_SetRenderState(D3DRS_ZENABLE, z_enable);
    }
    return MOVIE_PLAYING;
}

void movie_frame_take(void)
{
    if (speakers_ac3 && movie_sound_apart) {
        AIXP_ExecServer();
    }
    mwPlyGetCurFrm(movie_player, &movie_frame);
    if (movie_frame.image) {
        if (movie_waiting_first_frame) {
            movie_waiting_first_frame = 0;
            movie_frames = 0;
        }
        movie_frame_to_texture(&movie_frame);
        mwPlyRelCurFrm(movie_player);
    }
    movie_cue_take();
}

void movie_end(void)
{
    int failed = 0;
    if (movie_return_mode != display_mode) {
        display_mode_next = movie_return_mode;
    }
    movie_return_mode = DISPLAY_MODE_NONE;
    if (refresh_50hz == 1 &&
        !(present_parameters.Flags & D3DPRESENTFLAG_EMULATE_REFRESH_RATE)) {
        present_parameters.Flags |= D3DPRESENTFLAG_EMULATE_REFRESH_RATE;
        present_parameters.FullScreen_RefreshRateInHz = 60;
        device_remake_pending = 1;
    }
    // @hack spelling: frame_steps_kept is read into a local before its reset.
    // assigning frame_steps = frame_steps_kept before the reset needs no local
    int kept = frame_steps_kept;
    frame_steps_kept = 1;
    frame_steps = kept;
    if (!(present_parameters.Flags & D3DPRESENTFLAG_PROGRESSIVE) &&
        XGetAVPack() == XC_AV_PACK_HDTV &&
        (XGetVideoFlags() & XC_VIDEO_FLAGS_HDTV_480p)) {
        present_parameters.Flags =
            (present_parameters.Flags & ~D3DPRESENTFLAG_INTERLACED) |
            D3DPRESENTFLAG_PROGRESSIVE;
        device_reset_pending = 1;
    }
    if (movie_running) {
        mwSfdStop(movie_player);
        movie_running = 0;
        // @hack redundant: only the inner error test sets failed
        if (movie_status == MWE_PLY_STAT_PLAYEND ||
            movie_status == MWE_PLY_STAT_ERROR) {
            if (movie_status == MWE_PLY_STAT_ERROR) {
                failed = 1;
            }
        }
    }
    if (movie_player) {
        mwPlyDestroy(movie_player);
        movie_player = NULL;
    }
    // @hack redundant: both pointers could be cleared unconditionally
    if (movie_work) {
        movie_work = NULL;
    }
    if (movie_sound_work) {
        movie_sound_work = NULL;
    }
    if (movie_sound_player) {
        AIXP_Destroy(movie_sound_player);
        movie_sound_player = NULL;
        AIXP_Finish();
    }
    movie_memory = NULL;
    display_use_flicker_filter();
    movie_playing_index = MOVIE_INDEX_NONE;
    movie_sound_apart = 0;
    movie_display_mode = MOVIE_DISPLAY_INTERLACED;
    movie_cued = 0;
    movies_ended++;
    if (failed) {
        disc_error_show();
    }
}
