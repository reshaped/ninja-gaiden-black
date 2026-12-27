// IDirectSound and IDirectSoundBuffer entry points, object state,
// synchronization and 3D audio calculations

#include <d3d8types.h>
#include <dsound.h>
#include <guiddef.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <windef.h>
#include <winerror.h>
#include <winnt.h>
#include <xbox.h>
#include <xboxkrnl.h>
#include "dsound/section.h"
#include "dsound/apu.h"
#include "dsound/arithmetic.h"
#include "dsound/buffer.h"
#include "dsound/core.h"
#include "dsound/directsound.h"
#include "dsound/ds3d.h"
#include "dsound/gp_dsp.h"
#include "dsound/guard.h"
#include "dsound/hrtf.h"
#include "dsound/list.h"
#include "dsound/memory.h"
#include "dsound/ref_count.h"
#include "dsound/reverb.h"
#include "dsound/settings.h"
#include "dsound/voice.h"
#include "xboxkrnl/rtl.h"
#include "xboxkrnl/thread.h"
#include "dsound/directsound/values.inc"

// the format of a VOICE_MIXES buffer
WAVEFORMATEX mixin_format = {
#include "dsound/directsound/mixin_format.inc"
};

extern DSMIXBINS mixbins_5_1;
extern DSMIXBINS mixbins_quad;
extern DSMIXBINS mixbins_stereo;

// a voice's default mix bins, by half its channels
DSMIXBINS *default_mixbins[4] = {
#include "dsound/directsound/default_mixbins.inc"
};

// the default of a voice that sends its output to a buffer
DSMIXBINS empty_mixbins;

WAVEFORMATEX silence_format = {
#include "dsound/directsound/silence_format.inc"
};

// default 3D and I3DL2 settings for the listener and DSBCAPS_CTRL3D voices
DSI3DL2LISTENER default_i3dl2_listener = {
#include "dsound/directsound/default_i3dl2_listener.inc"
};

DS3DLISTENER default_3d_listener = {
#include "dsound/directsound/default_3d_listener.inc"
};

DSI3DL2BUFFER default_i3dl2_buffer = {
#include "dsound/directsound/default_i3dl2_buffer.inc"
};
DS3DBUFFER default_3d_buffer = {
#include "dsound/directsound/default_3d_buffer.inc"
};

extern const DSMIXBINVOLUMEPAIR mixbins_3d_pairs[5];
extern const DSMIXBINVOLUMEPAIR mixbins_5_1_pairs[6];
extern const DSMIXBINVOLUMEPAIR mixbins_quad_pairs[4];
extern const DSMIXBINVOLUMEPAIR mixbins_stereo_pairs[2];

// the default of a VOICE_3D voice
DSMIXBINS mixbins_3d = {
#include "dsound/directsound/mixbins_3d.inc"
};

DSMIXBINS mixbins_5_1 = {
#include "dsound/directsound/mixbins_5_1.inc"
};

DSMIXBINS mixbins_quad = {
#include "dsound/directsound/mixbins_quad.inc"
};

DSMIXBINS mixbins_stereo = {
#include "dsound/directsound/mixbins_stereo.inc"
};

const DSMIXBINVOLUMEPAIR mixbins_3d_pairs[5] = {
#include "dsound/directsound/mixbins_3d_pairs.inc"
};

const DSMIXBINVOLUMEPAIR mixbins_5_1_pairs[6] = {
#include "dsound/directsound/mixbins_5_1_pairs.inc"
};

const DSMIXBINVOLUMEPAIR mixbins_quad_pairs[4] = {
#include "dsound/directsound/mixbins_quad_pairs.inc"
};

const DSMIXBINVOLUMEPAIR mixbins_stereo_pairs[2] = {
#include "dsound/directsound/mixbins_stereo_pairs.inc"
};

DWORD unread_3964cc = {
#include "dsound/directsound/unread_3964cc.inc"
};

// number of active AutoFpState scopes in a DPC. the outermost saves to
// fp_save_area
ULONG fp_save_depth;

// the executable's table of library functions and data, .XTLID, lists
// unread_39660c, unread_396610 and unread_396620
DWORD unread_39660c = {
#include "dsound/directsound/unread_39660c.inc"
};

DWORD unread_396610 = {
#include "dsound/directsound/unread_396610.inc"
};

DWORD unread_396614 = {
#include "dsound/directsound/unread_396614.inc"
};

DWORD unread_396620;

DWORD speaker_config;

DWORD speaker_config_override = SPEAKER_CONFIG_NO_OVERRIDE;

BOOL dsound_stopped;

BOOL reverb_initializes_params_twice;

// free, with no thread waiting
RTL_CRITICAL_SECTION dsound_lock = {
    DSOUND_LOCK_TYPE,
    DSOUND_LOCK_ABSOLUTE,
    DSOUND_LOCK_SIZE,
    DSOUND_LOCK_INSERTED,
    DSOUND_LOCK_SIGNAL_STATE,
    {&dsound_lock.WaitListHead, &dsound_lock.WaitListHead},
    DSOUND_LOCK_COUNT,
    DSOUND_LOCK_RECURSION_COUNT,
    0};

// the one CDirectSound, or null
CDirectSound *dsound_instance;

ULONG fp_save_area[8];

HrtfFunctions hrtf_functions;

LIST_ENTRY *dsound_list_remove(LIST_ENTRY *pEntry)
{
    if (!IsListEmpty(pEntry)) {
        // @hack spelling: unlink by writing Flink->Blink before Blink->Flink
        // rather than calling RemoveEntryList
        pEntry->Flink->Blink = pEntry->Blink;
        pEntry->Blink->Flink = pEntry->Flink;
        InitializeListHead(pEntry);
    }
    return pEntry;
}

void *__cdecl CRefCount::operator new(DSOUND_OBJECT_SIZE size)
{
    return dsound_alloc(DSOUND_TAG_OBJECT, size, TRUE);
}

void Irql::Raise()
{
    m_fRaised = KeGetCurrentIrql() < DISPATCH_LEVEL;
    if (m_fRaised) {
        m_irql = KfRaiseIrql(DISPATCH_LEVEL);
    }
}

void Irql::Lower()
{
    if (m_fRaised) {
        KfLowerIrql(m_irql);
        m_fRaised = FALSE;
    }
}

void AutoFpState::Save()
{
    if (dpc_routine_active() && fp_save_depth++ == 0) {
        KeSaveFloatingPointState(fp_save_area);
    }
}

void AutoFpState::Restore()
{
    if (dpc_routine_active() && --fp_save_depth == 0) {
        KeRestoreFloatingPointState(fp_save_area);
    }
}

ULONG __stdcall CRefCount::AddRef()
{
    return ++m_ulRefCount;
}

void __stdcall CRefCount::FinalRelease()
{
    m_ulRefCount = 0;
    delete this;
}

ULONG __stdcall CRefCount::Release()
{
    if (m_ulRefCount > 0 && --m_ulRefCount == 0) {
        FinalRelease();
        return 0;
    }
    return m_ulRefCount;
}

LONG dsound_volume_from_amplitude(float amplitude)
{
    if (amplitude <= 0.0F) {
        return DSBVOLUME_MIN;
    }
    if (amplitude >= 1.0F) {
        return 0;
    }
    return dsound_float_to_long(log10(amplitude) * TENFOLD_VOLUME);
}

// return the number of mask's lowest set bit. mask must not be 0, unchecked
// @asm opcode: bsf
DWORD __fastcall dsound_lowest_set_bit(DWORD mask)
{
#ifdef NGB_ARM64
    return __builtin_ctzl(mask);
#else
    // clang-format off
    __asm bsf eax, ecx
    // clang-format on
#endif
}

// these call hrtf_functions, all null until DirectSoundUseFullHRTF
void dsound_hrtf_call_angles(DWORD dwMode, const D3DVECTOR *pOrientFront,
                             const D3DVECTOR *pOrientTop,
                             const D3DVECTOR *pOrientRight,
                             const D3DVECTOR *pRelative, float flDistance,
                             float *pflAzimuth, float *pflElevation)
{
    hrtf_functions.pfnAngles(dwMode, pOrientFront, pOrientTop, pOrientRight,
                             pRelative, flDistance, pflAzimuth, pflElevation);
}

void dsound_hrtf_call_distance_volume(float flRolloffFactor,
                                      float flMinDistance, float flMaxDistance,
                                      const FLOAT *pflCurve, DWORD dwCurveCount,
                                      float flDistance, BOOL fMuteAtMaxDistance,
                                      LONG *plVolume)
{
    hrtf_functions.pfnDistanceVolume(flRolloffFactor, flMinDistance,
                                     flMaxDistance, pflCurve, dwCurveCount,
                                     flDistance, fMuteAtMaxDistance, plVolume);
}

void dsound_hrtf_call_cone_volume(DWORD dwInsideConeAngle,
                                  DWORD dwOutsideConeAngle,
                                  LONG lConeOutsideVolume, float flAngle,
                                  LONG *plVolume)
{
    hrtf_functions.pfnConeVolume(dwInsideConeAngle, dwOutsideConeAngle,
                                 lConeOutsideVolume, flAngle, plVolume);
}

