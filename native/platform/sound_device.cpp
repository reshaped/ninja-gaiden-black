#include "sound_device.h"
#include "bank_buffer.h"
#include "stream_buffer.h"
#include "dsound/core.h"
#include "dsound/hrtf.h"
#include "dsound/settings.h"
#include "xboxkrnl/memory.h"
#include "xboxkrnl/thread.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <malloc/malloc.h>
#include <stdexcept>
#include <string>

namespace
{
IDirectSound device;

[[noreturn]] void refuse(const std::string &what)
{
    throw std::runtime_error("DirectSound: " + what);
}

void check_device(LPDIRECTSOUND asked)
{
    if (asked != &device) {
        refuse("a call for another device");
    }
}

ngb::BankBuffer &bank(LPDIRECTSOUNDBUFFER buffer)
{
    if (auto *found = ngb::bank_buffer(buffer)) {
        return *found;
    }
    refuse("a call for a buffer that is not a bank's");
}

// The place of a bank's sound. The game puts every change off to its next
// commit.
Source3d &source(LPDIRECTSOUNDBUFFER buffer, DWORD changed, DWORD apply,
                 bool valid)
{
    if (apply != DS3D_DEFERRED || !valid) {
        refuse("invalid place of a sound");
    }
    return bank(buffer).source(changed);
}

bool finite(float x, float y, float z)
{
    return std::isfinite(x) && std::isfinite(y) && std::isfinite(z);
}
} // namespace

namespace ngb
{
CDirectSoundSettings &sound_settings()
{
    static CDirectSoundSettings &settings = *new CDirectSoundSettings;
    return settings;
}

int32_t mix_bin_gain(DWORD bin, unsigned attenuation)
{
    return sound::gain(attenuation) >> sound_settings().m_abMixBinHeadroom[bin];
}

// The library leaves the way from the bins to two speakers to a program for the
// chip's encoder. InitializeEncodeProcessor in sdk/dsound/apu_setup.cpp only
// tells it to make stereo.
void note_low_frequencies(const DSMIXBINS &bins)
{
    static bool noted;
    for (DWORD i = 0; !noted && i < bins.dwMixBinCount; ++i) {
        const auto &send = bins.lpMixBinVolumePairs[i];
        if (send.dwMixBin == DSMIXBIN_LOW_FREQUENCY &&
            send.lVolume > DSBVOLUME_MIN) {
            noted = true;
            std::fputs(
                "Left out of the sound: what goes to the speaker for low "
                "frequencies. How an Xbox plays that in stereo is not "
                "known.\n",
                stderr);
        }
    }
}

sound::Room listener_room()
{
    const auto &set = sound_settings().m_I3dl2Listener;
    return {int(set.lRoom),     int(set.lRoomHF),      set.flDecayTime,
            set.flDecayHFRatio, int(set.lReflections), set.flReflectionsDelay,
            int(set.lReverb),   set.flReverbDelay,     set.flDiffusion,
            set.flDensity,      set.flHFReference};
}

// The library's CDirectSound::SetI3DL2Listener, at once.
void set_listener_room(const DSI3DL2LISTENER &room)
{
    auto &set = sound_settings().m_I3dl2Listener;
    set = {I3DL2_LISTENER_ALL, room.lRoom,
           room.lRoomHF,       room.flRoomRolloffFactor,
           room.flDecayTime,   room.flDecayHFRatio,
           room.lReflections,  room.flReflectionsDelay,
           room.lReverb,       room.flReverbDelay,
           room.flDiffusion,   room.flDensity,
           room.flHFReference};
    commit_sounds();
}

void place_listener(float x, float y, float z)
{
    auto &listener = sound_settings().m_3dListener;
    listener.vPosition = {x, y, z};
    listener.dwFlags |= LISTENER_POSITION;
}

void move_listener(float x, float y, float z)
{
    auto &listener = sound_settings().m_3dListener;
    listener.vVelocity = {x, y, z};
    listener.dwFlags |= LISTENER_VELOCITY;
}

// The library's CDirectSound::CommitDeferredSettings, in its order.
void commit_sounds()
{
    auto &settings = sound_settings();
    dsound_calculate_3d_geometry(&settings.m_3dListener, nullptr);
    commit_bank_buffers();
    settings.m_3dListener.dwFlags = 0;
    settings.m_I3dl2Listener.dwFlags = 0;
}
} // namespace ngb