void dsound_hrtf_call_front_back_volume(float flDistanceFactor,
                                        float flDistance, float flAzimuth,
                                        float flElevation, BOOL fRear,
                                        LONG *plFrontVolume, LONG *plBackVolume)
{
    hrtf_functions.pfnFrontBackVolume(flDistanceFactor, flDistance, flAzimuth,
                                      flElevation, fRear, plFrontVolume,
                                      plBackVolume);
}

void dsound_hrtf_call_center_volume(float flAzimuth, float flElevation,
                                    LONG *plFrontPairVolume,
                                    LONG *plCenterVolume)
{
    hrtf_functions.pfnCenterVolume(flAzimuth, flElevation, plFrontPairVolume,
                                   plCenterVolume);
}

void dsound_hrtf_call_doppler_pitch(float flDistanceFactor,
                                    float flDopplerFactor, float flVelocity,
                                    LONG *plPitch)
{
    hrtf_functions.pfnDopplerPitch(flDistanceFactor, flDopplerFactor,
                                   flVelocity, plPitch);
}

BOOL dsound_lock_enter_if_passive(void)
{
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return FALSE;
    }
    RtlEnterCriticalSection(&dsound_lock);
    return TRUE;
}

HRESULT CMcpxApu::LoadEffectsImage(const void *pvImageBuffer, DWORD dwImageSize,
                                   DSEFFECTIMAGEDESC **ppImageDesc)
{
    HRESULT hr = m_pGpDsp->LoadImage(pvImageBuffer, dwImageSize, ppImageDesc);
    if (SUCCEEDED(hr)) {
        m_dwFlags |= APU_EFFECTS_LOADED;
    } else {
        m_dwFlags &= ~APU_EFFECTS_LOADED;
    }
    return hr;
}

#ifndef NGB_ARM64 // the port has entry points of its own
HRESULT __stdcall IDirectSound_SetCooperativeLevel(LPDIRECTSOUND pDirectSound,
                                                   void *hWnd, DWORD dwLevel)
{
    return DS_OK;
}

ULONG __stdcall IDirectSound_Release(LPDIRECTSOUND pDirectSound)
{
    return static_cast<CDirectSound *>(pDirectSound)->Release();
}

HRESULT __stdcall IDirectSoundBuffer_Unlock(LPDIRECTSOUNDBUFFER pBuffer,
                                            void *pvLock1, DWORD dwLockSize1,
                                            void *pvLock2, DWORD dwLockSize2)
{
    return DS_OK;
}

ULONG __stdcall IDirectSoundBuffer_Release(LPDIRECTSOUNDBUFFER pBuffer)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->Release();
}

void __stdcall DirectSoundUseFullHRTF(void)
{
    AutoLock lock;
    dsound_use_full_hrtf_functions();
}
#endif

LONG __stdcall XAudioCalculatePitch(DWORD dwFrequency)
{
    AutoFpState fp;
    if (dwFrequency == APU_SAMPLE_RATE) {
        return 0;
    }
    return dsound_ratio_to_pitch((float)dwFrequency / APU_SAMPLE_RATE);
}

void CDirectSoundSettings::SetEffectImageLocations(
    const DSEFFECTIMAGELOC *pLocations)
{
    if (pLocations) {
        m_EffectLocations = *pLocations;
    } else {
        // every byte of DSFX_IMAGELOC_UNUSED is the same
        memset(&m_EffectLocations, DSFX_IMAGELOC_UNUSED,
               sizeof(m_EffectLocations));
    }
}

CDirectSound::CDirectSound() : CRefCount(2)
{
    dsound_instance = this;
    InitializeListHead(&m_lstVoices);
}

HRESULT __stdcall CDirectSound::GetSpeakerConfig(DWORD *pdwSpeakerConfig)
{
    ENTER_EXTERNAL_METHOD();
    *pdwSpeakerConfig = speaker_config & ~SPEAKER_NO_3D_REAR;
    return DS_OK;
}

HRESULT __stdcall CDirectSound::DownloadEffectsImage(
    const void *pvImageBuffer, DWORD dwImageSize,
    const DSEFFECTIMAGELOC *pImageLoc, DSEFFECTIMAGEDESC **ppImageDesc)
{
    ENTER_EXTERNAL_METHOD();
    // @bug memory: the locations survive a failed image load.
    // CMcpxApu::CommitI3dl2Listener then looks up reverb through a null image
    // pointer
    m_pSettings->SetEffectImageLocations(pImageLoc);
    return m_pApu->LoadEffectsImage(pvImageBuffer, dwImageSize, ppImageDesc);
}

HRESULT __stdcall CDirectSound::SetMixBinHeadroom(DWORD dwMixBin,
                                                  DWORD dwHeadroom)
{
    ENTER_EXTERNAL_METHOD();
    m_pSettings->m_abMixBinHeadroom[dwMixBin] = (BYTE)dwHeadroom;
    return m_pApu->CommitMixBinHeadroom(dwMixBin);
}

void __stdcall CDirectSound::DoWork()
{
    ENTER_EXTERNAL_VOID_METHOD();
    m_pApu->ServiceWork();
}

void CDirectSoundVoiceSettings::SetMixBinVolumes(const DSMIXBINS *pMixBins)
{
    for (DWORD i = 0; i < pMixBins->dwMixBinCount; i++) {
        m_alMixBinVolumes[pMixBins->lpMixBinVolumePairs[i].dwMixBin] =
            pMixBins->lpMixBinVolumePairs[i].lVolume;
    }
}

void CDirectSoundVoiceSettings::AddMixBin(DWORD dwMixBin)
{
    AutoIrql irql;
    DWORD dwListed = 0;
    for (DWORD i = 0; i < m_dwMixBinCount; i++) {
        if (dwMixBin == m_abMixBins[i]) {
            dwListed++;
        }
    }
    if (dwListed < m_Format.bChannelCount) {
        DWORD dwMissing = m_Format.bChannelCount - dwListed;
        if (m_dwMixBinCount + dwMissing > DSMIXBIN_ASSIGNMENT_MAX) {
            m_dwMixBinCount = DSMIXBIN_ASSIGNMENT_MAX - dwMissing;
        }
        while (dwMissing--) {
            m_abMixBins[m_dwMixBinCount++] = (BYTE)dwMixBin;
        }
    }
}

HRESULT __stdcall CDirectSoundVoice::SetPitch(LONG lPitch)
{
    m_pSettings->m_lPitch = lPitch;
    return m_pVoice->CommitPitch();
}

HRESULT __stdcall CDirectSoundVoice::SetVolume(LONG lVolume)
{
    m_pSettings->m_lVolume = lVolume - m_pSettings->m_lHeadroom;
    return m_pVoice->CommitVolume();
}

HRESULT __stdcall CDirectSoundVoice::SetFilter(const DSFILTERDESC *pFilterDesc)
{
    return m_pVoice->CommitFilter(pFilterDesc);
}

HRESULT __stdcall CDirectSoundVoice::SetHeadroom(DWORD dwHeadroom)
{
    m_pSettings->SetHeadroom(dwHeadroom);
    return m_pVoice->CommitVolume();
}

HRESULT __stdcall CDirectSoundVoice::SetMixBinVolumes(const DSMIXBINS *pMixBins)
{
    m_pSettings->SetMixBinVolumes(pMixBins);
    return m_pVoice->CommitVolume();
}

HRESULT __stdcall CDirectSoundVoice::CommitDeferredSettings()
{
    m_pVoice->Commit3dSettings();
    return DS_OK;
}

HRESULT CDirectSoundBufferSettings::SetNotificationPositions(
    DWORD dwNotifyCount, const DSBPOSITIONNOTIFY *paNotifies)
{
    HRESULT hr = DS_OK;
    DWORD i = 0;
    if (m_paNotifies) {
        dsound_free(m_paNotifies);
        m_paNotifies = 0;
    }
    // @bug memory: allocation failure leaves m_dwNotifyCount set. CMcpxBuffer
    // would read notifications through null. the only caller is the destructor,
    // which passes zero
    m_dwNotifyCount = dwNotifyCount;
    if (dwNotifyCount) {
        m_paNotifies = (DSBPOSITIONNOTIFY *)dsound_alloc(
            DSOUND_TAG_DATA, dwNotifyCount * sizeof(DSBPOSITIONNOTIFY), FALSE);
        hr = m_paNotifies ? DS_OK : E_OUTOFMEMORY;
        if (SUCCEEDED(hr)) {
            memcpy(m_paNotifies, paNotifies,
                   dwNotifyCount * sizeof(DSBPOSITIONNOTIFY));
            // sort by dwOffset
            while (i < m_dwNotifyCount - 1) {
                if (m_paNotifies[i].dwOffset > m_paNotifies[i + 1].dwOffset) {
                    DSBPOSITIONNOTIFY Notify = m_paNotifies[i];
                    m_paNotifies[i] = m_paNotifies[i + 1];
                    m_paNotifies[i + 1] = Notify;
                    i = 0;
                } else {
                    i++;
                }
            }
        }
    }
    return hr;
}

ULONG __stdcall CDirectSound::AddRef()
{
    // @bug logic: after shutdown, AddRef and Release on both object types
    // return E_FAIL as the reference count without updating it
    ENTER_EXTERNAL_METHOD();
    return CRefCount::AddRef();
}

ULONG __stdcall CDirectSoundBuffer::Release()
{
    ENTER_EXTERNAL_METHOD();
    return CRefCount::Release();
}

HRESULT __stdcall CDirectSoundBuffer::Play(DWORD dwReserved1, DWORD dwReserved2,
                                           DWORD dwFlags)
{
    ENTER_EXTERNAL_METHOD();
    return m_pBuffer->PlayBuffer(dwFlags);
}

HRESULT __stdcall CDirectSoundBuffer::Stop()
{
    ENTER_EXTERNAL_METHOD();
    return m_pBuffer->StopBuffer(0);
}

HRESULT __stdcall CDirectSoundBuffer::StopEx(REFERENCE_TIME rtTimeStamp,
                                             DWORD dwFlags)
{
    ENTER_EXTERNAL_METHOD();
    return m_pBuffer->StopBufferEx(rtTimeStamp, dwFlags);
}

HRESULT __stdcall CDirectSoundBuffer::GetStatus(DWORD *pdwStatus)
{
    ENTER_EXTERNAL_METHOD();
    return m_pBuffer->GetBufferStatus(pdwStatus);
}

HRESULT __stdcall CDirectSoundBuffer::SetLoopRegion(DWORD dwLoopStart,
                                                    DWORD dwLoopLength)
{
    ENTER_EXTERNAL_METHOD();
    HRESULT hr = DS_OK;
    if (dwLoopLength) {
        if (dwLoopStart + dwLoopLength > m_pBufferSettings->m_dwPlayBytes) {
            hr = DSERR_INVALIDCALL;
        }
    } else {
        dwLoopLength = m_pBufferSettings->m_dwPlayBytes - dwLoopStart;
    }
    if (SUCCEEDED(hr)) {
        CDirectSoundBufferSettings *pSettings = m_pBufferSettings;
        pSettings->m_dwLoopStart = dwLoopStart;
        pSettings->m_dwLoopLength = dwLoopLength;
        hr = m_pBuffer->CommitLoopRegion();
    }
    return hr;
}

HRESULT __stdcall CDirectSoundBuffer::GetCurrentPosition(DWORD *pdwPlayCursor,
                                                         DWORD *pdwWriteCursor)
{
    ENTER_EXTERNAL_METHOD();
    return m_pBuffer->GetBufferPosition(pdwPlayCursor, pdwWriteCursor);
}

HRESULT __stdcall CDirectSoundBuffer::Lock(DWORD dwOffset, DWORD dwBytes,
                                           void **ppvAudioPtr1,
                                           DWORD *pdwAudioBytes1,
                                           void **ppvAudioPtr2,
                                           DWORD *pdwAudioBytes2, DWORD dwFlags)
{
    HRESULT hr = DS_OK;
    ENTER_EXTERNAL_METHOD();
    if (dwFlags & DSBLOCK_FROMWRITECURSOR) {
        hr = GetCurrentPosition(0, &dwOffset);
    }
    if (SUCCEEDED(hr)) {
        if (dwFlags & DSBLOCK_ENTIREBUFFER) {
            dwBytes = m_pBufferSettings->m_dwBufferBytes;
        }
        *ppvAudioPtr1 = m_pBufferSettings->m_pbBufferData + dwOffset;
        *pdwAudioBytes1 =
            dwBytes < m_pBufferSettings->m_dwBufferBytes - dwOffset
                ? dwBytes
                : m_pBufferSettings->m_dwBufferBytes - dwOffset;
        if (ppvAudioPtr2 && pdwAudioBytes2) {
            if (*pdwAudioBytes1 < dwBytes) {
                *ppvAudioPtr2 = m_pBufferSettings->m_pbBufferData;
                *pdwAudioBytes2 = dwBytes - *pdwAudioBytes1;
            } else {
                *ppvAudioPtr2 = 0;
                *pdwAudioBytes2 = 0;
            }
        }
    }
    return hr;
}

HRESULT __stdcall CDirectSoundBuffer::SetCurrentPosition(DWORD dwPlayCursor)
{
    ENTER_EXTERNAL_METHOD();
    return m_pBuffer->SetBufferPosition(dwPlayCursor);
}

void dsound_calculate_3d(const Listener3d *pListener, const Source3d *pSource,
                         const I3dl2Listener3d *pI3dl2Listener,
                         const I3dl2Source3d *pI3dl2Source, Results3d *pResults)
{
    AutoFpState fp;
    Results3d results;
    DWORD dwFlags = pListener->dwFlags | pSource->dwFlags;
    if (dwFlags & SOURCE_MODE) {
        dwFlags |= SOURCE_ALL;
    }

    if (dwFlags & (LISTENER_ROLLOFF_FACTOR | SOURCE_DISTANCES |
                   SOURCE_ROLLOFF_FACTOR | SOURCE_OUTPUT | SOURCE_DISTANCE)) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            dsound_hrtf_call_distance_volume(
                pListener->flRolloffFactor * pSource->flRolloffFactor,
                pSource->flMinDistance, pSource->flMaxDistance,
                pSource->pflRolloffCurve, pSource->dwRolloffCurveCount,
                pSource->flDistance,
                (pSource->dwOutputFlags & OUTPUT_MUTE_AT_MAX) != 0,
                &results.lDistanceVolume);
        } else {
            results.lDistanceVolume = 0;
        }
        if (results.lDistanceVolume != pResults->lDistanceVolume) {
            pResults->dwFlags |= RESULT_DISTANCE_VOLUME;
            pResults->lDistanceVolume = results.lDistanceVolume;
        }
    }

    if (dwFlags &
        (SOURCE_CONE_ANGLES | SOURCE_CONE_OUTSIDE_VOLUME | SOURCE_CONE_ANGLE)) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            dsound_hrtf_call_cone_volume(
                pSource->dwInsideConeAngle, pSource->dwOutsideConeAngle,
                pSource->lConeOutsideVolume, pSource->flConeAngle,
                &results.lConeVolume);
        } else {
            results.lConeVolume = 0;
        }
        if (results.lConeVolume != pResults->lConeVolume) {
            pResults->dwFlags |= RESULT_CONE_VOLUME;
            pResults->lConeVolume = results.lConeVolume;
        }
    }

    if (dwFlags & (LISTENER_DISTANCE_FACTOR | SOURCE_DISTANCE_FACTOR |
                   SOURCE_OUTPUT | SOURCE_DISTANCE | SOURCE_ANGLES)) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            dsound_hrtf_call_front_back_volume(
                pListener->flDistanceFactor * pSource->flDistanceFactor,
                pSource->flDistance, pSource->flAzimuth, pSource->flElevation,
                pSource->dwOutputFlags & OUTPUT_REAR, &results.lFrontVolume,
                &results.lBackVolume);
        } else {
            results.lFrontVolume = 0;
            results.lBackVolume = 0;
        }
        if (results.lFrontVolume != pResults->lFrontVolume ||
            results.lBackVolume != pResults->lBackVolume) {
            pResults->dwFlags |= RESULT_FRONT_BACK_VOLUME;
            pResults->lFrontVolume = results.lFrontVolume;
            pResults->lBackVolume = results.lBackVolume;
        }
    }

    if (dwFlags & (SOURCE_OUTPUT | SOURCE_ANGLES)) {
        if (pSource->dwMode != DS3DMODE_DISABLE &&
            (pSource->dwOutputFlags & OUTPUT_CENTER)) {
            dsound_hrtf_call_center_volume(
                pSource->flAzimuth, pSource->flElevation,
                &results.lFrontPairVolume, &results.lCenterVolume);
        } else {
            results.lFrontPairVolume = 0;
            results.lCenterVolume = 0;
        }
        if (results.lFrontPairVolume != pResults->lFrontPairVolume ||
            results.lCenterVolume != pResults->lCenterVolume) {
            pResults->dwFlags |= RESULT_CENTER_VOLUME;
            pResults->lFrontPairVolume = results.lFrontPairVolume;
            pResults->lCenterVolume = results.lCenterVolume;
        }
    }

    if (dwFlags & (LISTENER_DISTANCE_FACTOR | LISTENER_DOPPLER_FACTOR |
                   SOURCE_DISTANCE_FACTOR | SOURCE_DOPPLER_FACTOR |
                   SOURCE_DOPPLER_VELOCITY)) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            dsound_hrtf_call_doppler_pitch(
                pListener->flDistanceFactor * pSource->flDistanceFactor,
                pListener->flDopplerFactor * pSource->flDopplerFactor,
                pSource->flDopplerVelocity, &results.lDopplerPitch);
        } else {
            results.lDopplerPitch = 0;
        }
        if (results.lDopplerPitch != pResults->lDopplerPitch) {
            pResults->dwFlags |= RESULT_DOPPLER_PITCH;
            pResults->lDopplerPitch = results.lDopplerPitch;
        }
    }

    if (dwFlags & SOURCE_ANGLES) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            results.flAzimuth = pSource->flAzimuth;
            results.flElevation = pSource->flElevation;
        } else {
            results.flAzimuth = 0.0F;
            results.flElevation = 0.0F;
        }
        if (results.flAzimuth != pResults->flAzimuth ||
            results.flElevation != pResults->flElevation) {
            pResults->dwFlags |= RESULT_ANGLES;
            pResults->flAzimuth = results.flAzimuth;
            pResults->flElevation = results.flElevation;
        }
    }

    if (pI3dl2Listener && pI3dl2Source &&
        ((dwFlags & (SOURCE_OUTPUT | SOURCE_DISTANCE)) ||
         ((pI3dl2Listener->dwFlags | pI3dl2Source->dwFlags) &
          (I3DL2_LISTENER_ROOM_ROLLOFF | I3DL2_LISTENER_HF_REFERENCE |
           I3DL2_SOURCE_ALL)))) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            dsound_i3dl2_source_levels(
                pSource->flDistance, pI3dl2Listener->flRoomRolloffFactor,
                pI3dl2Listener->flHFReference, pI3dl2Source,
                &results.lDirectLevel, &results.lRoomLevel,
                &results.lDirectFilter, &results.lRoomFilter);
            if (pSource->dwOutputFlags & OUTPUT_CENTER) {
                results.lRoomFilter = results.lDirectFilter;
            }
        } else {
            results.lDirectLevel = 0;
            results.lRoomLevel = 0;
            results.lDirectFilter = 0;
            results.lRoomFilter = 0;
        }
        if (results.lDirectLevel != pResults->lDirectLevel ||
            results.lRoomLevel != pResults->lRoomLevel) {
            pResults->dwFlags |= RESULT_I3DL2_LEVELS;
            pResults->lDirectLevel = results.lDirectLevel;
            pResults->lRoomLevel = results.lRoomLevel;
        }
        if (results.lDirectFilter != pResults->lDirectFilter ||
            results.lRoomFilter != pResults->lRoomFilter) {
            pResults->dwFlags |= RESULT_FILTERS;
            pResults->lDirectFilter = results.lDirectFilter;
            pResults->lRoomFilter = results.lRoomFilter;
        }
    }
}