HRESULT DirectSoundCreate(LPGUID guid, LPDIRECTSOUND *made, LPUNKNOWN outer)
{
    if (guid || !made || outer) {
        refuse("unknown kind of device");
    }
    *made = &device;
    return DS_OK;
}

// The game lets go of the device only when it leaves for another program.
ULONG IDirectSound_Release(LPDIRECTSOUND asked)
{
    check_device(asked);
    return 0;
}

void DirectSoundUseFullHRTF()
{
    dsound_use_full_hrtf_functions();
}

HRESULT IDirectSound_SetCooperativeLevel(LPDIRECTSOUND asked, void *window,
                                         DWORD level)
{
    check_device(asked);
    if (window || level != DSSCL_PRIORITY) {
        refuse("unknown cooperative level");
    }
    return DS_OK;
}

// The image holds programs for the chip's signal processor, which is not here.
// The game keeps the description but never reads it, so a use of this null
// would stop.
HRESULT IDirectSound_DownloadEffectsImage(LPDIRECTSOUND asked,
                                          const void *image, DWORD bytes,
                                          const DSEFFECTIMAGELOC *effects,
                                          DSEFFECTIMAGEDESC **description)
{
    check_device(asked);
    if (!image || !bytes || !effects || !description) {
        refuse("no image of effects");
    }
    *description = nullptr;
    return DS_OK;
}

HRESULT IDirectSound_SetMixBinHeadroom(LPDIRECTSOUND asked, DWORD bin,
                                       DWORD steps)
{
    check_device(asked);
    // The chip has 3 bits for it.
    if (bin >= DSMIXBIN_COUNT || steps > 7) {
        refuse("headroom " + std::to_string(steps) + " of mix bin " +
               std::to_string(bin));
    }
    ngb::sound_settings().m_abMixBinHeadroom[bin] = BYTE(steps);
    return DS_OK;
}

HRESULT IDirectSound_CreateSoundBuffer(LPDIRECTSOUND asked,
                                       const DSBUFFERDESC *wanted,
                                       LPDIRECTSOUNDBUFFER *made,
                                       LPUNKNOWN outer)
{
    check_device(asked);
    if (!wanted || !made || outer) {
        refuse("unknown kind of buffer");
    }
    *made = ngb::wants_stream_buffer(*wanted)
                ? ngb::create_stream_buffer(*wanted)
                : ngb::create_bank_buffer(*wanted);
    return DS_OK;
}

ULONG IDirectSoundBuffer_Release(LPDIRECTSOUNDBUFFER buffer)
{
    if (auto *ring = ngb::stream_buffer(buffer)) {
        ngb::release_stream_buffer(*ring);
    } else {
        ngb::release_bank_buffer(bank(buffer));
    }
    return 0;
}