void dsound_calculate_reverb(const I3dl2Listener3d *pListener,
                             ReverbParams *pParams)
{
    AutoFpState fp;
    ReverbCalculator calculator;
    if (reverb_initializes_params_twice) {
        // @bug uninitialized: this writes through m_pParams, which only
        // Calculate sets. nothing sets reverb_initializes_params_twice, so it
        // never runs
        calculator.InitializeParams();
    }
    calculator.Calculate(pListener, pParams);
}

CRefCount *dsound_add_ref(CRefCount *object)
{
    if (object) {
        object->AddRef();
    }
    return object;
}

HRESULT __stdcall CDirectSoundBuffer::SetVolume(LONG lVolume)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetVolume(lVolume);
}

HRESULT __stdcall CDirectSoundBuffer::SetFilter(const DSFILTERDESC *pFilterDesc)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetFilter(pFilterDesc);
}

HRESULT __stdcall CDirectSoundBuffer::SetHeadroom(DWORD dwHeadroom)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetHeadroom(dwHeadroom);
}

HRESULT __stdcall CDirectSoundBuffer::SetMixBinVolumes(
    const DSMIXBINS *pMixBins)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetMixBinVolumes(pMixBins);
}

#ifndef NGB_ARM64
HRESULT __stdcall IDirectSound_GetSpeakerConfig(LPDIRECTSOUND pDirectSound,
                                                DWORD *pdwSpeakerConfig)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->GetSpeakerConfig(pdwSpeakerConfig);
}

HRESULT __stdcall IDirectSound_DownloadEffectsImage(
    LPDIRECTSOUND pDirectSound, const void *pvImageBuffer, DWORD dwImageSize,
    const DSEFFECTIMAGELOC *pImageLoc, DSEFFECTIMAGEDESC **ppImageDesc)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->DownloadEffectsImage(pvImageBuffer, dwImageSize, pImageLoc,
                               ppImageDesc);
}

HRESULT __stdcall IDirectSound_SetMixBinHeadroom(LPDIRECTSOUND pDirectSound,
                                                 DWORD dwMixBin,
                                                 DWORD dwHeadroom)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->SetMixBinHeadroom(dwMixBin, dwHeadroom);
}

HRESULT __stdcall IDirectSoundBuffer_SetVolume(LPDIRECTSOUNDBUFFER pBuffer,
                                               LONG lVolume)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetVolume(lVolume);
}

HRESULT __stdcall IDirectSoundBuffer_SetFilter(LPDIRECTSOUNDBUFFER pBuffer,
                                               const DSFILTERDESC *pFilterDesc)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetFilter(pFilterDesc);
}

HRESULT __stdcall IDirectSoundBuffer_SetHeadroom(LPDIRECTSOUNDBUFFER pBuffer,
                                                 DWORD dwHeadroom)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetHeadroom(dwHeadroom);
}

HRESULT __stdcall
IDirectSoundBuffer_SetMixBinVolumes(LPDIRECTSOUNDBUFFER pBuffer,
                                    const DSMIXBINS *pMixBins)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetMixBinVolumes(
        pMixBins);
}

HRESULT __stdcall IDirectSoundBuffer_Play(LPDIRECTSOUNDBUFFER pBuffer,
                                          DWORD dwReserved1, DWORD dwReserved2,
                                          DWORD dwFlags)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->Play(
        dwReserved1, dwReserved2, dwFlags);
}

HRESULT __stdcall IDirectSoundBuffer_Stop(LPDIRECTSOUNDBUFFER pBuffer)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->Stop();
}

HRESULT __stdcall IDirectSoundBuffer_StopEx(LPDIRECTSOUNDBUFFER pBuffer,
                                            REFERENCE_TIME rtTimeStamp,
                                            DWORD dwFlags)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->StopEx(rtTimeStamp,
                                                              dwFlags);
}

HRESULT __stdcall IDirectSoundBuffer_SetLoopRegion(LPDIRECTSOUNDBUFFER pBuffer,
                                                   DWORD dwLoopStart,
                                                   DWORD dwLoopLength)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetLoopRegion(
        dwLoopStart, dwLoopLength);
}

HRESULT __stdcall IDirectSoundBuffer_GetStatus(LPDIRECTSOUNDBUFFER pBuffer,
                                               DWORD *pdwStatus)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->GetStatus(pdwStatus);
}

HRESULT __stdcall IDirectSoundBuffer_GetCurrentPosition(
    LPDIRECTSOUNDBUFFER pBuffer, DWORD *pdwPlayCursor, DWORD *pdwWriteCursor)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->GetCurrentPosition(
        pdwPlayCursor, pdwWriteCursor);
}

HRESULT __stdcall
IDirectSoundBuffer_SetCurrentPosition(LPDIRECTSOUNDBUFFER pBuffer,
                                      DWORD dwPlayCursor)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetCurrentPosition(
        dwPlayCursor);
}

HRESULT __stdcall IDirectSoundBuffer_Lock(LPDIRECTSOUNDBUFFER pBuffer,
                                          DWORD dwOffset, DWORD dwBytes,
                                          void **ppvAudioPtr1,
                                          DWORD *pdwAudioBytes1,
                                          void **ppvAudioPtr2,
                                          DWORD *pdwAudioBytes2, DWORD dwFlags)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->Lock(
        dwOffset, dwBytes, ppvAudioPtr1, pdwAudioBytes1, ppvAudioPtr2,
        pdwAudioBytes2, dwFlags);
}
#endif

CDirectSound::~CDirectSound()
{
    dsound_instance = 0;
    RELEASE(m_pApu);
    RELEASE(m_pSettings);
}

// a DSBCAPS_CTRL3D voice gets OUTPUT_CENTER if DSMIXBIN_FRONT_CENTER occupies
// this one-based position in the mix bin list
#define CENTER_MIXBIN_PLACE 5

void CDirectSoundVoiceSettings::SetMixBinList(const DSMIXBINS *pMixBins)
{
    if (!pMixBins) {
        if (m_dwFlags & VOICE_3D) {
            pMixBins = &mixbins_3d;
        } else if (m_pOutputBuffer) {
            pMixBins = &empty_mixbins;
        } else {
            pMixBins = default_mixbins[m_Format.bChannelCount / 2];
        }
    }
    for (DWORD i = 0; i < pMixBins->dwMixBinCount; i++) {
        m_abMixBins[i] = (BYTE)pMixBins->lpMixBinVolumePairs[i].dwMixBin;
        m_alMixBinVolumes[m_abMixBins[i]] =
            pMixBins->lpMixBinVolumePairs[i].lVolume;
    }
    m_dwMixBinCount = pMixBins->dwMixBinCount;
    if (m_pOutputBuffer &&
        (m_pOutputBuffer->m_pBufferSettings->m_dwFlags & VOICE_SUBMIX)) {
        AddMixBin(m_pOutputBuffer->m_pBufferSettings->m_dwInputMixBin);
    }
    if (m_dwFlags & DSBCAPS_CTRL3D) {
        if (m_dwMixBinCount >= CENTER_MIXBIN_PLACE &&
            m_abMixBins[CENTER_MIXBIN_PLACE - 1] == DSMIXBIN_FRONT_CENTER) {
            if (!(m_p3d->Source.dwOutputFlags & OUTPUT_CENTER)) {
                m_p3d->Source.dwOutputFlags |= OUTPUT_CENTER;
                m_p3d->Source.dwFlags |= SOURCE_OUTPUT;
            }
        } else if (m_p3d->Source.dwOutputFlags & OUTPUT_CENTER) {
            m_p3d->Source.dwOutputFlags &= ~OUTPUT_CENTER;
            m_p3d->Source.dwFlags |= SOURCE_OUTPUT;
        }
    }
}

void CDirectSoundVoiceSettings::SetOutputBuffer(
    CDirectSoundBuffer *pOutputBuffer)
{
    AutoIrql irql;
    if (m_pOutputBuffer) {
        if (m_pOutputBuffer->m_pBufferSettings->m_dwFlags & VOICE_SUBMIX) {
            DWORD dwInputMixBin =
                m_pOutputBuffer->m_pBufferSettings->m_dwInputMixBin;
            BYTE abMixBins[DSMIXBIN_ASSIGNMENT_MAX];
            DWORD dwKept = 0;
            for (DWORD i = 0; i < m_dwMixBinCount; i++) {
                if (dwInputMixBin != m_abMixBins[i]) {
                    abMixBins[dwKept++] = m_abMixBins[i];
                }
            }
            memcpy(m_abMixBins, abMixBins, sizeof(abMixBins));
            m_dwMixBinCount = dwKept;
        }
        RELEASE(m_pOutputBuffer);
    }
    m_pOutputBuffer =
        static_cast<CDirectSoundBuffer *>(dsound_add_ref(pOutputBuffer));
    if (m_pOutputBuffer &&
        (m_pOutputBuffer->m_pBufferSettings->m_dwFlags & VOICE_SUBMIX)) {
        DWORD dwInputMixBin =
            m_pOutputBuffer->m_pBufferSettings->m_dwInputMixBin;
        m_dwMixBinCount = 0;
        AddMixBin(dwInputMixBin);
        m_alMixBinVolumes[dwInputMixBin] =
            dsound_volume_from_amplitude(1.0F / m_Format.bChannelCount);
    }
}

CDirectSoundVoice::CDirectSoundVoice(CDirectSound *pDirectSound)
{
    InitializeListHead(&m_leDirectSound);
    m_pDirectSound = static_cast<CDirectSound *>(dsound_add_ref(pDirectSound));
}

CDirectSoundVoice::~CDirectSoundVoice()
{
    dsound_list_remove(&m_leDirectSound);
    RELEASE(m_pVoice);
    RELEASE(m_pSettings);
    RELEASE(m_pDirectSound);
}

void __stdcall CDirectSoundVoice::InitializeVoice(
    CMcpxVoice *pVoice, CDirectSoundVoiceSettings *pSettings)
{
    m_pVoice = static_cast<CMcpxVoice *>(dsound_add_ref(pVoice));
    m_pSettings =
        static_cast<CDirectSoundVoiceSettings *>(dsound_add_ref(pSettings));
    if (m_pSettings->m_dwFlags & DSBCAPS_CTRL3D) {
        dsound_list_insert_tail(&m_pDirectSound->m_lstVoices, &m_leDirectSound);
        if (((speaker_config & SPEAKER_LAYOUT) == DSSPEAKER_SURROUND ||
             (speaker_config & DSSPEAKER_ENABLE_AC3)) &&
            !(speaker_config & SPEAKER_NO_3D_REAR)) {
            m_pSettings->m_p3d->Source.dwOutputFlags |= OUTPUT_REAR;
            m_pSettings->m_p3d->Source.dwFlags |= SOURCE_OUTPUT;
        }
        if (m_pSettings->m_dwFlags & DSBCAPS_MUTE3DATMAXDISTANCE) {
            m_pSettings->m_p3d->Source.dwOutputFlags |= OUTPUT_MUTE_AT_MAX;
            m_pSettings->m_p3d->Source.dwFlags |= SOURCE_OUTPUT;
        }
    }
}

HRESULT __stdcall CDirectSoundVoice::SetFrequency(DWORD dwFrequency)
{
    if (!dwFrequency) {
        dwFrequency = m_pSettings->m_Format.dwSamplesPerSec;
    }
    return SetPitch(XAudioCalculatePitch(dwFrequency));
}

HRESULT __stdcall CDirectSoundVoice::SetMixBins(const DSMIXBINS *pMixBins)
{
    m_pSettings->SetMixBinList(pMixBins);
    return m_pVoice->CommitMixBins();
}

HRESULT __stdcall CDirectSoundVoice::SetMaxDistance(FLOAT flMaxDistance,
                                                    DWORD dwApply)
{
    m_pSettings->m_p3d->Source.flMaxDistance = flMaxDistance;
    m_pSettings->m_p3d->Source.dwFlags |= SOURCE_DISTANCES;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSoundVoice::SetMinDistance(FLOAT flMinDistance,
                                                    DWORD dwApply)
{
    m_pSettings->m_p3d->Source.flMinDistance = flMinDistance;
    m_pSettings->m_p3d->Source.dwFlags |= SOURCE_DISTANCES;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSoundVoice::SetPosition(FLOAT x, FLOAT y, FLOAT z,
                                                 DWORD dwApply)
{
    m_pSettings->m_p3d->Source.vPosition.x = x;
    m_pSettings->m_p3d->Source.vPosition.y = y;
    m_pSettings->m_p3d->Source.vPosition.z = z;
    m_pSettings->m_p3d->Source.dwFlags |= SOURCE_POSITION;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSoundVoice::SetVelocity(FLOAT x, FLOAT y, FLOAT z,
                                                 DWORD dwApply)
{
    m_pSettings->m_p3d->Source.vVelocity.x = x;
    m_pSettings->m_p3d->Source.vVelocity.y = y;
    m_pSettings->m_p3d->Source.vVelocity.z = z;
    m_pSettings->m_p3d->Source.dwFlags |= SOURCE_VELOCITY;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSoundVoice::SetDistanceFactor(FLOAT flDistanceFactor,
                                                       DWORD dwApply)
{
    m_pSettings->m_p3d->Source.flDistanceFactor = flDistanceFactor;
    m_pSettings->m_p3d->Source.dwFlags |= SOURCE_DISTANCE_FACTOR;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSoundVoice::SetRolloffFactor(FLOAT flRolloffFactor,
                                                      DWORD dwApply)
{
    m_pSettings->m_p3d->Source.flRolloffFactor = flRolloffFactor;
    m_pSettings->m_p3d->Source.dwFlags |= SOURCE_ROLLOFF_FACTOR;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

void CDirectSoundBufferSettings::SetPlayRegion(DWORD dwPlayStart,
                                               DWORD dwPlayLength)
{
    m_dwPlayStart = dwPlayStart;
    m_dwPlayBytes = dwPlayLength;
    m_dwLoopStart = 0;
    m_dwLoopLength = dwPlayLength;
}

CDirectSoundBuffer::CDirectSoundBuffer(CDirectSound *pDirectSound)
    : CDirectSoundVoice(pDirectSound)
{
}

CDirectSoundBuffer::~CDirectSoundBuffer()
{
    RELEASE(m_pBuffer);
    RELEASE(m_pBufferSettings);
}

HRESULT __stdcall CDirectSoundBuffer::SetFrequency(DWORD dwFrequency)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetFrequency(dwFrequency);
}

HRESULT __stdcall CDirectSoundBuffer::SetMixBins(const DSMIXBINS *pMixBins)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetMixBins(pMixBins);
}

HRESULT __stdcall CDirectSoundBuffer::SetMaxDistance(FLOAT flMaxDistance,
                                                     DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetMaxDistance(flMaxDistance, dwApply);
}

HRESULT __stdcall CDirectSoundBuffer::SetMinDistance(FLOAT flMinDistance,
                                                     DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetMinDistance(flMinDistance, dwApply);
}

HRESULT __stdcall CDirectSoundBuffer::SetPosition(FLOAT x, FLOAT y, FLOAT z,
                                                  DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetPosition(x, y, z, dwApply);
}

HRESULT __stdcall CDirectSoundBuffer::SetVelocity(FLOAT x, FLOAT y, FLOAT z,
                                                  DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetVelocity(x, y, z, dwApply);
}

HRESULT __stdcall CDirectSoundBuffer::SetDistanceFactor(FLOAT flDistanceFactor,
                                                        DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetDistanceFactor(flDistanceFactor, dwApply);
}

HRESULT __stdcall CDirectSoundBuffer::SetRolloffFactor(FLOAT flRolloffFactor,
                                                       DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    return CDirectSoundVoice::SetRolloffFactor(flRolloffFactor, dwApply);
}

#ifndef NGB_ARM64
HRESULT __stdcall IDirectSoundBuffer_SetFrequency(LPDIRECTSOUNDBUFFER pBuffer,
                                                  DWORD dwFrequency)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetFrequency(
        dwFrequency);
}

HRESULT __stdcall IDirectSoundBuffer_SetMixBins(LPDIRECTSOUNDBUFFER pBuffer,
                                                const DSMIXBINS *pMixBins)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetMixBins(pMixBins);
}

HRESULT __stdcall IDirectSoundBuffer_SetMaxDistance(LPDIRECTSOUNDBUFFER pBuffer,
                                                    FLOAT flMaxDistance,
                                                    DWORD dwApply)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetMaxDistance(
        flMaxDistance, dwApply);
}

HRESULT __stdcall IDirectSoundBuffer_SetMinDistance(LPDIRECTSOUNDBUFFER pBuffer,
                                                    FLOAT flMinDistance,
                                                    DWORD dwApply)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetMinDistance(
        flMinDistance, dwApply);
}