HRESULT IDirectSoundBuffer_SetBufferData(LPDIRECTSOUNDBUFFER buffer, void *data,
                                         DWORD bytes)
{
    bank(buffer).set_data(data, bytes);
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetLoopRegion(LPDIRECTSOUNDBUFFER buffer,
                                         DWORD start, DWORD bytes)
{
    bank(buffer).set_loop(start, bytes);
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetCurrentPosition(LPDIRECTSOUNDBUFFER buffer,
                                              DWORD position)
{
    if (auto *ring = ngb::stream_buffer(buffer)) {
        ring->seek(position);
    } else {
        bank(buffer).seek(position);
    }
    return DS_OK;
}

HRESULT IDirectSoundBuffer_GetCurrentPosition(LPDIRECTSOUNDBUFFER buffer,
                                              DWORD *position, DWORD *write)
{
    auto *ring = ngb::stream_buffer(buffer);
    if (write && !ring) {
        refuse("the write cursor of a bank's sound");
    }
    if (position) {
        *position = ring ? ring->position() : bank(buffer).position();
    }
    if (write) {
        *write = ring->write_position();
    }
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetVolume(LPDIRECTSOUNDBUFFER buffer, LONG volume)
{
    if (auto *ring = ngb::stream_buffer(buffer)) {
        ring->set_volume(volume);
    } else {
        bank(buffer).set_volume(volume);
    }
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetHeadroom(LPDIRECTSOUNDBUFFER buffer,
                                       DWORD headroom)
{
    if (auto *ring = ngb::stream_buffer(buffer)) {
        ring->set_headroom(headroom);
    } else {
        bank(buffer).set_headroom(headroom);
    }
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetMixBins(LPDIRECTSOUNDBUFFER buffer,
                                      const DSMIXBINS *bins)
{
    if (auto *ring = ngb::stream_buffer(buffer)) {
        if (!bins) {
            refuse("no mix bins for a stream's ring");
        }
        ring->set_mix_bins(*bins);
    } else {
        bank(buffer).set_mix_bins(bins);
    }
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetFilter(LPDIRECTSOUNDBUFFER buffer,
                                     const DSFILTERDESC *filter)
{
    if (!filter) {
        refuse("no filter");
    }
    bank(buffer).set_filter(*filter);
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetMinDistance(LPDIRECTSOUNDBUFFER buffer,
                                          FLOAT distance, DWORD apply)
{
    source(buffer, SOURCE_DISTANCES, apply,
           std::isfinite(distance) && distance >= 0)
        .flMinDistance = distance;
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetMaxDistance(LPDIRECTSOUNDBUFFER buffer,
                                          FLOAT distance, DWORD apply)
{
    source(buffer, SOURCE_DISTANCES, apply,
           std::isfinite(distance) && distance >= 0)
        .flMaxDistance = distance;
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetRolloffFactor(LPDIRECTSOUNDBUFFER buffer,
                                            FLOAT factor, DWORD apply)
{
    source(buffer, SOURCE_ROLLOFF_FACTOR, apply,
           std::isfinite(factor) && factor >= 0)
        .flRolloffFactor = factor;
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetPosition(LPDIRECTSOUNDBUFFER buffer, FLOAT x,
                                       FLOAT y, FLOAT z, DWORD apply)
{
    source(buffer, SOURCE_POSITION, apply, finite(x, y, z)).vPosition = {x, y,
                                                                         z};
    return DS_OK;
}

HRESULT IDirectSoundBuffer_SetVelocity(LPDIRECTSOUNDBUFFER buffer, FLOAT x,
                                       FLOAT y, FLOAT z, DWORD apply)
{
    source(buffer, SOURCE_VELOCITY, apply, finite(x, y, z)).vVelocity = {x, y,
                                                                         z};
    return DS_OK;
}

HRESULT IDirectSoundBuffer_Play(LPDIRECTSOUNDBUFFER buffer, DWORD first,
                                DWORD second, DWORD flags)
{
    if (first || second) {
        refuse("Play with a priority");
    }
    if (auto *ring = ngb::stream_buffer(buffer)) {
        ring->play(flags);
    } else {
        bank(buffer).play(flags);
    }
    return DS_OK;
}

HRESULT IDirectSoundBuffer_GetStatus(LPDIRECTSOUNDBUFFER buffer, DWORD *status)
{
    auto *ring = ngb::stream_buffer(buffer);
    *status = ring ? ring->status() : bank(buffer).status();
    return DS_OK;
}

// The game waits for a stop without letting a blank pass, so it takes effect at
// once.
HRESULT IDirectSoundBuffer_StopEx(LPDIRECTSOUNDBUFFER buffer,
                                  REFERENCE_TIME time, DWORD flags)
{
    if (time || flags) {
        refuse("StopEx at a later time");
    }
    bank(buffer).stop();
    return DS_OK;
}

// What the library needs of the console. It takes its objects from the kernel's
// pool. It raises the interrupt level around what an interrupt could disturb,
// and none comes here.
void *ExAllocatePoolWithTag(ULONG size, ULONG)
{
    return std::malloc(size);
}

ULONG ExQueryPoolBlockSize(void *block)
{
    return malloc_size(block);
}

void ExFreePool(void *block)
{
    std::free(block);
}

KIRQL KeGetCurrentIrql()
{
    return DISPATCH_LEVEL;
}

KIRQL KfRaiseIrql(KIRQL)
{
    refuse("the library raised the interrupt level");
}

void KfLowerIrql(KIRQL)
{
    refuse("the library lowered the interrupt level");
}

// The library saves the floating-point state only inside a deferred call. An
// optimized build sees that there is none and leaves these out.
NTSTATUS KeSaveFloatingPointState(void *)
{
    refuse("the library saved the floating-point state");
}

NTSTATUS KeRestoreFloatingPointState(void *)
{
    refuse("the library restored the floating-point state");
}

volatile DWORD &mcpx_register(DWORD offset)
{
    refuse("the library used the chip's register " + std::to_string(offset));
}