HRESULT __stdcall IDirectSoundBuffer_SetPosition(LPDIRECTSOUNDBUFFER pBuffer,
                                                 FLOAT x, FLOAT y, FLOAT z,
                                                 DWORD dwApply)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetPosition(x, y, z,
                                                                   dwApply);
}

HRESULT __stdcall IDirectSoundBuffer_SetVelocity(LPDIRECTSOUNDBUFFER pBuffer,
                                                 FLOAT x, FLOAT y, FLOAT z,
                                                 DWORD dwApply)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetVelocity(x, y, z,
                                                                   dwApply);
}

HRESULT __stdcall
IDirectSoundBuffer_SetDistanceFactor(LPDIRECTSOUNDBUFFER pBuffer,
                                     FLOAT flDistanceFactor, DWORD dwApply)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetDistanceFactor(
        flDistanceFactor, dwApply);
}

HRESULT __stdcall
IDirectSoundBuffer_SetRolloffFactor(LPDIRECTSOUNDBUFFER pBuffer,
                                    FLOAT flRolloffFactor, DWORD dwApply)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetRolloffFactor(
        flRolloffFactor, dwApply);
}
#endif

ULONG __stdcall CDirectSound::Release()
{
    ENTER_EXTERNAL_METHOD();
    DWORD dwStatus;
    ULONG ulRefCount = CRefCount::Release();
    // @bug memory: if the last silence buffer fails to initialize and drops its
    // reference, the count also reaches SILENCE_BUFFERS + 1. the final entry is
    // still null when this loop calls Stop
    if (ulRefCount == SILENCE_BUFFERS + 1) {
        for (DWORD i = 0; i < SILENCE_BUFFERS; i++) {
            m_apSilenceBuffers[i]->Stop();
        }
        for (DWORD i = 0; i < SILENCE_BUFFERS; i++) {
            do {
                DoWork();
            } while (SUCCEEDED(m_apSilenceBuffers[i]->GetStatus(&dwStatus)) &&
                     (dwStatus & DSBSTATUS_PLAYING));
            RELEASE(m_apSilenceBuffers[i]);
        }
        if (m_pvSilence) {
            dsound_free(m_pvSilence);
            m_pvSilence = 0;
        }
        ulRefCount = CRefCount::Release();
    }
    return ulRefCount;
}

BOOL CDirectSoundVoiceSettings::SetFormat(const WAVEFORMATEX *pwfxFormat,
                                          BOOL fDefaultMixBins)
{
    BOOL fSet = FALSE;
    DWORD dwChannelMask = dsound_copy_format(&m_Format, pwfxFormat);
    if (dwChannelMask && !(m_dwFlags & VOICE_3D) && fDefaultMixBins) {
        DSMIXBINVOLUMEPAIR aMixBinVolumePairs[DSMIXBIN_ASSIGNMENT_MAX];
        DSMIXBINS MixBins;
        MixBins.dwMixBinCount = 0;
        MixBins.lpMixBinVolumePairs = aMixBinVolumePairs;
        while (dwChannelMask &&
               MixBins.dwMixBinCount < DSMIXBIN_ASSIGNMENT_MAX) {
            aMixBinVolumePairs[MixBins.dwMixBinCount].dwMixBin =
                dsound_lowest_set_bit(dwChannelMask);
            aMixBinVolumePairs[MixBins.dwMixBinCount].lVolume = 0;
            dwChannelMask &=
                ~(1 << aMixBinVolumePairs[MixBins.dwMixBinCount].dwMixBin);
            MixBins.dwMixBinCount++;
        }
        SetMixBinList(&MixBins);
        fSet = TRUE;
    }
    m_lPitch = XAudioCalculatePitch(m_Format.dwSamplesPerSec);
    return fSet;
}

HRESULT CDirectSoundBufferSettings::SetBufferMemory(void *pvBufferData,
                                                    DWORD dwBufferBytes)
{
    HRESULT hr = DS_OK;
    if (m_dwFlags & VOICE_BORROWED_DATA) {
        m_pbBufferData = 0;
    } else if (m_pbBufferData) {
        dsound_free(m_pbBufferData);
        m_pbBufferData = 0;
    }
    // @bug memory: allocation failure leaves m_dwBufferBytes set. Lock then
    // returns pointers near null
    m_dwBufferBytes = dwBufferBytes;
    if (dwBufferBytes) {
        if (pvBufferData) {
            m_dwFlags |= VOICE_BORROWED_DATA;
            m_pbBufferData = (BYTE *)pvBufferData;
        } else {
            m_dwFlags &= ~VOICE_BORROWED_DATA;
            m_pbBufferData =
                (BYTE *)dsound_alloc(DSOUND_TAG_DATA, dwBufferBytes, FALSE);
            hr = m_pbBufferData ? DS_OK : E_OUTOFMEMORY;
        }
    }
    SetPlayRegion(0, m_dwBufferBytes);
    return hr;
}

HRESULT __stdcall CDirectSoundBuffer::SetBufferData(void *pvBufferData,
                                                    DWORD dwBufferBytes)
{
    BOOL fData = pvBufferData || dwBufferBytes;
    HRESULT hr = DS_OK;
    ENTER_EXTERNAL_METHOD();
    if (pvBufferData != m_pBufferSettings->m_pbBufferData ||
        dwBufferBytes != m_pBufferSettings->m_dwBufferBytes) {
        hr = m_pBuffer->DetachData(fData);
        if (SUCCEEDED(hr)) {
            hr =
                m_pBufferSettings->SetBufferMemory(pvBufferData, dwBufferBytes);
        }
        if (SUCCEEDED(hr) && fData) {
            hr = m_pBuffer->AttachData();
        }
    }
    return hr;
}

void dsound_calculate_3d_geometry(Listener3d *pListener, Source3d *pSource)
{
    AutoFpState fp;
    Listener3d Listener;
    Source3d Source;
    DWORD dwFlags = pListener->dwFlags;
    DWORD dwWorkedOut = pListener->dwWorkedOut;
    if (pSource) {
        dwFlags |= pSource->dwFlags;
        dwWorkedOut |= pSource->dwWorkedOut;
    }

    if ((dwFlags & LISTENER_ORIENTATION) || !(dwWorkedOut & LISTENER_RIGHT)) {
        dsound_cross_product(&pListener->vOrientFront, &pListener->vOrientTop,
                             &Listener.vOrientRight);
        if (memcmp(&Listener.vOrientRight, &pListener->vOrientRight,
                   sizeof(D3DVECTOR))) {
            dwFlags |= LISTENER_RIGHT;
            pListener->vOrientRight = Listener.vOrientRight;
        }
        dwWorkedOut |= LISTENER_RIGHT;
    }

    // only a source gives a SOURCE_ bit, so pSource isn't null here
    if (dwFlags & SOURCE_MODE) {
        if (pSource->dwMode != DS3DMODE_DISABLE) {
            dwFlags |= SOURCE_INPUTS;
        } else {
            dwFlags &= SOURCE_MODE;
        }
    }

    if (pSource && pSource->dwMode != DS3DMODE_DISABLE) {
        if ((dwFlags & (LISTENER_POSITION | SOURCE_POSITION | SOURCE_MODE)) ||
            (dwWorkedOut & (SOURCE_DIRECTION | SOURCE_DISTANCE)) !=
                (SOURCE_DIRECTION | SOURCE_DISTANCE)) {
            hrtf_functions.pfnDirection(pSource->dwMode, &pListener->vPosition,
                                        &pSource->vPosition, &Source.vDirection,
                                        &Source.flDistance);
            if (memcmp(&Source.vDirection, &pSource->vDirection,
                       sizeof(D3DVECTOR))) {
                dwFlags |= SOURCE_DIRECTION;
                pSource->vDirection = Source.vDirection;
            }
            if (Source.flDistance != pSource->flDistance) {
                dwFlags |= SOURCE_DISTANCE;
                pSource->flDistance = Source.flDistance;
            }
            dwWorkedOut |= SOURCE_DIRECTION | SOURCE_DISTANCE;
        }

        if ((dwFlags & (LISTENER_ORIENTATION | LISTENER_RIGHT | SOURCE_MODE |
                        SOURCE_DIRECTION | SOURCE_DISTANCE)) ||
            !(dwWorkedOut & SOURCE_ANGLES)) {
            dsound_hrtf_call_angles(pSource->dwMode, &pListener->vOrientFront,
                                    &pListener->vOrientTop,
                                    &pListener->vOrientRight,
                                    &pSource->vDirection, pSource->flDistance,
                                    &Source.flAzimuth, &Source.flElevation);
            if (Source.flAzimuth != pSource->flAzimuth ||
                Source.flElevation != pSource->flElevation) {
                dwFlags |= SOURCE_ANGLES;
                pSource->flAzimuth = Source.flAzimuth;
                pSource->flElevation = Source.flElevation;
            }
            dwWorkedOut |= SOURCE_ANGLES;
        }

        if ((dwFlags & (SOURCE_CONE_ORIENTATION | SOURCE_DIRECTION)) ||
            !(dwWorkedOut & SOURCE_CONE_ANGLE)) {
            hrtf_functions.pfnConeAngle(&pSource->vConeOrientation,
                                        &pSource->vDirection,
                                        &Source.flConeAngle);
            if (Source.flConeAngle != pSource->flConeAngle) {
                dwFlags |= SOURCE_CONE_ANGLE;
                pSource->flConeAngle = Source.flConeAngle;
            }
            dwWorkedOut |= SOURCE_CONE_ANGLE;
        }

        if ((dwFlags & (LISTENER_VELOCITY | SOURCE_VELOCITY | SOURCE_MODE |
                        SOURCE_DIRECTION)) ||
            // @hack spelling: test the masked bit with !=
            // SOURCE_DOPPLER_VELOCITY instead of !
            (dwWorkedOut & SOURCE_DOPPLER_VELOCITY) !=
                SOURCE_DOPPLER_VELOCITY) {
            hrtf_functions.pfnDopplerVelocity(
                pSource->dwMode, &pListener->vVelocity, &pSource->vVelocity,
                &pSource->vDirection, &Source.flDopplerVelocity);
            if (Source.flDopplerVelocity != pSource->flDopplerVelocity) {
                dwFlags |= SOURCE_DOPPLER_VELOCITY;
                pSource->flDopplerVelocity = Source.flDopplerVelocity;
            }
            dwWorkedOut |= SOURCE_DOPPLER_VELOCITY;
        }
    }

    if (dwFlags & LISTENER_ALL) {
        pListener->dwFlags = dwFlags & LISTENER_ALL;
    }
    if (dwWorkedOut & LISTENER_ALL) {
        pListener->dwWorkedOut = dwWorkedOut & LISTENER_ALL;
    }
    if (dwFlags & SOURCE_ALL) {
        pSource->dwFlags = dwFlags & SOURCE_ALL;
    }
    if (dwWorkedOut & SOURCE_ALL) {
        pSource->dwWorkedOut = dwWorkedOut & SOURCE_ALL;
    }
}

#ifndef NGB_ARM64
HRESULT __stdcall IDirectSoundBuffer_SetBufferData(LPDIRECTSOUNDBUFFER pBuffer,
                                                   void *pvBufferData,
                                                   DWORD dwBufferBytes)
{
    return static_cast<CDirectSoundBuffer *>(pBuffer)->SetBufferData(
        pvBufferData, dwBufferBytes);
}
#endif

// bits forbidden in speaker_config_override
#define SPEAKER_OVERRIDE_INVALID_BITS 0xfffc0000
#define MIXBIN_DEFAULT_HEADROOM 1 // default mix bin headroom in APU steps

CDirectSoundSettings::CDirectSoundSettings()
{
    memcpy(&m_3dListener.vPosition, &default_3d_listener.vPosition,
           sizeof(DS3DLISTENER) - offsetof(DS3DLISTENER, vPosition));
    m_3dListener.dwFlags = LISTENER_INPUTS;
    m_I3dl2Listener.dwFlags = I3DL2_LISTENER_ALL;
    memcpy(&m_I3dl2Listener.lRoom, &default_i3dl2_listener,
           sizeof(DSI3DL2LISTENER));
    // @hack redundant: both listeners' flags stored again
    m_3dListener.dwFlags = LISTENER_INPUTS;
    m_I3dl2Listener.dwFlags = I3DL2_LISTENER_ALL;
    // nothing sets the override, so the console's own speakers are taken
    DWORD dwSpeakerConfig = speaker_config_override;
    if ((dwSpeakerConfig & SPEAKER_LAYOUT) > DSSPEAKER_SURROUND ||
        (dwSpeakerConfig & SPEAKER_OVERRIDE_INVALID_BITS)) {
        dwSpeakerConfig = XGetAudioFlags();
    }
    speaker_config = dwSpeakerConfig;
    for (DWORD i = 0; i < DSMIXBIN_COUNT; i++) {
        m_abMixBinHeadroom[i] = MIXBIN_DEFAULT_HEADROOM;
    }
    m_abMixBinHeadroom[MIXBIN_SUBMIX] = 0;
    SetEffectImageLocations(0);
}

HRESULT __stdcall CDirectSound::CommitDeferredSettings()
{
    ENTER_EXTERNAL_METHOD();
    AutoFpState fp;
    dsound_calculate_3d_geometry(&m_pSettings->m_3dListener, 0);
    m_pApu->CommitI3dl2Listener();
    for (LIST_ENTRY *pEntry = m_lstVoices.Flink; pEntry != &m_lstVoices;
         pEntry = pEntry->Flink) {
        CONTAINING_RECORD(pEntry, CDirectSoundVoice, m_leDirectSound)
            ->CommitDeferredSettings();
    }
    // @bug logic: only playing voices have applied the listener changes.
    // clearing the flags for all voices leaves later playback with stale
    // direction and distance until the voice or listener moves again
    m_pSettings->m_3dListener.dwFlags = 0;
    m_pSettings->m_I3dl2Listener.dwFlags = 0;
    return DS_OK;
}

CDirectSoundVoiceSettings::~CDirectSoundVoiceSettings()
{
    if (m_pOutputBuffer) {
        SetOutputBuffer(0);
    }
    if (m_p3d) {
        dsound_free(m_p3d);
        m_p3d = 0;
    }
    if (m_p3dResults) {
        dsound_free(m_p3dResults);
        m_p3dResults = 0;
    }
}

HRESULT CDirectSoundVoiceSettings::Initialize(DWORD dwFlags,
                                              const WAVEFORMATEX *pwfxFormat,
                                              const DSMIXBINS *pMixBins)
{
    HRESULT hr = DS_OK;
    m_dwFlags = dwFlags;
    if (dwFlags & VOICE_MIXES) {
        m_lHeadroom = 0;
    } else if (dwFlags & VOICE_3D) {
        m_lHeadroom = 0;
    } else {
        m_lHeadroom = VOICE_DEFAULT_HEADROOM;
    }
    if (dwFlags & DSBCAPS_CTRL3D) {
        m_p3d = (Voice3d *)dsound_alloc(DSOUND_TAG_DATA, sizeof(Voice3d), TRUE);
        hr = m_p3d ? DS_OK : E_OUTOFMEMORY;
        if (SUCCEEDED(hr)) {
            memcpy(&m_p3d->Source.vPosition, &default_3d_buffer.vPosition,
                   sizeof(DS3DBUFFER) - offsetof(DS3DBUFFER, vPosition));
            memcpy(&m_p3d->I3dl2.lDirect, &default_i3dl2_buffer,
                   sizeof(DSI3DL2BUFFER));
            m_p3d->Source.dwFlags = SOURCE_INPUTS;
            m_p3d->I3dl2.dwFlags = I3DL2_SOURCE_ALL;
        }
    }
    if (SUCCEEDED(hr) && (m_dwFlags & (DSBCAPS_CTRL3D | VOICE_KEEP_RESULTS))) {
        m_p3dResults =
            (Results3d *)dsound_alloc(DSOUND_TAG_DATA, sizeof(Results3d), TRUE);
        hr = m_p3dResults ? DS_OK : E_OUTOFMEMORY;
        m_dwFlags |= VOICE_APPLY_RESULTS;
    }
    if (SUCCEEDED(hr)) {
        if (!SetFormat(pwfxFormat, !pMixBins)) {
            SetMixBinList(pMixBins);
        }
        m_lVolume = -m_lHeadroom;
    }
    return hr;
}

HRESULT CDirectSoundBufferSettings::Initialize(const DSBUFFERDESC *pdsbd)
{
    HRESULT hr = CDirectSoundVoiceSettings::Initialize(
        pdsbd->dwFlags,
        (pdsbd->dwFlags & VOICE_MIXES) ? &mixin_format : pdsbd->lpwfxFormat,
        pdsbd->lpMixBins);
    if (SUCCEEDED(hr)) {
        if (pdsbd->dwFlags & VOICE_PLAYS_INPUT) {
            m_dwInputMixBin = pdsbd->dwInputMixBin;
        } else if (pdsbd->dwFlags & DSBCAPS_MIXIN) {
            m_dwInputMixBin = MIXBIN_SUBMIX;
        }
        if (pdsbd->dwBufferBytes) {
            hr = SetBufferMemory(0, pdsbd->dwBufferBytes);
        }
    }
    return hr;
}

HRESULT __stdcall CDirectSoundBuffer::Initialize(const DSBUFFERDESC *pdsbd)
{
    ENTER_EXTERNAL_METHOD();
    m_pBufferSettings = new CDirectSoundBufferSettings;
    HRESULT hr = m_pBufferSettings ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        hr = m_pBufferSettings->Initialize(pdsbd);
    }
    if (SUCCEEDED(hr)) {
        m_pBuffer = new CMcpxBuffer(m_pDirectSound->m_pApu, m_pBufferSettings);
        hr = m_pBuffer ? DS_OK : E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr)) {
        hr = m_pBuffer->InitializeBuffer();
    }
    if (SUCCEEDED(hr)) {
        InitializeVoice(m_pBuffer, m_pBufferSettings);
    }
    return hr;
}

#ifndef NGB_ARM64
HRESULT __stdcall
IDirectSound_CommitDeferredSettings(LPDIRECTSOUND pDirectSound)
{
    return static_cast<CDirectSound *>(pDirectSound)->CommitDeferredSettings();
}
#endif

HRESULT __stdcall CDirectSound::CreateSoundBuffer(const DSBUFFERDESC *pdsbd,
                                                  LPDIRECTSOUNDBUFFER *ppBuffer,
                                                  LPUNKNOWN pUnkOuter)
{
    ENTER_EXTERNAL_METHOD();
    CDirectSoundBuffer *pBuffer = new CDirectSoundBuffer(this);
    HRESULT hr = pBuffer ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        hr = pBuffer->Initialize(pdsbd);
    }
    if (SUCCEEDED(hr)) {
        *ppBuffer = pBuffer;
    } else {
        RELEASE(pBuffer);
    }
    return hr;
}

HRESULT __stdcall CDirectSound::SetPosition(FLOAT x, FLOAT y, FLOAT z,
                                            DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    m_pSettings->m_3dListener.vPosition.x = x;
    m_pSettings->m_3dListener.vPosition.y = y;
    m_pSettings->m_3dListener.vPosition.z = z;
    m_pSettings->m_3dListener.dwFlags |= LISTENER_POSITION;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSound::SetVelocity(FLOAT x, FLOAT y, FLOAT z,
                                            DWORD dwApply)
{
    ENTER_EXTERNAL_METHOD();
    m_pSettings->m_3dListener.vVelocity.x = x;
    m_pSettings->m_3dListener.vVelocity.y = y;
    m_pSettings->m_3dListener.vVelocity.z = z;
    m_pSettings->m_3dListener.dwFlags |= LISTENER_VELOCITY;
    if (!(dwApply & DS3D_DEFERRED)) {
        CommitDeferredSettings();
    }
    return DS_OK;
}

HRESULT __stdcall CDirectSound::SetI3DL2Listener(const DSI3DL2LISTENER *pds3dl,
                                                 DWORD dwApply)
{
    HRESULT hr = DS_OK;
    ENTER_EXTERNAL_METHOD();
    if (m_pSettings->m_EffectLocations.dwI3DL2ReverbIndex ==
        DSFX_IMAGELOC_UNUSED) {
        hr = DSERR_INVALIDCALL;
    } else {
        m_pSettings->m_I3dl2Listener.lRoom = pds3dl->lRoom;
        m_pSettings->m_I3dl2Listener.lRoomHF = pds3dl->lRoomHF;
        m_pSettings->m_I3dl2Listener.flRoomRolloffFactor =
            pds3dl->flRoomRolloffFactor;
        m_pSettings->m_I3dl2Listener.flDecayTime = pds3dl->flDecayTime;
        m_pSettings->m_I3dl2Listener.flDecayHFRatio = pds3dl->flDecayHFRatio;
        m_pSettings->m_I3dl2Listener.lReflections = pds3dl->lReflections;
        m_pSettings->m_I3dl2Listener.flReflectionsDelay =
            pds3dl->flReflectionsDelay;
        m_pSettings->m_I3dl2Listener.lReverb = pds3dl->lReverb;
        m_pSettings->m_I3dl2Listener.flReverbDelay = pds3dl->flReverbDelay;
        m_pSettings->m_I3dl2Listener.flDiffusion = pds3dl->flDiffusion;
        m_pSettings->m_I3dl2Listener.flDensity = pds3dl->flDensity;
        m_pSettings->m_I3dl2Listener.flHFReference = pds3dl->flHFReference;
        m_pSettings->m_I3dl2Listener.dwFlags |= I3DL2_LISTENER_ALL;
        if (!(dwApply & DS3D_DEFERRED)) {
            CommitDeferredSettings();
        }
    }
    return hr;
}

CDirectSoundBufferSettings::~CDirectSoundBufferSettings()
{
    SetBufferMemory(0, 0);
    SetNotificationPositions(0, 0);
}

#ifndef NGB_ARM64
HRESULT __stdcall IDirectSound_CreateSoundBuffer(LPDIRECTSOUND pDirectSound,
                                                 const DSBUFFERDESC *pdsbd,
                                                 LPDIRECTSOUNDBUFFER *ppBuffer,
                                                 LPUNKNOWN pUnkOuter)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->CreateSoundBuffer(pdsbd, ppBuffer, pUnkOuter);
}

HRESULT __stdcall IDirectSound_SetPosition(LPDIRECTSOUND pDirectSound, FLOAT x,
                                           FLOAT y, FLOAT z, DWORD dwApply)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->SetPosition(x, y, z, dwApply);
}

HRESULT __stdcall IDirectSound_SetVelocity(LPDIRECTSOUND pDirectSound, FLOAT x,
                                           FLOAT y, FLOAT z, DWORD dwApply)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->SetVelocity(x, y, z, dwApply);
}

HRESULT __stdcall IDirectSound_SetI3DL2Listener(LPDIRECTSOUND pDirectSound,
                                                const DSI3DL2LISTENER *pds3dl,
                                                DWORD dwApply)
{
    return static_cast<CDirectSound *>(pDirectSound)
        ->SetI3DL2Listener(pds3dl, dwApply);
}
#endif

HRESULT __stdcall CDirectSound::Initialize()
{
    m_pSettings = new CDirectSoundSettings;
    HRESULT hr = m_pSettings ? DS_OK : E_OUTOFMEMORY;
    if (SUCCEEDED(hr)) {
        m_pApu = new CMcpxApu(m_pSettings);
        hr = m_pApu ? DS_OK : E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr)) {
        hr = m_pApu->Initialize();
    }
    if (SUCCEEDED(hr)) {
        DSBUFFERDESC dsbd;
        DSMIXBINVOLUMEPAIR aMixBinVolumePairs[DSMIXBIN_ASSIGNMENT_MAX];
        DSMIXBINS MixBins;
        memset(&dsbd, 0, sizeof(dsbd));
        memset(aMixBinVolumePairs, 0, sizeof(aMixBinVolumePairs));
        dsbd.dwSize = sizeof(dsbd);
        dsbd.lpwfxFormat = &silence_format;
        dsbd.lpMixBins = &MixBins;
        MixBins.dwMixBinCount = DSMIXBIN_ASSIGNMENT_MAX;
        MixBins.lpMixBinVolumePairs = aMixBinVolumePairs;
        m_pvSilence = dsound_alloc(DSOUND_TAG_OBJECT, SILENCE_BYTES, TRUE);
        hr = m_pvSilence ? DS_OK : E_OUTOFMEMORY;
        for (DWORD i = 0; SUCCEEDED(hr) && i < SILENCE_BUFFERS; i++) {
            for (DWORD j = 0; j < DSMIXBIN_ASSIGNMENT_MAX; j++) {
                aMixBinVolumePairs[j].dwMixBin =
                    i * DSMIXBIN_ASSIGNMENT_MAX + j;
            }
            if (aMixBinVolumePairs[DSMIXBIN_ASSIGNMENT_MAX - 1].dwMixBin ==
                MIXBIN_SUBMIX) {
                MixBins.dwMixBinCount--;
            }
            hr = CreateSoundBuffer(&dsbd, &m_apSilenceBuffers[i], 0);
            if (SUCCEEDED(hr)) {
                hr = m_apSilenceBuffers[i]->SetBufferData(m_pvSilence,
                                                          SILENCE_BYTES);
            }
            if (SUCCEEDED(hr)) {
                hr = m_apSilenceBuffers[i]->Play(0, 0, DSBPLAY_LOOPING);
            }
        }
    }
    return hr;
}

// give the one CDirectSound in *ppDirectSound, with a reference for the caller,
// and make it if there is none. it fails with E_OUTOFMEMORY, or as Initialize
// does, and leaves *ppDirectSound alone
HRESULT dsound_create(CDirectSound **ppDirectSound)
{
    HRESULT hr = DS_OK;
    if (dsound_instance) {
        *ppDirectSound =
            static_cast<CDirectSound *>(dsound_add_ref(dsound_instance));
    } else {
        CDirectSound *pDirectSound = new CDirectSound;
        hr = pDirectSound ? DS_OK : E_OUTOFMEMORY;
        if (SUCCEEDED(hr)) {
            hr = pDirectSound->Initialize();
        }
        if (SUCCEEDED(hr)) {
            *ppDirectSound = pDirectSound;
        } else {
            // @bug logic: the initial two references plus one per silence
            // buffer trigger cleanup here only if all four buffers exist.
            // otherwise the next call returns the partially initialized object
            // with DS_OK
            RELEASE(pDirectSound);
        }
    }
    return hr;
}

#ifndef NGB_ARM64
HRESULT __stdcall DirectSoundCreate(LPGUID pguidDeviceId,
                                    LPDIRECTSOUND *ppDirectSound,
                                    LPUNKNOWN pUnkOuter)
{
    AutoLock lock;
    CDirectSound *pDirectSound;
    HRESULT hr = dsound_create(&pDirectSound);
    if (SUCCEEDED(hr)) {
        *ppDirectSound = pDirectSound;
    }
    return hr;
}
#endif

ULONG __stdcall CDirectSoundBuffer::AddRef()
{
    ENTER_EXTERNAL_METHOD();
    return CRefCount::AddRef();
}
